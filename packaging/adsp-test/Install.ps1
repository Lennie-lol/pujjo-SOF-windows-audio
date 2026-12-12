#Requires -RunAsAdministrator
. "$PSScriptRoot/Common.ps1"
if (Test-Path $journal) { throw 'Existing rollback journal. Run Rollback.ps1 first.' }
$target = Get-Target
if ((Get-Property $target.Child 'ProblemCode') -ne 28 -or @(Get-DiscoveryPackage).Count) {
    throw 'Expected an unbound Code 28 child and no existing discovery package'
}
$settings = & bcdedit.exe /enum '{current}'
if ($LASTEXITCODE -ne 0 -or -not ($settings -match '^\s*testsigning\s+Yes\s*$')) {
    throw 'This package requires test signing already active on the DUT. Boot settings were not changed.'
}
foreach ($line in Get-Content "$PSScriptRoot/SHA256SUMS.txt") {
    if ($line -notmatch '^([A-F0-9]{64})  (driver/pujjo_adsp_discovery\.(?:sys|cat|inf))$' -or
        (Get-FileHash (Join-Path $PSScriptRoot $Matches[2])).Hash -ne $Matches[1]) { throw 'Package hash mismatch' }
}
$cer = Join-Path $PSScriptRoot 'discovery-test.cer'
$certificate = [Security.Cryptography.X509Certificates.X509Certificate2]::new($cer)
if ($certificate.Subject -ne 'CN=Pujjo ADSP Discovery 9dd5b07 Test' -or
    $certificate.NotAfter -le (Get-Date)) { throw 'Unexpected or expired test certificate' }
$certPaths = @('Root','TrustedPublisher' | ForEach-Object { "Cert:\LocalMachine\$_\$($certificate.Thumbprint)" })
$added = @($certPaths | Where-Object { -not (Test-Path $_) })
[pscustomobject]@{ Target=$target; AddedTrust=$added; Thumbprint=$certificate.Thumbprint } |
    ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $journal
foreach ($path in $added) {
    Import-Certificate -FilePath $cer -CertStoreLocation ($path.Substring(0,$path.LastIndexOf('\'))) | Out-Null
}
foreach ($extension in 'sys','cat') {
    $signature = Get-AuthenticodeSignature "$PSScriptRoot/driver/pujjo_adsp_discovery.$extension"
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Thumbprint -ne $certificate.Thumbprint) {
        throw 'Package signature mismatch. Run Rollback.ps1.'
    }
}
& pnputil.exe /add-driver "$PSScriptRoot/driver/pujjo_adsp_discovery.inf" /install
if ($LASTEXITCODE -ne 0) { throw 'Installation did not complete normally. Run Rollback.ps1.' }
& "$PSScriptRoot/Verify.ps1"
