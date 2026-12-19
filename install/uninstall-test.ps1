#Requires -RunAsAdministrator
# Removes everything install-test.ps1 added.
$ErrorActionPreference = 'Continue'
$root = Split-Path $PSScriptRoot -Parent
$out  = Join-Path $root 'build\x64\printout.prn'
$printer = 'Open-GCCLaser MSPLOT Test'
$driver  = 'Open-GCCLaser MSPLOT Test (HP-GL/2)'

Remove-Printer -Name $printer, "$printer DJ", 'Open-GCCLaser Mercury (file)' -ErrorAction SilentlyContinue
Remove-PrinterDriver -Name $driver -ErrorAction SilentlyContinue
Remove-PrinterDriver -Name 'Open-GCCLaser MSPLOT Test (DesignJet 750C raster)' -ErrorAction SilentlyContinue
Remove-PrinterDriver -Name 'Open-GCCLaser GCC Mercury LaserPro I' -ErrorAction SilentlyContinue
Remove-PrinterPort -Name $out -ErrorAction SilentlyContinue
Remove-PrinterPort -Name (Join-Path $root 'build\x64\printout-dj.prn') -ErrorAction SilentlyContinue
Remove-PrinterPort -Name (Join-Path $root 'build\x64\printout-mercury.prn') -ErrorAction SilentlyContinue

# Remove the package from the driver store (oemNN.inf whose original name is ours).
$entries = (pnputil.exe /enum-drivers) -join "`n" -split "`n`n"
foreach ($e in $entries) {
    if ($e -match '(msplot64_test|ogl_test)\.inf' -and $e -match 'Published Name:\s+(oem\d+\.inf)') {
        pnputil.exe /delete-driver $Matches[1] /uninstall /force
    }
}

Get-ChildItem Cert:\LocalMachine\Root, Cert:\LocalMachine\TrustedPublisher |
    Where-Object Subject -eq 'CN=Open-GCCLaser Test Signing' | Remove-Item
Write-Host 'Uninstall done. (The signing key stays in CurrentUser\My for rebuilding.)'
