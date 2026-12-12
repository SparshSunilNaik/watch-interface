<#
  Elma watch / control-center API examples for Windows PowerShell 5.1+.
  Requires a running demo (scripts\start-demo.ps1). Run from the repository
  root:  powershell -ExecutionPolicy Bypass -File docs\examples\powershell-examples.ps1
#>
$ErrorActionPreference = 'Stop'
$secrets = @{}
Get-Content .demo\secrets.env | Where-Object { $_ -match '^(ELMA_[A-Z_]+)=(.+)$' } | ForEach-Object { $secrets[$Matches[1]] = $Matches[2] }
$W = 'http://127.0.0.1:8711'
$H = 'http://127.0.0.1:8710'
$auth = @{ Authorization = "Bearer $($secrets['ELMA_CAMERA_TOKEN'])" }
$now = (Get-Date).ToUniversalTime().ToString("yyyy-MM-ddTHH:mm:ss.fffZ")
$run = [guid]::NewGuid().ToString('N').Substring(0, 8)

function Post-Json($Url, $Body, $Headers) {
  Invoke-RestMethod -Method Post -Uri $Url -Headers $Headers -ContentType 'application/json' -Body ($Body | ConvertTo-Json -Depth 5)
}

Write-Host '--- health'
Invoke-RestMethod "$W/health" | Format-List

Write-Host '--- detection (the watch decides)'
$decision = Post-Json "$W/api/v1/camera/detections" @{
  schema_version = '1.0'; event_id = "det-ps-$run"; camera_id = 'camera-001'; apple_id = "apple-ps-$run"
  observed_at = $now; attributes = @{ ripeness_score = 0.93; detection_confidence = 0.96; damage_detected = $false }
} $auth
$decision | Format-List decision, reason_code, reason, decision_id, policy_version

Write-Host '--- pick confirmation (sent twice: counted once)'
$pick = @{
  schema_version = '1.0'; event_id = "pick-ps-$run"; camera_id = 'camera-001'; apple_id = "apple-ps-$run"
  decision_id = $decision.decision_id; event_type = 'apple.picked'; occurred_at = $now; confirmation_confidence = 0.97
}
(Post-Json "$W/api/v1/camera/harvest-events" $pick $auth) | Format-List status, counted, record_id, policy_deviation
(Post-Json "$W/api/v1/camera/harvest-events" $pick $auth) | Format-List status, counted, reason_code, duplicate_of

Write-Host '--- watch totals'
(Invoke-RestMethod "$W/api/v1/harvest/summary" -Headers $auth).totals | Format-List

Write-Host '--- validation error (HTTP 422)'
try {
  Post-Json "$W/api/v1/camera/detections" @{ schema_version = '1.0'; event_id = 'x'; camera_id = 'c'; apple_id = 'a'
    observed_at = $now; attributes = @{ ripeness_score = 'high' } } $auth | Out-Null
} catch {
  $_.ErrorDetails.Message
}

Write-Host '--- control center (after the watch synchronised)'
Start-Sleep -Seconds 3
(Invoke-RestMethod "$H/api/v1/harvest/summary") | Format-List total_confirmed, total_policy_deviations
(Invoke-RestMethod "$H/api/v1/harvest/events?limit=3").events | Format-Table apple_id, decision, policy_deviation, record_id
