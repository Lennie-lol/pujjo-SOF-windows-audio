# SPDX-License-Identifier: BSD-3-Clause
# Read local state only. Redirect stdout to a file to keep the report.
[CmdletBinding()]
param([Parameter(Mandatory)][ValidateSet('HP','Dell','Pujjo')][string]$Machine)
$ErrorActionPreference = 'Stop'
$report = [ordered]@{
    role = $Machine
    utc = [DateTime]::UtcNow.ToString('o')
    computer = Get-CimInstance Win32_ComputerSystem | Select-Object Manufacturer,Model
    os = Get-CimInstance Win32_OperatingSystem | Select-Object Caption,Version,BuildNumber
    bios = (Get-CimInstance Win32_BIOS).SMBIOSBIOSVersion
}
if ($Machine -eq 'HP') {
    $kits = Join-Path (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10 'Include'
    $report.wdk = @(Get-ChildItem -LiteralPath $kits -Directory | Where-Object {
        Test-Path (Join-Path $_.FullName 'km\wdm.h')
    } | Select-Object -ExpandProperty Name)
    $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $report.visualStudio = @(& $vswhere -products '*' -property installationVersion)
    }
} else {
    $dev = if ($Machine -eq 'Pujjo') { '54C8' } else { '3198' }
    $all = @(Get-PnpDevice -PresentOnly)
    $parents = @($all | Where-Object { $_.InstanceId -like "PCI\VEN_8086&DEV_$dev*" })
    $targets = @($all | Where-Object {
        $_.InstanceId -like "CSAUDIO\ADSP&CTLR_VEN_8086&CTLR_DEV_$dev*" -or
        $_.InstanceId -like "PCI\VEN_8086&DEV_$dev*" -or
        $_.InstanceId -like 'HDAUDIO\*' -or
        $_.InstanceId -like 'CSAUDIO\*' -or
        ($_.Class -eq 'MEDIA' -and $_.FriendlyName -match 'Display Audio|CoolStar|SOF')
    })
    $report.expectedPciId = "8086:$dev"
    $report.matchingParents = $parents.Count
    $report.devices = @(foreach ($device in $targets) {
        $id = $device.InstanceId
        $row = [ordered]@{ id=$id; name=$device.FriendlyName; status=$device.Status }
        foreach ($key in 'Parent','Service','DriverInfPath','DriverVersion','DriverProvider',
            'ProblemCode','DevNodeStatus','ConfigFlags','InstallState','LocationPaths',
            'BusNumber','Address','DmaRemappingPolicy') {
            $row[$key] = $null
            try {
                $prop = Get-PnpDeviceProperty -InstanceId $id -KeyName "DEVPKEY_Device_$key" -ErrorAction Stop
                if ($prop.Type -ne 'Empty') { $row[$key] = $prop.Data }
            } catch { $row[$key] = $null }
        }
        if ($row.Service -and $row.Service -match '^[\w.-]+$') {
            $reg = "HKLM:\SYSTEM\CurrentControlSet\Services\$($row.Service)"
            $raw = (Get-ItemProperty -LiteralPath $reg -Name ImagePath -ErrorAction SilentlyContinue).ImagePath
            if ($raw) {
                $file = [Environment]::ExpandEnvironmentVariables($raw.Trim('"'))
                $file = $file -replace '^\\SystemRoot\\',"$env:SystemRoot\" -replace '^\\\?\?\\',''
                if ($file -match '^System32\\') { $file = Join-Path $env:SystemRoot $file }
                if ($file -like "$env:SystemRoot\*.sys" -and (Test-Path -LiteralPath $file -PathType Leaf)) {
                    $row.driverFile = Split-Path -Leaf $file
                    $row.sha256 = (Get-FileHash -LiteralPath $file -ErrorAction SilentlyContinue).Hash
                }
            }
        }
        [pscustomobject]$row
    })
    $report.availableDmaLogs = @(Get-WinEvent -ListLog '*IOMMU*','*DMA*' -ErrorAction SilentlyContinue |
        Select-Object LogName,IsEnabled,RecordCount)
    $report.recentEvents = @(Get-WinEvent -FilterHashtable @{
        LogName='System'; StartTime=(Get-Date).AddDays(-14)
        ProviderName='Microsoft-Windows-Kernel-PnP','Microsoft-Windows-HAL','Microsoft-Windows-WHEA-Logger'
    } -ErrorAction SilentlyContinue | Where-Object {
        $_.Message -match "$dev|IOMMU|DMAR|sklhdaudbus|cbsof"
    } | Select-Object -First 30 TimeCreated,ProviderName,Id,LevelDisplayName,Message)
}
[pscustomobject]$report | ConvertTo-Json -Depth 7
