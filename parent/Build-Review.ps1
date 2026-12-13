# SPDX-License-Identifier: BSD-3-Clause
# Build from a Git object into a new directory. No signing or deployment.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$CoolStarRepo,
    [Parameter(Mandatory)][string]$Destination,
    [string]$MSBuild = 'msbuild.exe'
)
$ErrorActionPreference = 'Stop'
$revision = '76dbc244c36645796df03c53ddc6122e059e2d62'
$root = (Resolve-Path "$PSScriptRoot\..").Path
$source = (Resolve-Path -LiteralPath $CoolStarRepo).Path
$out = (New-Item -ItemType Directory -Path $Destination).FullName
$zip = Join-Path $out 'upstream.zip'
git -C $source archive --format=zip "--output=$zip" $revision sklhdaudbus LICENSE.txt
if ($LASTEXITCODE) { throw 'Missing pinned CoolStar source' }
Expand-Archive -LiteralPath $zip -DestinationPath $out
git -C $out apply --no-index --whitespace=error "$PSScriptRoot\coolstar.patch"
if ($LASTEXITCODE) { throw 'Parent overlay failed to apply' }
$dir = Join-Path $out 'sklhdaudbus'
$project = Join-Path $dir 'sklhdaudbus.vcxproj'
if (!(Select-String -LiteralPath $project -SimpleMatch 'PUJJO_PARENT_STAGING_ONLY') -or
    (Select-String -LiteralPath $project -SimpleMatch '<Inf Include=')) {
    throw 'Expected the isolated review project'
}
$unsafe = Get-ChildItem -LiteralPath $dir -Filter *.cpp |
    Select-String -Pattern 'MmGetPhysicalAddress|MmGetMdlPfnArray|MmAllocateContiguousMemory'
if ($unsafe) { throw 'A raw DMA path remains' }
foreach ($configuration in 'Debug','Release') {
    $log = Join-Path $out "$configuration.log"
    & $MSBuild $project /t:Rebuild /p:Platform=x64 "/p:Configuration=$configuration" `
        "/p:PujjoRoot=$root" /p:WindowsTargetPlatformVersion=10.0.26100.0 `
        /p:TargetPlatformVersion=10.0.26100.0 /p:SignMode=Off /nr:false /v:minimal `
        /fl "/flp:LogFile=$log;Verbosity=normal"
    if ($LASTEXITCODE) { throw "Parent build failed ($configuration)" }
    $binary = Join-Path $dir "x64\$configuration\pujjo_parent_review.sys"
    Get-FileHash -LiteralPath $binary -Algorithm SHA256
}
