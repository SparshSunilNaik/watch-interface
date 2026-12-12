<#
.SYNOPSIS
  Prepares project-local toolchains and environments for the Elma harvesting watch.

.DESCRIPTION
  Everything is installed under <repo>\.tools and <repo>\.venv (both git-ignored).
  Nothing is installed system-wide and no environment variables are persisted.

  Components (versions pinned, archives verified by SHA-256):
    - WinLibs GCC 16.2.0 (x86_64, POSIX threads, SEH, UCRT)  -> .tools\mingw64
    - SDL2 2.32.10 MinGW development package                  -> .tools\SDL2
    - Python 3.11 virtual environment with pinned packages    -> .venv
      (CMake, Ninja, FastAPI, Uvicorn, httpx, pytest, ...)
    - Control-center dashboard npm dependencies               -> control-center\frontend\node_modules
    - PlatformIO Core (optional, -WithFirmware)                -> .tools\pio-venv, .tools\platformio

.PARAMETER WithFirmware
  Also install PlatformIO Core into a project-local environment (needed only for ESP32 builds).

.PARAMETER WithBrowserTests
  Also install the Playwright Chromium browser used by the dashboard browser test.
#>
[CmdletBinding()]
param(
  [switch]$WithFirmware,
  [switch]$WithBrowserTests
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$Root = Split-Path -Parent $PSScriptRoot
$Tools = Join-Path $Root '.tools'
$Dl = Join-Path $Tools 'dl'
New-Item -ItemType Directory -Force -Path $Dl | Out-Null

function Write-Step($msg) { Write-Host "==> $msg" -ForegroundColor Cyan }

function Get-VerifiedArchive {
  param([string]$Url, [string]$Sha256, [string]$FileName)
  $dest = Join-Path $Dl $FileName
  if (Test-Path $dest) {
    $have = (Get-FileHash -Algorithm SHA256 $dest).Hash.ToLower()
    if ($have -eq $Sha256) { return $dest }
    Remove-Item $dest -Force
  }
  Write-Step "Downloading $FileName"
  Invoke-WebRequest -Uri $Url -OutFile $dest -UseBasicParsing
  $have = (Get-FileHash -Algorithm SHA256 $dest).Hash.ToLower()
  if ($have -ne $Sha256) {
    Remove-Item $dest -Force
    throw "Checksum mismatch for $FileName (expected $Sha256, got $have)"
  }
  return $dest
}

# ---------------------------------------------------------------- GCC (WinLibs)
$gccExe = Join-Path $Tools 'mingw64\bin\g++.exe'
if (-not (Test-Path $gccExe)) {
  $zip = Get-VerifiedArchive `
    -Url 'https://github.com/brechtsanders/winlibs_mingw/releases/download/16.2.0posix-23.1.3-14.0.0-ucrt-r3/winlibs-x86_64-posix-seh-gcc-16.2.0-mingw-w64ucrt-14.0.0-r3.zip' `
    -Sha256 '3c69305081e4a647144339a936244fcf7d3d9e558319e1ad7be2cd2886d4b6a1' `
    -FileName 'winlibs-gcc-16.2.0-ucrt-r3.zip'
  Write-Step 'Extracting GCC toolchain'
  Expand-Archive -Path $zip -DestinationPath $Tools -Force
}
Write-Step "GCC: $(& $gccExe -dumpfullversion)"

# ---------------------------------------------------------------- SDL2
$sdlDir = Join-Path $Tools 'SDL2'
if (-not (Test-Path (Join-Path $sdlDir 'x86_64-w64-mingw32\bin\SDL2.dll'))) {
  $zip = Get-VerifiedArchive `
    -Url 'https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.zip' `
    -Sha256 'f15cff5fca62ec9381a016ef1d42a95c638cd72d2f226ba5781c76fe43dbd1ac' `
    -FileName 'SDL2-devel-2.32.10-mingw.zip'
  Write-Step 'Extracting SDL2'
  $tmp = Join-Path $Tools 'sdl-extract'
  if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
  Expand-Archive -Path $zip -DestinationPath $tmp -Force
  if (Test-Path $sdlDir) { Remove-Item -Recurse -Force $sdlDir }
  Move-Item (Join-Path $tmp 'SDL2-2.32.10') $sdlDir
  Remove-Item -Recurse -Force $tmp
}
Write-Step 'SDL2: 2.32.10'

# ---------------------------------------------------------------- Python venv
$venvPy = Join-Path $Root '.venv\Scripts\python.exe'
if (-not (Test-Path $venvPy)) {
  Write-Step 'Creating Python 3.11 virtual environment (.venv)'
  & py -3.11 -m venv (Join-Path $Root '.venv')
  if ($LASTEXITCODE -ne 0) { throw 'Python 3.11 is required (py -3.11). Install it from python.org.' }
}
Write-Step 'Installing pinned Python packages'
& $venvPy -m pip install --disable-pip-version-check -q --upgrade pip==25.3
& $venvPy -m pip install --disable-pip-version-check -q -r (Join-Path $Root 'requirements-dev.txt')
if ($LASTEXITCODE -ne 0) { throw 'pip install failed' }
& $venvPy -m pip install --disable-pip-version-check -q -e (Join-Path $Root 'simulator\camera') -e (Join-Path $Root 'control-center\backend')
if ($LASTEXITCODE -ne 0) { throw 'pip install of project packages failed' }

if ($WithBrowserTests) {
  Write-Step 'Installing Playwright Chromium (project-local)'
  $env:PLAYWRIGHT_BROWSERS_PATH = Join-Path $Tools 'ms-playwright'
  & $venvPy -m playwright install chromium
}

# ---------------------------------------------------------------- Dashboard
$fe = Join-Path $Root 'control-center\frontend'
if (Test-Path (Join-Path $fe 'package.json')) {
  Write-Step 'Installing dashboard npm dependencies (npm ci)'
  Push-Location $fe
  try {
    if (Test-Path 'package-lock.json') { & npm ci --no-audit --no-fund } else { & npm install --no-audit --no-fund }
    if ($LASTEXITCODE -ne 0) { throw 'npm install failed' }
  } finally { Pop-Location }
}

# ---------------------------------------------------------------- PlatformIO
if ($WithFirmware) {
  $pioPy = Join-Path $Tools 'pio-venv\Scripts\python.exe'
  if (-not (Test-Path $pioPy)) {
    Write-Step 'Creating PlatformIO virtual environment'
    & py -3.11 -m venv (Join-Path $Tools 'pio-venv')
  }
  & $pioPy -m pip install --disable-pip-version-check -q 'platformio==6.2.0'
  if ($LASTEXITCODE -ne 0) { throw 'PlatformIO install failed' }
  Write-Step "PlatformIO: $(& (Join-Path $Tools 'pio-venv\Scripts\pio.exe') --version)"
}

Write-Host ''
Write-Host 'Bootstrap complete.' -ForegroundColor Green
