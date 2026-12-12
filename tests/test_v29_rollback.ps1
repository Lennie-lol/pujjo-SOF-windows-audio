# Hardware-free classification test; no install, removal or certificate actions.
. "$PSScriptRoot/../packaging/adsp-test/Common.ps1"
$observed = @{
    ProblemCode=0; DevNodeStatus=0x01802000; HasProblem=$false
    ConfigFlags=0; InstallState=0
}
if ((Get-UnboundRollbackDisposition $observed) -ne 'code0-unbound-discrepancy') {
    throw 'Code 0 discrepancy was not recognized'
}
$code28 = $observed.Clone()
$code28.ProblemCode=28
$code28.HasProblem=$true
$code28.DevNodeStatus=0x01802400
if ((Get-UnboundRollbackDisposition $code28) -ne 'code28-unbound') {
    throw 'Code 28 state was not recognized'
}
foreach ($case in @(
    @{DriverInfPath='oem42.inf'}, @{Service='pujjo_adsp_discovery'}, @{Driver='{guid}\0000'},
    @{DevNodeStatus=0x01802008}, @{DevNodeStatus=0x01802002},
    @{DevNodeStatus=0x01802100}, @{DevNodeStatus=0x01802400},
    @{ProblemCode=43}, @{ConfigFlags=1}, @{InstallState=2}, @{HasProblem=$true},
    @{ProblemCode=$null}
)) {
    $changed = $observed.Clone()
    foreach ($key in $case.Keys) { $changed[$key]=$case[$key] }
    $rejected=$false
    try { Get-UnboundRollbackDisposition $changed | Out-Null } catch { $rejected=$true }
    if (!$rejected) { throw "Unexpected acceptance: $($case | ConvertTo-Json -Compress)" }
}
Write-Host 'Rollback disposition fixtures passed'
