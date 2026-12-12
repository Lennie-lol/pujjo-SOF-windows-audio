#Requires -RunAsAdministrator
. "$PSScriptRoot/Common.ps1"
$before = Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
$packages = @(Get-DiscoveryPackage)
if ($packages.Count -gt 1) { throw 'Ambiguous discovery package. No removal performed.' }
if ($packages.Count -eq 1) {
    $oem = $packages[0].Driver
    if ($oem -notmatch '^oem\d+\.inf$') { throw 'Unexpected published INF name' }
    $bindings = @(Get-CimInstance Win32_PnPSignedDriver | Where-Object InfName -EQ $oem)
    if (@($bindings | Where-Object DeviceID -NE $before.Target.Child).Count) { throw 'Package in use by another device' }
    & pnputil.exe /delete-driver $oem /uninstall
    if ($LASTEXITCODE -ne 0) { throw 'Removal incomplete. Keep the journal and rerun after resolving the error.' }
}
if (@(Get-DiscoveryPackage).Count) { throw 'Discovery package still present' }
foreach ($path in $before.AddedTrust) {
    if ($before.Thumbprint -notmatch '^[A-F0-9]{40}$' -or
        $path -notin @("Cert:\LocalMachine\Root\$($before.Thumbprint)","Cert:\LocalMachine\TrustedPublisher\$($before.Thumbprint)")) {
        throw 'Unexpected certificate path in journal'
    }
    if (Test-Path $path) { Remove-Item -LiteralPath $path }
}
$target = Get-Target
Assert-Baseline $before.Target $target
if (@(Get-WindowsDriver -Online | Where-Object {
    [IO.Path]::GetFileName($_.OriginalFileName) -ieq 'pujjo_adsp_discovery.inf'
}).Count) { throw 'A discovery package remains staged; preserve journal' }
if (@(Get-CimInstance Win32_SystemDriver -Filter "Name='pujjo_adsp_discovery'").Count) {
    throw 'Discovery system driver still registered; preserve journal'
}
foreach ($path in $before.AddedTrust) {
    if (Test-Path -LiteralPath $path) { throw 'Temporary certificate trust remains' }
}
$properties = @{}
foreach ($property in Get-PnpDeviceProperty -InstanceId $target.Child -ErrorAction Stop) {
    if ($property.KeyName -like 'DEVPKEY_Device_*') {
        $properties[$property.KeyName.Substring('DEVPKEY_Device_'.Length)] = $property.Data
    }
}
$disposition = Get-UnboundRollbackDisposition $properties
if ($disposition -eq 'code0-unbound-discrepancy') {
    # Preserve the original journal and observed state in a separate receipt.
    # This is cleanup verification, NOT an assertion of exact baseline restoration.
    $receipt = "$journal.discrepancy.json"
    if (Test-Path -LiteralPath $receipt) { throw 'Existing discrepancy receipt; preserve journal' }
    [pscustomobject]@{
        OriginalJournal=$before; Disposition=$disposition; Target=$target
        ProblemCode=$properties.ProblemCode; DevNodeStatus=$properties.DevNodeStatus
        ConfigFlags=$properties.ConfigFlags; InstallState=$properties.InstallState
        HasProblem=$properties.HasProblem
    } | ConvertTo-Json -Depth 6 | Out-File -LiteralPath $receipt -NoClobber -Encoding utf8 -ErrorAction Stop
    Write-Warning "Package and temporary trust removed, but Code 28 was not restored. Evidence: $receipt"
}
Remove-Item -LiteralPath $journal
Write-Host "Cleanup disposition: $disposition. Parent and HDMI codec bindings match the baseline. Verify playback manually."
