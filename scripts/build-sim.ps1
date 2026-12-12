<#
.SYNOPSIS
  Configures and builds the Windows watch simulator and the C++ unit tests
  using the project-local toolchain (see scripts/bootstrap.ps1).
#>
[CmdletBinding()]
param([switch]$Clean, [switch]$Test)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$env:PATH = "$Root\.venv\Scripts;$Root\.tools\mingw64\bin;$env:PATH"
foreach ($exe in 'g++.exe', 'cmake.exe', 'ninja.exe') {
  if (-not (Get-Command $exe -ErrorAction SilentlyContinue)) { throw "$exe not found - run scripts\bootstrap.ps1 first" }
}
Push-Location $Root
try {
  if ($Clean -and (Test-Path build\sim)) { Remove-Item -Recurse -Force build\sim }
  & cmake --preset windows-mingw | Out-Host
  if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
  & cmake --build --preset windows-mingw | Out-Host
  if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
  if ($Test) {
    & ctest --preset windows-mingw | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'Unit tests failed' }
  }
} finally { Pop-Location }
