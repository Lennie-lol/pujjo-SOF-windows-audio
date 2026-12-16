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
git -C $out apply --no-index --whitespace=error (Join-Path $PSScriptRoot 'coolstar.patch')
if ($LASTEXITCODE) { throw 'Parent overlay failed to apply' }
$dir = Join-Path $out 'sklhdaudbus'
$project = Join-Path $dir 'sklhdaudbus.vcxproj'
if (!(Select-String -LiteralPath $project -SimpleMatch 'PUJJO_PARENT_STAGING_ONLY') -or
    (Select-String -LiteralPath $project -SimpleMatch '<Inf Include=')) {
    throw 'Expected the isolated review project'
}
# Check the actual overlay, including relative source paths. Link-map
# checks in CI independently verify what survived optimization.
[xml]$xml = Get-Content -LiteralPath $project -Raw
$units = @($xml.SelectNodes("//*[local-name()='ClCompile'][@Include]") | ForEach-Object { $_.GetAttribute('Include') })
$expected = @(
    'sklhdaudbus.cpp', 'buspdo.cpp',
    '$(PujjoRoot)\parent\PujjoBootFdo.cpp', '$(PujjoRoot)\parent\PujjoParent.cpp',
    '$(PujjoRoot)\parent\PujjoAdmission.cpp', '$(PujjoRoot)\src\driver\PujjoDmaPlan.c',
    '$(PujjoRoot)\src\driver\PujjoIpc4Protocol.c', '$(PujjoRoot)\src\driver\Loader.c',
    '$(PujjoRoot)\src\driver\PujjoBoardId.c', '$(PujjoRoot)\src\driver\PujjoBoardGuard.c'
)
if (Compare-Object $expected $units) { throw 'Unexpected parent compilation units' }
$pdo = Join-Path $dir 'buspdo.cpp'
if ((Select-String -LiteralPath $pdo -SimpleMatch 'CSAUDIO\\') -or
    !(Select-String -LiteralPath $pdo -SimpleMatch 'PJBOOT\\ADSP_8086_54C8_V3')) {
    throw 'Expected an isolated ADSP PDO'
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
