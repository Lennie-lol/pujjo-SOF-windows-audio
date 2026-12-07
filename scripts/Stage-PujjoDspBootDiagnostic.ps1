# SPDX-License-Identifier: BSD-3-Clause
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string]$BinaryDirectory,
    [Parameter(Mandatory)] [string]$OutputDirectory,
    [Parameter(Mandatory)] [ValidatePattern('^[0-9a-f]{40}$')] [string]$SourceRevision,
    [string]$KitVersion = '10.0.26100.0',
    [switch]$DmaPreflight,
    [switch]$RomPreflight
)
$ErrorActionPreference = 'Stop'
if ($RomPreflight -and $DmaPreflight) { throw 'Conflicting diagnostic variants' }
$kitRoot = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$infVerif = @(
    (Join-Path $kitRoot "Tools\$KitVersion\x64\InfVerif.exe")
    (Join-Path $kitRoot "bin\$KitVersion\x64\InfVerif.exe")
) | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
$inf2Cat = Join-Path $kitRoot "bin\$KitVersion\x86\Inf2Cat.exe"
if (!$infVerif -or !(Test-Path -LiteralPath $inf2Cat -PathType Leaf)) { throw 'Missing WDK validation tools' }
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $output) { throw 'Output must be a new directory' }
$package = New-Item -ItemType Directory -Path (Join-Path $output 'submission') -Force
$inf = Join-Path $package.FullName 'sof_dsp.inf'
$sys = Join-Path $package.FullName 'sof_dsp.sys'
$cat = Join-Path $package.FullName 'sof_dsp.cat'
$sourceInf = if ($RomPreflight) { 'pujjo_dsp_rom_preflight.inx' } elseif ($DmaPreflight) { 'pujjo_dsp_dma_preflight.inx' } else { 'pujjo_dsp_boot_only.inx' }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('..\packaging\diagnostics\' + $sourceInf)) -Destination $inf
Copy-Item -LiteralPath (Join-Path $BinaryDirectory 'sof_dsp.sys') -Destination $sys
if ((Get-AuthenticodeSignature $sys).Status -ne 'NotSigned') { throw 'Expected unsigned diagnostic' }
& $infVerif /w /v $inf
if ($LASTEXITCODE -ne 0) { throw 'DSP diagnostic InfVerif failed' }
& $inf2Cat "/driver:$($package.FullName)" '/os:10_GE_X64'
if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $cat -PathType Leaf)) { throw 'DSP diagnostic Inf2Cat failed' }
Get-FileHash -Algorithm SHA256 -LiteralPath $inf,$sys,$cat |
    Select-Object Algorithm,Hash,@{Name='File';Expression={Split-Path -Leaf $_.Path}} |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'sha256.json')
$notice = @(
    "Source revision $SourceRevision"
    $(if ($RomPreflight) { 'Package version 0.0.17.0; distinct from previous signed packages.' } elseif ($DmaPreflight) { 'Package version 0.0.25.0; distinct from previous signed packages.' } else { 'Package version 0.0.8.0; distinct from previous signed packages.' })
    $(if ($RomPreflight) { 'UNSIGNED ROM readiness diagnostic; forced-safe defaults; read-only controller and PCI capability snapshot; no DMA enabler or IRQ; D3cold device and bus capability queries only; DMA and firmware execution locked; not hardware verified, signed or authorized for installation.' } elseif ($DmaPreflight) { 'UNSIGNED host-buffer admission preflight; forced-safe defaults; unpublished common buffers and MDL-backed mappings only; seven directional IOMMU mappings; DMA and firmware execution locked; not hardware verified, signed or authorized for installation.' } else { 'UNSIGNED DSP diagnostic submission input; forced-safe defaults; one-shot read-only resource probe only; DMA and firmware execution locked; not hardware verified, signed or authorized for installation.' })
    'Microsoft kernel-policy signing and catalog membership verification required.'
    'No firmware is bundled. Required pinned firmware: 707036 bytes; SHA256 bc83cffa1bb5a4a8da24bbc7bb7040bd744f1e0c63e3d16151d1769ac8ae8214.'
    'Embedded DMIC bytes are read-only evidence; no replacement NHLT activated, PortCls package, codec or amplifier control. No installer.'
)

Set-Content -LiteralPath (Join-Path $output 'UNSIGNED-SUBMISSION-ONLY.txt') -Value $notice
if ($DmaPreflight -or $RomPreflight) {
    foreach ($script in @('Verify-PujjoDspBootDiagnostic.ps1','Verify-PujjoLocalDiagnostic.ps1')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $script) -Destination $output
    }
    $review = if ($RomPreflight) { 'PUJJO_ROM_BOOT_V17.md' } else { 'PUJJO_DMA_PERMISSIONS_V25.md' }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('..\docs\' + $review)) -Destination $output
    if ($RomPreflight) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'ReadOnly-PujjoPowerAcpiEvidence.ps1') -Destination $output
        foreach ($doc in @('PUJJO_ROM_BOOT_V16.md','PUJJO_LOCAL_TEST_SIGNING.md')) {
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('..\docs\' + $doc)) -Destination $output
        }
    }
}
