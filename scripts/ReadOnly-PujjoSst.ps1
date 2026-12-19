# SPDX-License-Identifier: BSD-3-Clause
# Windows PowerShell 5.1+. No staging, device changes or ACPI method calls.
[CmdletBinding()]
param([string]$Directory = (Join-Path $PWD ("Pujjo-SST-" + (Get-Date -Format yyyyMMdd-HHmmss))))
$ErrorActionPreference = 'Stop'
if ($env:OS -ne 'Windows_NT') { throw 'Requires Windows on the target machine' }
$dir = (New-Item -ItemType Directory -Path $Directory).FullName
$models = @('PCI\VEN_8086&DEV_54C8&CC_0401','PCI\VEN_8086&DEV_54C8&CC_040380')
$devices = @(foreach ($d in Get-PnpDevice -PresentOnly) {
    if ($d.InstanceId -notmatch '^(PCI\\VEN_8086&DEV_54C8|ACPI\\(RTL5682|RTL1019)|INTELAUDIO\\|CSAUDIO\\|HDAUDIO\\)' -and
        $d.Class -notin 'AudioEndpoint','MEDIA','Display') { continue }
    $row = [ordered]@{Id=$d.InstanceId; Name=$d.FriendlyName; Status=$d.Status; Class=$d.Class}
    try {
        foreach ($p in Get-PnpDeviceProperty -InstanceId $d.InstanceId) {
            if ($p.KeyName -match '^DEVPKEY_Device_(HardwareIds|CompatibleIds|Parent|Service|DriverInfPath|DriverVersion|ProblemCode|MatchingDeviceId|DmaRemappingPolicy)$') {
                $row[$Matches[1]] = $p.Data
            }
        }
    } catch { $row['PropertyError'] = $_.Exception.Message }
    if ($d.InstanceId -like 'PCI\VEN_8086&DEV_54C8*') {
        $ids = @($row['HardwareIds']) + @($row['CompatibleIds'])
        $row['MatchingBusIds12571'] = @($models | Where-Object { $ids -contains $_ })
    }
    [pscustomobject]$row
})
try { $nhlt = & "$PSScriptRoot\Export-PujjoNhlt.ps1" -Path (Join-Path $dir 'NHLT.bin') }
catch { $nhlt = @{Error=$_.Exception.Message} }

# Windows' registry cache can omit tables. A literal GUID alone cannot prove method semantics.
$needle = [BitConverter]::ToString(([guid]'A69F886E-6CEB-4594-A41F-7B5DCE24C553').ToByteArray())
$aml = @(foreach ($kind in 'DSDT','SSDT') {
    try {
        $keys = Get-ChildItem -LiteralPath "HKLM:\HARDWARE\ACPI\$kind" -Recurse
        foreach ($key in $keys) {
            foreach ($name in $key.GetValueNames()) {
                $raw = $key.GetValue($name)
                if ($raw -isnot [byte[]] -or $raw.Length -lt 36 -or $raw.Length -gt 4MB) { continue }
                if ([Text.Encoding]::ASCII.GetString($raw,0,4) -ne $kind) { continue }
                [pscustomobject]@{Table=$kind; Bytes=$raw.Length
                    OemTableId=[Text.Encoding]::ASCII.GetString($raw,16,8)
                    NhltGuidLiteral=[BitConverter]::ToString($raw).Contains($needle)}
            }
        }
    } catch { [pscustomobject]@{Table=$kind; Error=$_.Exception.Message} }
})
$report = [ordered]@{
    Utc=[datetime]::UtcNow.ToString('o')
    Machine=Get-CimInstance Win32_ComputerSystem | Select-Object Manufacturer,Model
    Bios=(Get-CimInstance Win32_BIOS).SMBIOSBIOSVersion
    OS=Get-CimInstance Win32_OperatingSystem | Select-Object Version,BuildNumber,OSArchitecture
    Devices=$devices
    NativeNhlt=$nhlt
    CachedAmlOnly=$aml
}
$report | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $dir 'inventory.json') -Encoding UTF8
Write-Output $dir
