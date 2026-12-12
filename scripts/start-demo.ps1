<#
.SYNOPSIS
  Starts the complete Elma demo on this Windows PC:
    - mock control center + dashboard   http://127.0.0.1:8710/
    - watch simulator (window) + API    http://127.0.0.1:8711/
    - camera simulator console          http://127.0.0.1:8712/

.DESCRIPTION
  Validates dependencies (builds the simulator / dashboard if needed), refuses
  to start when a port is taken by another program (it never stops processes
  it did not start), generates per-installation bearer tokens into
  .demo\secrets.env (git-ignored), waits until every service is healthy and
  opens the dashboards. Services listen on 127.0.0.1 unless -Lan is given.
  No firewall rules are created. Stop everything with scripts\stop-demo.ps1.

.PARAMETER Lan
  Let the watch API (8711) and control center (8710) listen on all interfaces
  so a real watch or camera on the local network can reach them. Windows may
  ask whether to allow access: allow it for PRIVATE networks only.
.PARAMETER Scenario
  Run a camera scenario once everything is up, e.g. -Scenario demo
  (deterministic, seed 42). See: .venv\Scripts\elma-camera list
.PARAMETER Auto
  Start the camera simulator in automatic (continuous, seeded) mode.
.PARAMETER Fresh
  Delete demo data (watch ledger, control-center database, logs) first.
.PARAMETER Headless
  Run the watch simulator without its window (the camera console still
  mirrors the watch display).
.PARAMETER NoBrowser
  Do not open browser tabs.
.PARAMETER Rebuild
  Rebuild the simulator and the dashboard even if builds exist.
