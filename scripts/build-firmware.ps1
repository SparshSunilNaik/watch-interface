<#
.SYNOPSIS
  Builds the ESP32-S3 firmware with the project's PlatformIO installation.

.DESCRIPTION
  Uses PlatformIO from .tools\pio-venv (scripts\bootstrap.ps1 -WithFirmware).

  PlatformIO's package directory (PLATFORMIO_CORE_DIR) must have a SHORT path
  on Windows: the Arduino-ESP32 S3 libraries contain header files whose paths
  inside the package are ~225 characters long, and Windows refuses paths over
  260 characters unless long paths are enabled system-wide (which this project
  does not do). The default is therefore "<parent of the repository>\.pio"
  when the repository path is long, else ".tools\platformio". Override with
  -CoreDir or the PLATFORMIO_CORE_DIR environment variable. Nothing outside
  that directory is written.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\build-firmware.ps1
  powershell -ExecutionPolicy Bypass -File scripts\build-firmware.ps1 -All
  powershell -ExecutionPolicy Bypass -File scripts\build-firmware.ps1 -Environment waveshare_s3_lcd169_v1 -Target upload
#>
[CmdletBinding()]
param(
  [string]$Environment = 'waveshare_s3_lcd169_v2',
  [switch]$All,
  [string]$Target,
  [string]$CoreDir
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Pio = Join-Path $Root '.tools\pio-venv\Scripts\pio.exe'
if (-not (Test-Path $Pio)) { throw "PlatformIO not installed. Run: scripts\bootstrap.ps1 -WithFirmware" }

if (-not $CoreDir) { $CoreDir = $env:PLATFORMIO_CORE_DIR }
if (-not $CoreDir) {
  $local = Join-Path $Root '.tools\platformio'
  $CoreDir = if ($local.Length -le 30) { $local } else { Join-Path (Split-Path -Parent $Root) '.pio' }
}
$CoreDir = [IO.Path]::GetFullPath($CoreDir)
if ($CoreDir.Length -gt 30) {
  throw "PlatformIO directory '$CoreDir' is $($CoreDir.Length) characters long; use one of at most 30 characters (e.g. -CoreDir C:\pio) because of the Windows 260-character path limit."
}
$env:PLATFORMIO_CORE_DIR = $CoreDir
Write-Host "PlatformIO core directory: $CoreDir"

$envs = if ($All) { @('waveshare_s3_lcd169_v2', 'waveshare_s3_lcd169_v1', 'waveshare_s3_touch_lcd169_v2') } else { @($Environment) }
$failed = @()
foreach ($e in $envs) {
  Write-Host "==> pio run -e $e $(if ($Target) { "-t $Target" })" -ForegroundColor Cyan
  $pioArgs = @('run', '-d', (Join-Path $Root 'firmware'), '-e', $e)
  if ($Target) { $pioArgs += @('-t', $Target) }
  & $Pio @pioArgs
  if ($LASTEXITCODE -ne 0) { $failed += $e }
}
if ($failed) { Write-Host "FAILED: $($failed -join ', ')" -ForegroundColor Red; exit 1 }
Write-Host "Firmware build succeeded: $($envs -join ', ')" -ForegroundColor Green
