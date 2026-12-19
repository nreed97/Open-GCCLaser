# Builds the test-signed driver package in build\x64\package. No admin needed.
# Creates (once) a self-signed code-signing cert in CurrentUser\My named
# "Open-GCCLaser Test Signing" and exports its public part to package\OpenGCCLaserTest.cer.
param([string]$Config = 'release')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$bin  = Join-Path $root "build\x64\$Config"
$pkg  = Join-Path $root 'build\x64\package'
$sdk  = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.22621.0\x64'
$subject = 'CN=Open-GCCLaser Test Signing'

if (Test-Path $pkg) { Remove-Item $pkg -Recurse -Force }
New-Item -ItemType Directory $pkg | Out-Null
Copy-Item "$bin\msplot64.dll", "$bin\msplui64.dll" $pkg
Copy-Item (Join-Path $root 'src\mini\hpgl2pen\hpgl2pen.pcd'), (Join-Path $root 'src\mini\hp75036\hp75036.pcd') $pkg
Copy-Item (Join-Path $PSScriptRoot 'msplot64_test.inf') $pkg

$cert = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $subject -and $_.NotAfter -gt (Get-Date) } | Select-Object -First 1
if (-not $cert) {
    $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $subject `
        -CertStoreLocation Cert:\CurrentUser\My -KeyAlgorithm RSA -KeyLength 3072 `
        -HashAlgorithm SHA256 -NotAfter (Get-Date).AddYears(5)
}
Export-Certificate -Cert $cert -FilePath (Join-Path $pkg 'OpenGCCLaserTest.cer') | Out-Null

# Sign the binaries, then catalog every file in the package and sign the catalog.
# Dual-sign: SHA-1 first (Windows 7 without the SHA-2 update), then a SHA-256 signature appended.
function Sign-Dual([string[]]$files) {
    & "$sdk\signtool.exe" sign /q /fd SHA1 /sha1 $cert.Thumbprint @files
    if ($LASTEXITCODE) { throw "signtool sha1 failed: $files" }
    & "$sdk\signtool.exe" sign /q /as /fd SHA256 /sha1 $cert.Thumbprint @files
    if ($LASTEXITCODE) { throw "signtool sha256 failed: $files" }
}
Sign-Dual @("$pkg\msplot64.dll", "$pkg\msplui64.dll")

$cdf = @"
[CatalogHeader]
Name=msplot64.cat
ResultDir=$pkg
PublicVersion=0x0000001
EncodingType=0x00010001
CATATTR1=0x10010001:OSAttr:2:6.1,2:6.2,2:6.3,2:10.0

[CatalogFiles]
<hash>msplot64_test.inf=$pkg\msplot64_test.inf
<hash>msplot64.dll=$pkg\msplot64.dll
<hash>msplui64.dll=$pkg\msplui64.dll
<hash>hpgl2pen.pcd=$pkg\hpgl2pen.pcd
<hash>hp75036.pcd=$pkg\hp75036.pcd
"@
$cdfPath = Join-Path $root 'build\x64\msplot64.cdf'
Set-Content -Path $cdfPath -Value $cdf -Encoding ascii
& "$sdk\makecat.exe" -v $cdfPath | Out-Null
if ($LASTEXITCODE) { throw 'makecat failed' }
# A catalog holds only one signature, so make two packages:
#   package\       SHA-256 catalog signature (Windows 8.1/10/11)
#   package-win7\  SHA-1 catalog signature (Windows 7 without the SHA-2 update)
$pkg7 = Join-Path $root 'build\x64\package-win7'
if (Test-Path $pkg7) { Remove-Item $pkg7 -Recurse -Force }
Copy-Item $pkg $pkg7 -Recurse
& "$sdk\signtool.exe" sign /q /fd SHA256 /sha1 $cert.Thumbprint "$pkg\msplot64.cat"
if ($LASTEXITCODE) { throw 'signtool (cat sha256) failed' }
& "$sdk\signtool.exe" sign /q /fd SHA1 /sha1 $cert.Thumbprint "$pkg7\msplot64.cat"
if ($LASTEXITCODE) { throw 'signtool (cat sha1) failed' }

Copy-Item (Join-Path $PSScriptRoot 'install-win7.cmd'), (Join-Path $PSScriptRoot 'uninstall-win7.cmd') $pkg7
$zip = Join-Path $root 'build\x64\OpenGCCLaser-test-driver-win7-x64.zip'
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path "$pkg7\*" -DestinationPath $zip
Write-Host "Zip for other PCs: $zip"
Write-Host "Package ready: $pkg"
Write-Host "Cert thumbprint: $($cert.Thumbprint)"
Get-ChildItem $pkg | Select-Object Name, Length | Format-Table -AutoSize