#>
[CmdletBinding()]
param(
  [switch]$Lan,
  [string]$Scenario = '',
  [switch]$Auto,
  [int]$Seed = 42,
  [switch]$Fresh,
  [switch]$Headless,
  [switch]$NoBrowser,
  [switch]$Rebuild
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Demo = Join-Path $Root '.demo'
$Logs = Join-Path $Demo 'logs'
$Py = Join-Path $Root '.venv\Scripts\python.exe'
$WatchExe = Join-Path $Root 'build\sim\elma_watch_sim.exe'
$Dist = Join-Path $Root 'control-center\frontend\dist\index.html'
$PidFile = Join-Path $Demo 'pids.json'
$Ports = [ordered]@{ 'control center' = 8710; 'watch' = 8711; 'camera console' = 8712 }
$Bind = if ($Lan) { '0.0.0.0' } else { '127.0.0.1' }

function Write-Step([string]$m) { Write-Host "==> $m" -ForegroundColor Cyan }
function Fail([string]$m) { Write-Host "ERROR: $m" -ForegroundColor Red; exit 1 }

function Wait-Healthy([string]$Name, [string]$Url, $Proc, [int]$TimeoutSec = 40) {
  $deadline = (Get-Date).AddSeconds($TimeoutSec)
  while ((Get-Date) -lt $deadline) {
    if ($Proc.HasExited) { Fail "$Name exited during start-up (exit code $($Proc.ExitCode)). See $Logs" }
    try {
      $r = Invoke-WebRequest -Uri $Url -UseBasicParsing -TimeoutSec 2
      if ($r.StatusCode -eq 200) { Write-Host "    $Name healthy ($Url)"; return }
    } catch { Start-Sleep -Milliseconds 300 }
  }
  Fail "$Name did not become healthy within $TimeoutSec s. See logs in $Logs"
}

function Start-DemoProcess([string]$Name, [string]$Exe, [string[]]$Arguments, [string]$Log) {
  # Launched through ShellExecute (cmd /c ... > log) so that the service never
  # inherits this script's console or pipe handles: a caller that pipes the
  # launcher's output (CI, another script) then sees it finish normally.
  # The environment (tokens) is inherited; the console window stays hidden and
  # the watch simulator re-shows its own window.
  $q = { param($a) if ($a -match '[\s&|<>^]') { '"' + $a + '"' } else { $a } }
  $cmdLine = '"' + $Exe + '" ' + (($Arguments | ForEach-Object { & $q $_ }) -join ' ') +
    ' 1>"' + (Join-Path $Logs "$Log.log") + '" 2>"' + (Join-Path $Logs "$Log.err.log") + '"'
  $proc = Start-Process -FilePath $env:ComSpec -ArgumentList '/d', '/s', '/c', ('"' + $cmdLine + '"') `
    -WorkingDirectory $Root -WindowStyle Hidden -PassThru
  Write-Host "    started $Name (pid $($proc.Id))"
  $proc | Add-Member -NotePropertyName DemoName -NotePropertyValue $Name
  return $proc
}

# ------------------------------------------------------------------ checks
Write-Step 'Checking dependencies'
if (-not (Test-Path $Py)) { Fail 'Python environment missing. Run: powershell -ExecutionPolicy Bypass -File scripts\bootstrap.ps1' }
if ($Rebuild -or -not (Test-Path $WatchExe)) {
  Write-Step 'Building the watch simulator'
  & (Join-Path $PSScriptRoot 'build-sim.ps1')
}
if ($Rebuild -or -not (Test-Path $Dist)) {
  if (-not (Get-Command npm -ErrorAction SilentlyContinue)) {
    Write-Warning 'npm not found: the dashboard is not built (the control center API still works).'
  } else {
    Write-Step 'Building the dashboard'
    Push-Location (Join-Path $Root 'control-center\frontend')
    try {
      if (-not (Test-Path node_modules)) { & npm ci --no-audit --no-fund | Out-Host }
      & npm run build | Out-Host
      if ($LASTEXITCODE -ne 0) { Fail 'dashboard build failed' }
    } finally { Pop-Location }
  }
}

if (Test-Path $PidFile) {
  $old = Get-Content $PidFile -Raw | ConvertFrom-Json
  $running = @($old.processes | Where-Object { Get-Process -Id $_.pid -ErrorAction SilentlyContinue })
  if ($running.Count -gt 0) { Fail 'A demo is already running. Stop it first: scripts\stop-demo.ps1' }
  Remove-Item $PidFile -Force
}

Write-Step 'Checking ports'
foreach ($e in $Ports.GetEnumerator()) {
  $busy = Get-NetTCPConnection -LocalPort $e.Value -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1
  if ($busy) {
    $owner = Get-Process -Id $busy.OwningProcess -ErrorAction SilentlyContinue
    Fail ("Port {0} ({1}) is already in use by '{2}' (pid {3}). Close that program or free the port; this script will not stop it." -f $e.Value, $e.Key, $owner.ProcessName, $busy.OwningProcess)
  }
}

# ------------------------------------------------------------------ data and secrets
New-Item -ItemType Directory -Force -Path $Demo, $Logs | Out-Null
if ($Fresh) {
  Write-Step 'Removing previous demo data'
  foreach ($p in 'watch-data', 'control-center.db', 'control-center.db-wal', 'control-center.db-shm') {
    $t = Join-Path $Demo $p
    if (Test-Path $t) { Remove-Item -Recurse -Force $t }
  }
  Get-ChildItem $Logs -File | Remove-Item -Force
}

$Secrets = Join-Path $Demo 'secrets.env'
if (-not (Test-Path $Secrets)) {
  function New-Token { $b = New-Object byte[] 24; [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($b); ($b | ForEach-Object { $_.ToString('x2') }) -join '' }
  @("ELMA_HUB_TOKEN=$(New-Token)", "ELMA_CAMERA_TOKEN=$(New-Token)") | Set-Content -Path $Secrets -Encoding ascii
  Write-Host "    generated local demo tokens in $Secrets (git-ignored)"
}
$tokens = @{}
Get-Content $Secrets | Where-Object { $_ -match '^(ELMA_[A-Z_]+)=(.+)$' } | ForEach-Object { $tokens[$Matches[1]] = $Matches[2] }

# Tokens reach the child processes through their environment only (never
# through command lines, which other local users can read).
$env:ELMA_HUB_TOKEN = $tokens['ELMA_HUB_TOKEN']
$env:ELMA_CAMERA_TOKEN = $tokens['ELMA_CAMERA_TOKEN']
$procs = @()
try {
  # ---------------------------------------------------------------- start
  Write-Step "Starting services (listening on $Bind)"
  $cc = Start-DemoProcess 'mock control center' $Py @('-m', 'elma_control_center', '--host', $Bind, '--port', '8710',
      '--db', (Join-Path $Demo 'control-center.db')) 'control-center'
  $procs += $cc
  Wait-Healthy 'control center' 'http://127.0.0.1:8710/health' $cc

  $watchArgs = @('--host', $Bind, '--port', '8711', '--hub-url', 'http://127.0.0.1:8710',
                 '--data-dir', (Join-Path $Demo 'watch-data'), '--pid-file', (Join-Path $Demo 'watch.pid'),
                 '--screenshot-dir', (Join-Path $Root 'screenshots'))
  if ($Headless) { $watchArgs += '--headless' }
  $watch = Start-DemoProcess 'watch simulator' $WatchExe $watchArgs 'watch'
  $procs += $watch
  Wait-Healthy 'watch' 'http://127.0.0.1:8711/health' $watch

  $camArgs = @('-m', 'elma_camera_sim', 'console', '--port', '8712', '--watch-url', 'http://127.0.0.1:8711',
               '--hub-url', 'http://127.0.0.1:8710', '--seed', "$Seed")
  if ($Auto) { $camArgs += '--auto' }
  $cam = Start-DemoProcess 'camera console' $Py $camArgs 'camera'
  $procs += $cam
  Wait-Healthy 'camera console' 'http://127.0.0.1:8712/api/scenarios' $cam
} catch {
  foreach ($p in $procs) { & taskkill.exe /PID $p.Id /T /F 2>$null | Out-Null }
  throw
} finally {
  Remove-Item Env:\ELMA_HUB_TOKEN, Env:\ELMA_CAMERA_TOKEN -ErrorAction SilentlyContinue
}

$record = [ordered]@{
  started_at = (Get-Date).ToUniversalTime().ToString('o')
  bind       = $Bind
  processes  = @($procs | ForEach-Object { [ordered]@{ pid = $_.Id; name = $_.DemoName; started = $_.StartTime.ToUniversalTime().ToString('o') } })
}
$record | ConvertTo-Json -Depth 4 | Set-Content -Path $PidFile -Encoding utf8

if ($Scenario) {
  Write-Step "Running scenario '$Scenario' (seed $Seed)"
  $body = @{ name = $Scenario; seed = $Seed } | ConvertTo-Json
  Invoke-RestMethod -Method Post -Uri 'http://127.0.0.1:8712/api/scenario' -ContentType 'application/json' -Body $body | Out-Null
}

if (-not $NoBrowser) {
  Start-Process 'http://127.0.0.1:8710/'
  Start-Process 'http://127.0.0.1:8712/'
}

Write-Host ''
Write-Host 'Elma demo is running.' -ForegroundColor Green
Write-Host '  Control center dashboard : http://127.0.0.1:8710/'
Write-Host '  Camera simulator console : http://127.0.0.1:8712/'
Write-Host '  Watch API                : http://127.0.0.1:8711/health'
if (-not $Headless) { Write-Host '  Watch window             : Space/Enter = button A (hold = long), Esc = button B, F12 = screenshot' }
Write-Host "  Tokens (for curl)        : $Secrets"
Write-Host "  Logs                     : $Logs"
if ($Lan) {
  $ips = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
    Where-Object { $_.IPAddress -notlike '127.*' -and $_.IPAddress -notlike '169.254.*' } | Select-Object -ExpandProperty IPAddress
  Write-Host ''
  Write-Host 'LAN mode: watch API and control center accept connections from the local network.' -ForegroundColor Yellow
  foreach ($ip in $ips) { Write-Host "  e.g. ELMA_HUB_URL=http://${ip}:8710   watch API http://${ip}:8711" }
  Write-Host '  No firewall rule was added. If Windows asks, allow access on PRIVATE networks only.'
}
Write-Host ''
Write-Host 'Stop with: powershell -ExecutionPolicy Bypass -File scripts\stop-demo.ps1'
