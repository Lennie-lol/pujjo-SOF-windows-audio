$ErrorActionPreference = 'Stop'
$childId = 'CSAUDIO\ADSP&CTLR_VEN_8086&CTLR_DEV_54C8'
$journal = Join-Path $PSScriptRoot 'rollback-state.json'
function Get-Property($Id, $Key) {
    (Get-PnpDeviceProperty -InstanceId $Id -KeyName "DEVPKEY_Device_$Key").Data
}
function Get-Target {
    $present = @(Get-PnpDevice -PresentOnly)
    $children = @($present | Where-Object InstanceId -Like "$childId\*")
    if ($children.Count -ne 1) { throw 'Expected exactly one Pujjo ADSP child' }
    $id = $children[0].InstanceId
    if ($childId -notin @(Get-Property $id 'HardwareIds')) { throw 'ADSP hardware ID mismatch' }
    $parent = Get-Property $id 'Parent'
    if ($parent -notlike 'PCI\VEN_8086&DEV_54C8&*') { throw 'Unexpected ADSP parent' }
    $signed = @(Get-CimInstance Win32_PnPSignedDriver | Where-Object DeviceID -EQ $parent)
    if ($signed.Count -ne 1 -or $signed[0].DriverProviderName -ne 'CoolStar' -or
        $signed[0].DriverVersion -ne '1.0.6.0') { throw 'Expected CoolStar bus version 1.0.6.0' }
    $hdmi = @($present | Where-Object {
        $_.InstanceId -match '^HDAUDIO\\(?:SGPC_)?FUNC_01&VEN_8086&DEV_281C&' -and
        (Get-Property $_.InstanceId 'Parent') -eq $parent
    })
    if ($hdmi.Count -ne 1 -or $hdmi[0].Status -ne 'OK' -or
        (Get-PnpDevice -InstanceId $parent).Status -ne 'OK') { throw 'Expected healthy parent and HDMI codec' }
    [pscustomobject]@{ Child=$id; Parent=$parent; ParentInf=$signed[0].InfName
        Hdmi=$hdmi[0].InstanceId; HdmiInf=(Get-Property $hdmi[0].InstanceId 'DriverInfPath') }
}
function Get-DiscoveryPackage {
    Get-WindowsDriver -Online | Where-Object {
        [IO.Path]::GetFileName($_.OriginalFileName) -ieq 'pujjo_adsp_discovery.inf' -and
        $_.ProviderName -eq 'Pujjo SOF Windows Audio Project' -and [string]$_.Version -eq '0.0.28.0'
    }
}
function Assert-Baseline($Before, $After) {
    foreach ($name in 'Child','Parent','ParentInf','Hdmi','HdmiInf') {
        if ($Before.$name -ne $After.$name) { throw "PnP baseline changed: $name" }
    }
}
