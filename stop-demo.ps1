<#
.SYNOPSIS
  Stops the processes started by start-demo.ps1 (wrapper for scripts\stop-demo.ps1).
#>
& (Join-Path $PSScriptRoot 'scripts\stop-demo.ps1') @args
exit $LASTEXITCODE
