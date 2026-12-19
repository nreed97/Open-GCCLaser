#Requires -RunAsAdministrator
# Installs the test driver package (Mercury + MSPLOT test models). Run make-package.ps1 first.
#  - Trusts the test cert (LocalMachine Root + TrustedPublisher)
#  - Adds the package to the driver store and installs the printer driver
#  - Adds a printer "Open-GCCLaser MSPLOT Test" on a local port that writes to a file
# Undo with uninstall-test.ps1.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$pkg  = Join-Path $root 'build\package'
$out  = Join-Path $root 'build\x64\printout.prn'
$outDj = Join-Path $root 'build\x64\printout-dj.prn'
$outMerc = Join-Path $root 'build\x64\printout-mercury.prn'
$log  = Join-Path $root 'build\x64\install-test.log'
Start-Transcript -Path $log -Force | Out-Null
try {
    $cer = Join-Path $pkg 'OpenGCCLaserTest.cer'
    Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
    Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null

    pnputil.exe /add-driver (Join-Path $pkg 'ogl_test.inf')
    if ($LASTEXITCODE) { throw "pnputil failed ($LASTEXITCODE)" }

    $targets = @(
        @{ Printer = 'Open-GCCLaser Mercury (file)';  Driver = 'Open-GCCLaser GCC Mercury LaserPro I';                Port = $outMerc },
        @{ Printer = 'Open-GCCLaser MSPLOT Test';    Driver = 'Open-GCCLaser MSPLOT Test (HP-GL/2)';                 Port = $out },
        @{ Printer = 'Open-GCCLaser MSPLOT Test DJ'; Driver = 'Open-GCCLaser MSPLOT Test (DesignJet 750C raster)'; Port = $outDj }
    )
    foreach ($t in $targets) {
        Add-PrinterDriver -Name $t.Driver
        if (-not (Get-PrinterPort -Name $t.Port -ErrorAction SilentlyContinue)) { Add-PrinterPort -Name $t.Port }
        $existing = Get-Printer -Name $t.Printer -ErrorAction SilentlyContinue
        if ($existing) { Set-Printer -Name $t.Printer -DriverName $t.Driver }
        else { Add-Printer -Name $t.Printer -DriverName $t.Driver -PortName $t.Port }
        Get-Printer -Name $t.Printer | Format-List Name, DriverName, PortName, PrinterStatus
    }
    Write-Host 'INSTALL OK'
} catch {
    Write-Host "INSTALL FAILED: $_"
    exit 1
} finally {
    Stop-Transcript | Out-Null
}
