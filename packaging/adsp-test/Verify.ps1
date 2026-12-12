#Requires -RunAsAdministrator
. "$PSScriptRoot/Common.ps1"
$before = Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
$target = Get-Target
Assert-Baseline $before.Target $target
$packages = @(Get-DiscoveryPackage)
if ($packages.Count -ne 1 -or (Get-Property $target.Child 'DriverInfPath') -ne $packages[0].Driver -or
    (Get-PnpDevice -InstanceId $target.Child).Status -ne 'OK') { throw 'Discovery binding was not confirmed' }
$key = "HKLM:\SYSTEM\CurrentControlSet\Enum\$($target.Child)\Device Parameters"
$report = Get-ItemPropertyValue -LiteralPath $key -Name PujjoAdspDiscovery
if ($report -notmatch '^schema=1;state=complete;.*;bootAuthorized=0$') { throw "Incomplete discovery report: $report" }
$report
Write-Host 'Parent and HDMI codec bindings match the baseline. Verify playback manually.'
