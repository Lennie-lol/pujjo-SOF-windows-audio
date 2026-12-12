param([Parameter(Mandatory=$true)][string]$Output)
$ErrorActionPreference = 'Stop'
function Invoke-Checked($Tool, [string[]]$Arguments) {
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Tool exited $LASTEXITCODE" }
}
$base = '9dd5b07258ed10bae31be251e9057324a72b9ee9'
Invoke-Checked git @('diff','--exit-code',$base,'--','src/driver','pujjo_adsp_discovery.vcxproj','packaging/diagnostics/pujjo_adsp_discovery.inx')
$kit = "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.0.26100.0"
$sign = "$kit\x64\signtool.exe"
$catTool = "$kit\x86\Inf2Cat.exe"
$infCheck = @( "$kit\x64\InfVerif.exe", "${env:ProgramFiles(x86)}\Windows Kits\10\Tools\10.0.26100.0\x64\InfVerif.exe" ) |
    Where-Object { Test-Path $_ } | Select-Object -First 1
New-Item -ItemType Directory -Path "$Output\driver" | Out-Null
Invoke-Checked msbuild @('pujjo_adsp_discovery.vcxproj','/t:Rebuild','/p:Configuration=Release','/p:Platform=x64',"/p:OutDir=$env:RUNNER_TEMP/adsp-sys/",'/p:TargetPlatformVersion=10.0.26100.0')
Copy-Item "$env:RUNNER_TEMP/adsp-sys/pujjo_adsp_discovery.sys" "$Output/driver"
Copy-Item packaging/diagnostics/pujjo_adsp_discovery.inx "$Output/driver/pujjo_adsp_discovery.inf"
Copy-Item src/driver/adsp/LICENSE-CoolStar.txt $Output
'Common','Install','Verify','Rollback' | ForEach-Object { Copy-Item "packaging/adsp-test/$_.ps1" $Output }
Copy-Item packaging/adsp-test/README.md $Output
$sys = "$Output/driver/pujjo_adsp_discovery.sys"
$cat = "$Output/driver/pujjo_adsp_discovery.cat"
$inf = "$Output/driver/pujjo_adsp_discovery.inf"
$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=Pujjo ADSP Discovery 9dd5b07 Test' -CertStoreLocation Cert:\CurrentUser\My -KeyAlgorithm RSA -KeyLength 3072 -HashAlgorithm SHA256 -KeyExportPolicy NonExportable -NotAfter (Get-Date).AddDays(30)
try {
    Export-Certificate -Cert $cert -FilePath "$Output/discovery-test.cer" | Out-Null
    Import-Certificate -FilePath "$Output/discovery-test.cer" -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
    Invoke-Checked $sign @('sign','/sha1',$cert.Thumbprint,'/fd','SHA256',$sys)
    Invoke-Checked $infCheck @('/w','/v',$inf)
    Invoke-Checked $catTool @("/driver:$Output/driver",'/os:10_GE_X64','/uselocaltime')
    Invoke-Checked $sign @('sign','/sha1',$cert.Thumbprint,'/fd','SHA256',$cat)
    Invoke-Checked $sign @('verify','/pa','/v',$sys)
    Invoke-Checked $sign @('verify','/pa','/v','/c',$cat,$sys)
    Invoke-Checked $sign @('verify','/pa','/v','/c',$cat,$inf)
    Get-ChildItem "$Output/driver" -File | ForEach-Object { '{0}  driver/{1}' -f (Get-FileHash $_.FullName).Hash,$_.Name } |
        Set-Content "$Output/SHA256SUMS.txt" -Encoding ASCII
    "source=$base`nsigner=$($cert.Thumbprint)`nexpires=$($cert.NotAfter.ToString('o'))" | Set-Content "$Output/provenance.txt"
    Get-ChildItem $Output -Filter '*.ps1' | ForEach-Object {
        $tokens = $errors = $null
        [void][System.Management.Automation.Language.Parser]::ParseFile($_.FullName,[ref]$tokens,[ref]$errors)
        if ($errors) { throw ($errors | Out-String) }
    }
} finally {
    Remove-Item "Cert:\LocalMachine\Root\$($cert.Thumbprint)" -ErrorAction SilentlyContinue
    Remove-Item "Cert:\CurrentUser\My\$($cert.Thumbprint)" -DeleteKey -ErrorAction SilentlyContinue
}
