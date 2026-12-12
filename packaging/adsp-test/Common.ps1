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

# Classify only an unbound, non-started child. Code 0 alone is insufficient.
# cfg.h: DN_DRIVER_LOADED=0x2, DN_STARTED=0x8, DN_HAS_PROBLEM=0x400.
function Get-UnboundRollbackDisposition([hashtable]$Properties) {
    foreach ($name in 'ProblemCode','DevNodeStatus','HasProblem') {
        if (!$Properties.ContainsKey($name) -or $null -eq $Properties[$name]) {
            throw "Missing child state property: $name"
        }
    }
    foreach ($name in 'Driver','DriverInfPath','Service') {
        if ($Properties.ContainsKey($name) -and
            ![string]::IsNullOrWhiteSpace([string]$Properties[$name])) {
            throw "Child still reports a binding: $name"
        }
    }
    # Also reject pending enumeration, restart or removal.
    if (($Properties.DevNodeStatus -band 0x0004012A) -ne 0) {
        throw 'Child still loaded, started or transitioning'
    }
    if ($Properties.ProblemCode -eq 28 -and $Properties.HasProblem -eq $true -and
        ($Properties.DevNodeStatus -band 0x400) -ne 0) {
        return 'code28-unbound'
    }
    foreach ($name in 'ConfigFlags','InstallState') {
        if (!$Properties.ContainsKey($name) -or $null -eq $Properties[$name]) {
            throw "Missing child state property: $name"
        }
    }
    if ($Properties.ProblemCode -eq 0 -and $Properties.HasProblem -eq $false -and
        ($Properties.DevNodeStatus -band 0x400) -eq 0 -and
        $Properties.ConfigFlags -eq 0 -and $Properties.InstallState -eq 0) {
        return 'code0-unbound-discrepancy'
    }
    throw 'Unexpected unbound ADSP child state; preserve journal'
}
