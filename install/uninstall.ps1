# Open-GCCLaser test driver - uninstaller for Windows 10 / 11. Run uninstall.cmd.
# Removes only Open-GCCLaser printers, drivers, the driver package and the test certificate.
$ErrorActionPreference = 'Continue'
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { Write-Host 'Run this as administrator (use uninstall.cmd).'; exit 1 }

Get-Printer | Where-Object { $_.Name -like 'Open-GCCLaser*' -and $_.DriverName -like 'Open-GCCLaser*' } |
    ForEach-Object { Write-Host "removing printer: $($_.Name)"; Remove-Printer -Name $_.Name }
Get-PrinterDriver | Where-Object Name -like 'Open-GCCLaser*' |
    ForEach-Object { Write-Host "removing driver: $($_.Name)"; Remove-PrinterDriver -Name $_.Name }

$entries = (pnputil.exe /enum-drivers) -join "`n" -split "`n`n"
foreach ($e in $entries) {
    if ($e -match 'ogl_test\.inf' -and $e -match 'Published Name:\s+(oem\d+\.inf)') {
        pnputil.exe /delete-driver $Matches[1] /uninstall /force | Out-Host
    }
}
Get-ChildItem Cert:\LocalMachine\Root, Cert:\LocalMachine\TrustedPublisher |
    Where-Object Subject -eq 'CN=Open-GCCLaser Test Signing' | Remove-Item
Write-Host 'Uninstall done.'
