<#
.SYNOPSIS
  Starts the Elma demo (watch simulator, camera simulator, control center).
  Convenience wrapper for scripts\start-demo.ps1; accepts the same options,
  e.g.  powershell -ExecutionPolicy Bypass -File start-demo.ps1 -Fresh -Scenario demo
#>
& (Join-Path $PSScriptRoot 'scripts\start-demo.ps1') @args
exit $LASTEXITCODE
