# Builds the test-signed driver packages. No admin needed. Run build.cmd x64 and build.cmd x86 first.
#   build\package\       SHA-256 signed catalog (Windows 8.1/10/11), x64 + x86
#   build\package-win7\  SHA-1 signed catalog (Windows 7, with or without the SHA-2 update), x64 + x86,
#                        plus install-win7.cmd / uninstall-win7.cmd, zipped to build\OpenGCCLaser-test-driver-win7.zip
# Creates (once) a self-signed code-signing cert in CurrentUser\My named
# "Open-GCCLaser Test Signing" and exports its public part to OpenGCCLaserTest.cer.
param([string]$Config = 'release')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$pkg  = Join-Path $root 'build\package'
$pkg7 = Join-Path $root 'build\package-win7'
$sdk  = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.22621.0\x64'
$subject = 'CN=Open-GCCLaser Test Signing'
$arches = @{ amd64 = 'x64'; x86 = 'x86' }   # package folder -> build folder

if (Test-Path $pkg) { Remove-Item $pkg -Recurse -Force }
New-Item -ItemType Directory $pkg | Out-Null
foreach ($a in $arches.Keys) {
    $bin = Join-Path $root "build\$($arches[$a])\$Config"
    if (-not (Test-Path "$bin\oglplot.dll")) { throw "Missing $bin\oglplot.dll - run build.cmd $($arches[$a])" }
    New-Item -ItemType Directory "$pkg\$a" | Out-Null
    Copy-Item "$bin\oglplot.dll", "$bin\oglplui.dll" "$pkg\$a"
}
Copy-Item (Join-Path $root 'src\mini\hpgl2pen\hpgl2pen.pcd'), (Join-Path $root 'src\mini\hp75036\hp75036.pcd'), (Join-Path $root 'src\mini\mercury\mercury.pcd') $pkg
Copy-Item (Join-Path $PSScriptRoot 'mercury.ini') $pkg
Copy-Item (Join-Path $PSScriptRoot 'ogl_test.inf') $pkg

$cert = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $subject -and $_.NotAfter -gt (Get-Date) } | Select-Object -First 1
if (-not $cert) {
    $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $subject `
        -CertStoreLocation Cert:\CurrentUser\My -KeyAlgorithm RSA -KeyLength 3072 `
        -HashAlgorithm SHA256 -NotAfter (Get-Date).AddYears(5)
}
Export-Certificate -Cert $cert -FilePath (Join-Path $pkg 'OpenGCCLaserTest.cer') | Out-Null

# Dual-sign the DLLs: SHA-1 first (Windows 7 without the SHA-2 update), then SHA-256 appended.
$dlls = foreach ($a in $arches.Keys) { "$pkg\$a\oglplot.dll"; "$pkg\$a\oglplui.dll" }
& "$sdk\signtool.exe" sign /q /fd SHA1 /sha1 $cert.Thumbprint @dlls
if ($LASTEXITCODE) { throw 'signtool sha1 failed' }
& "$sdk\signtool.exe" sign /q /as /fd SHA256 /sha1 $cert.Thumbprint @dlls
if ($LASTEXITCODE) { throw 'signtool sha256 failed' }

# Catalog with SHA-1 file hashes (readable by Windows 7), OS list 6.1 (Win7) to 10.0.
$entries = @("<hash>ogl_test.inf=$pkg\ogl_test.inf", "<hash>hpgl2pen.pcd=$pkg\hpgl2pen.pcd", "<hash>hp75036.pcd=$pkg\hp75036.pcd", "<hash>mercury.pcd=$pkg\mercury.pcd", "<hash>mercury.ini=$pkg\mercury.ini")
foreach ($a in $arches.Keys) { foreach ($f in 'oglplot.dll','oglplui.dll') { $entries += "<hash>${a}_$f=$pkg\$a\$f" } }
$cdf = @"
[CatalogHeader]
Name=ogl_test.cat
ResultDir=$pkg
PublicVersion=0x0000001
EncodingType=0x00010001
CATATTR1=0x10010001:OSAttr:2:6.1,2:6.2,2:6.3,2:10.0

[CatalogFiles]
$($entries -join "`r`n")
"@
$cdfPath = Join-Path $root 'build\ogl_test.cdf'
Set-Content -Path $cdfPath -Value $cdf -Encoding ascii
& "$sdk\makecat.exe" -v $cdfPath | Out-Null
if ($LASTEXITCODE) { throw 'makecat failed' }

# A catalog holds only one signature, so the two packages differ only in the catalog's signature.
if (Test-Path $pkg7) { Remove-Item $pkg7 -Recurse -Force }
Copy-Item $pkg $pkg7 -Recurse
& "$sdk\signtool.exe" sign /q /fd SHA256 /sha1 $cert.Thumbprint "$pkg\ogl_test.cat"
if ($LASTEXITCODE) { throw 'signtool (cat sha256) failed' }
& "$sdk\signtool.exe" sign /q /fd SHA1 /sha1 $cert.Thumbprint "$pkg7\ogl_test.cat"
if ($LASTEXITCODE) { throw 'signtool (cat sha1) failed' }

Copy-Item (Join-Path $PSScriptRoot 'install-win7.cmd'), (Join-Path $PSScriptRoot 'uninstall-win7.cmd') $pkg7
# Test-print tool (32-bit, runs on Windows 7): gditest "<printer>" out.prn grey
$tools7 = Join-Path $pkg7 'tools'
New-Item -ItemType Directory $tools7 | Out-Null
Copy-Item (Join-Path $root 'build\x86\release\gditest.exe') $tools7
# Comparison test runner (docs/TEST_PLAN.md): testrun setup / testrun run
Copy-Item (Join-Path $root 'build\x86\release\testrun.exe') $tools7
Copy-Item (Join-Path $root 'tools\testrun\README.md') (Join-Path $tools7 'testrun-README.txt')
$zip = Join-Path $root 'build\OpenGCCLaser-test-driver-win7.zip'
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path "$pkg7\*" -DestinationPath $zip
# Windows 10/11 zip: the SHA-256 package plus install.cmd / uninstall.cmd
$pkg10 = Join-Path $root 'build\package-win10'
if (Test-Path $pkg10) { Remove-Item $pkg10 -Recurse -Force }
Copy-Item $pkg $pkg10 -Recurse
New-Item -ItemType Directory (Join-Path $pkg10 'tools') | Out-Null
Copy-Item (Join-Path $root 'build\x64\release\lptdiag.exe') (Join-Path $pkg10 'tools')
Copy-Item (Join-Path $PSScriptRoot 'install.cmd'), (Join-Path $PSScriptRoot 'install.ps1'), (Join-Path $PSScriptRoot 'uninstall.cmd'), (Join-Path $PSScriptRoot 'uninstall.ps1') $pkg10
$zip10 = Join-Path $root 'build\OpenGCCLaser-test-driver-win10-11.zip'
if (Test-Path $zip10) { Remove-Item $zip10 }
Compress-Archive -Path "$pkg10\*" -DestinationPath $zip10
Write-Host "Windows 10/11 zip: $zip10"
Write-Host "Package ready: $pkg"
Write-Host "Windows 7 zip: $zip"
Write-Host "Cert thumbprint: $($cert.Thumbprint)"
