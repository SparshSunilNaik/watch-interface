<#
.SYNOPSIS
  Builds everything and runs every automated test suite:
    1. C++ unit / UI-layout / loopback-network tests (doctest via CTest)
    2. Dashboard type-check and production build (TypeScript + Vite)
    3. Python integration tests (mock control center, camera simulator)
    4. End-to-end tests with real processes over loopback, incl. the
       Playwright browser test of the dashboard
.PARAMETER SkipE2E
  Run only suites 1-3.
.PARAMETER UiScreenshots
  Also write the watch UI state screenshots produced by the C++ UI tests to
  docs/screenshots/ui (handover artifacts).
#>
[CmdletBinding()]
param([switch]$SkipE2E, [switch]$UiScreenshots)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Py = Join-Path $Root '.venv\Scripts\python.exe'
if (-not (Test-Path $Py)) { throw 'Python environment missing - run scripts\bootstrap.ps1 first' }
$env:PLAYWRIGHT_BROWSERS_PATH = Join-Path $Root '.tools\ms-playwright'
$results = [ordered]@{}

function Invoke-Step([string]$Name, [scriptblock]$Body) {
  Write-Host "`n=== $Name ===" -ForegroundColor Cyan
  $sw = [Diagnostics.Stopwatch]::StartNew()
  try { & $Body; $results[$Name] = "PASS ($([int]$sw.Elapsed.TotalSeconds) s)" }
  catch { $results[$Name] = "FAIL: $($_.Exception.Message)"; Write-Host $_ -ForegroundColor Red }
}

Push-Location $Root
try {
  Invoke-Step 'C++ unit tests' {
    if ($UiScreenshots) { $env:ELMA_UI_SCREENSHOT_DIR = Join-Path $Root 'docs\screenshots\ui' }
    & (Join-Path $PSScriptRoot 'build-sim.ps1') -Test
    Remove-Item Env:\ELMA_UI_SCREENSHOT_DIR -ErrorAction SilentlyContinue
  }
  Invoke-Step 'Dashboard type-check + build' {
    Push-Location control-center\frontend
    try {
      if (-not (Test-Path node_modules)) { & npm ci --no-audit --no-fund | Out-Host }
      & npm run build | Out-Host
      if ($LASTEXITCODE -ne 0) { throw 'npm run build failed' }
    } finally { Pop-Location }
  }
  Invoke-Step 'Python integration tests' {
    & $Py -m pytest tests/integration -q | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'pytest integration failed' }
  }
  if (-not $SkipE2E) {
    Invoke-Step 'End-to-end + browser tests' {
      & $Py -m pytest tests/e2e -q | Out-Host
      if ($LASTEXITCODE -ne 0) { throw 'pytest e2e failed' }
    }
  }
} finally { Pop-Location }

Write-Host "`n=== Summary ===" -ForegroundColor Cyan
$results.GetEnumerator() | ForEach-Object { Write-Host ("{0,-32} {1}" -f $_.Key, $_.Value) }
if ($results.Values -match '^FAIL') { exit 1 }
