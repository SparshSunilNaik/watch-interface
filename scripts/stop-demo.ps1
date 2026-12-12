<#
.SYNOPSIS
  Stops the demo started by scripts\start-demo.ps1.

.DESCRIPTION
  Only processes recorded by start-demo.ps1 are stopped (matched by process id
  AND start time, so a recycled pid is never hit), plus the watch simulator
  instance recorded in .demo\watch.pid (it changes when the simulator restarts
  itself) after checking that the executable belongs to this repository.
  Demo data in .demo\ is kept; use start-demo.ps1 -Fresh to reset it.
#>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Demo = Join-Path $Root '.demo'
$PidFile = Join-Path $Demo 'pids.json'
$WatchPid = Join-Path $Demo 'watch.pid'
$WatchExe = (Join-Path $Root 'build\sim\elma_watch_sim.exe')
$stopped = 0

function Stop-Tree([int]$ProcessId, [string]$Label) {
  & taskkill.exe /PID $ProcessId /T /F 2>$null | Out-Null
  Write-Host "  stopped $Label (pid $ProcessId)"
  $script:stopped++
}

if (Test-Path $PidFile) {
  $rec = Get-Content $PidFile -Raw | ConvertFrom-Json
  foreach ($p in $rec.processes) {
    $proc = Get-Process -Id $p.pid -ErrorAction SilentlyContinue
    if (-not $proc) { continue }
    $started = $proc.StartTime.ToUniversalTime().ToString('o')
    if ($started -ne $p.started) {
      Write-Host "  pid $($p.pid) now belongs to another program; leaving it alone"
      continue
    }
    Stop-Tree $p.pid $p.name
  }
  Remove-Item $PidFile -Force
}

# The simulator re-launches itself on POST /debug/restart; its current pid is in watch.pid.
if (Test-Path $WatchPid) {
  $wp = [int](Get-Content $WatchPid -Raw).Trim()
  $proc = Get-Process -Id $wp -ErrorAction SilentlyContinue
  if ($proc -and $proc.Path -and ([IO.Path]::GetFullPath($proc.Path) -ieq [IO.Path]::GetFullPath($WatchExe))) {
    Stop-Tree $wp 'watch simulator'
  }
  Remove-Item $WatchPid -Force
}

if ($stopped -eq 0) { Write-Host 'No running demo processes found.' } else { Write-Host 'Demo stopped. Data kept in .demo\' }
