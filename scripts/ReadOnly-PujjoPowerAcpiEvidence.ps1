# SPDX-License-Identifier: BSD-3-Clause
# Queries Windows' ACPI table provider; never evaluates AML, accesses device
# registers, installs a service/driver, or changes power/reset policy.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'

$boards = @(Get-CimInstance Win32_BaseBoard)
if ($boards.Count -ne 1 -or $boards[0].Manufacturer -ne 'Google' -or
    $boards[0].Product -ne 'Pujjo' -or $boards[0].Version -ne 'rev3') {
    throw 'Physical Google Pujjo rev3 required; no evidence collected.'
}
$dsp = @(Get-PnpDevice -PresentOnly | Where-Object {
    $_.InstanceId -match '^PCI\\VEN_8086&DEV_54C8&SUBSYS_00000000(?:&|\\)'
})
if ($dsp.Count -ne 1) { throw 'Expected exactly one present Pujjo DSP.' }
$bios = Get-CimInstance Win32_BIOS
$locations = @()
try {
    $locations = @((Get-PnpDeviceProperty -InstanceId $dsp[0].InstanceId -KeyName DEVPKEY_Device_LocationPaths).Data)
} catch { Write-Warning 'DSP location paths unavailable.' }

if (-not ('PujjoV17.TableReader' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
namespace PujjoV17 {
    public static class TableReader {
        const uint Acpi = 0x41435049;
        const uint MaxTable = 16 * 1024 * 1024;
        [DllImport("kernel32.dll", SetLastError=true)]
        static extern uint EnumSystemFirmwareTables(uint provider, [Out] byte[] buffer, uint size);
        [DllImport("kernel32.dll", SetLastError=true)]
        static extern uint GetSystemFirmwareTable(uint provider, uint id, [Out] byte[] buffer, uint size);
        public static string[] Inventory() {
            uint n = EnumSystemFirmwareTables(Acpi, null, 0);
            if (n == 0 || n > 65536 || (n % 4) != 0)
                throw new InvalidOperationException("ACPI inventory size unavailable/invalid: " + n);
            byte[] bytes = new byte[(int)n];
            uint written = EnumSystemFirmwareTables(Acpi, bytes, n);
            if (written != n) throw new InvalidOperationException("ACPI inventory changed or failed.");
            string[] ids = new string[bytes.Length / 4];
            for (int i=0; i<ids.Length; i++) ids[i] = Encoding.ASCII.GetString(bytes, i*4, 4);
            return ids;
        }
        public static byte[] Read(string name) {
            if (name != "DSDT" && name != "SSDT" && name != "FACP" && name != "DMAR")
                throw new ArgumentException("Unexpected ACPI signature.");
            uint id = BitConverter.ToUInt32(Encoding.ASCII.GetBytes(name), 0);
            uint n = GetSystemFirmwareTable(Acpi, id, null, 0);
            if (n < 36 || n > MaxTable)
                throw new InvalidOperationException("ACPI table size unavailable/invalid: " + n);
            byte[] bytes = new byte[(int)n];
            uint written = GetSystemFirmwareTable(Acpi, id, bytes, n);
            if (written != n) throw new InvalidOperationException("ACPI table changed or read failed.");
            Validate(name, bytes);
            return bytes;
        }
        // Pure validation also exercised with synthetic inputs in CI.
        public static void Validate(string name, byte[] bytes) {
            if (bytes == null || bytes.Length < 36 || bytes.Length > MaxTable ||
                Encoding.ASCII.GetString(bytes, 0, 4) != name ||
                BitConverter.ToUInt32(bytes, 4) != (uint)bytes.Length)
                throw new InvalidOperationException("ACPI table header invalid.");
            int sum = 0;
            foreach (byte b in bytes) sum = (sum + b) & 255;
            if (sum != 0) throw new InvalidOperationException("ACPI table checksum invalid.");
        }
    }
}
'@
}
$destination = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $destination) { throw 'Output directory must not already exist.' }
$inventory = @()
$inventoryStatus = 'success'
try { $inventory = @([PujjoV17.TableReader]::Inventory()) }
catch { $inventoryStatus = 'unavailable'; Write-Warning $_.Exception.Message }
$folder = New-Item -ItemType Directory -Path $destination
$tables = @()
foreach ($name in @('DSDT','SSDT','FACP','DMAR')) {
    $copies = @($inventory | Where-Object { $_ -ceq $name }).Count
    $row = [ordered]@{ Signature=$name; EnumeratedCopies=$copies; Status='unavailable'; Bytes=0; SHA256=$null }
    try {
        $bytes = [PujjoV17.TableReader]::Read($name)
        $path = Join-Path $folder.FullName ($name + '.aml')
        [IO.File]::WriteAllBytes($path, $bytes)
        $row.Status = 'first-instance-only'
        $row.Bytes = $bytes.Length
        $row.SHA256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash
    } catch {
        $row.Error = $_.Exception.Message
    }
    $tables += [pscustomobject]$row
}
$report = [ordered]@{
    Version='0.0.17.0'
    Board='Google Pujjo rev3'
    Firmware=[string]$bios.SMBIOSBIOSVersion
    DspInstanceId=[string]$dsp[0].InstanceId
    DspLocationPaths=$locations
    InventoryStatus=$inventoryStatus
    Inventory=$inventory
    Tables=$tables
    Limitations='First instance per signature only; missing tables/objects are not proven absent. No AML evaluation. No DMA drain proof or boot authorization.'
}
$report | ConvertTo-Json -Depth 6 | Set-Content -Encoding UTF8 -LiteralPath (Join-Path $folder.FullName 'power-acpi-evidence.json')
Write-Output ('Evidence saved to ' + $folder.FullName)
Write-Warning 'Review raw ACPI tables and the report before sharing. This is static evidence, not DMA drain proof.'
