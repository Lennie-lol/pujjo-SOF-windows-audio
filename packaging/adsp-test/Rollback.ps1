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
if ((Get-Property $target.Child 'ProblemCode') -ne 28) { throw 'ADSP child did not return to Code 28' }
Remove-Item -LiteralPath $journal
Write-Host 'Discovery package removed. Parent and HDMI codec bindings match the baseline. Verify playback manually.'
