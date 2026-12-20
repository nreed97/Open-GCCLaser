# Open-GCCLaser test driver - installer for Windows 10 / 11 (64-bit or 32-bit).
# Run install.cmd (it asks for administrator rights), or from an admin PowerShell:
#   powershell -ExecutionPolicy Bypass -File install.ps1 [-LaserPort <port> | -NoLaser]
#
# Adds:
#   "Open-GCCLaser Mercury (file)"  - writes the job to a file (Windows asks for the name), for checking
#   "Open-GCCLaser Mercury (laser)" - sends the job to the laser, on the port you pick (optional)
# Existing printers keep their names, settings and ports and pick up the new driver.
# Never touches GCC's own printers or drivers. Undo with uninstall.cmd.
param(
    [string]$LaserPort,     # e.g. LPT1: or USB001; skips the question
    [switch]$NoLaser,       # don't add the laser printer
    [string]$Serial = '57600,n,8,1,p'   # for a COM port: baud,parity,data,stop[,p = RTS/CTS | ,x = XON/XOFF]
)
$ErrorActionPreference = 'Stop'
$pkg   = $PSScriptRoot
$log   = Join-Path $pkg 'install-log.txt'
$model = 'Open-GCCLaser GCC Mercury LaserPro I'
$fileP = 'Open-GCCLaser Mercury (file)'
$laser = 'Open-GCCLaser Mercury (laser)'

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { Write-Host 'Run this as administrator (use install.cmd).'; exit 1 }

$missing = 'OpenGCCLaserTest.cer', 'ogl_test.inf', 'ogl_test.cat', 'mercury.pcd', 'mercury.ini',
           'amd64\oglplot.dll', 'amd64\oglplui.dll', 'x86\oglplot.dll', 'x86\oglplui.dll' |
           Where-Object { -not (Test-Path (Join-Path $pkg $_)) }
if ($missing) {
    Write-Host "Files are missing next to this script: $($missing -join ', ')"
    Write-Host 'Right-click the zip, choose "Extract All...", and run install.cmd from the extracted folder.'
    exit 1
}

Start-Transcript -Path $log -Force | Out-Null
try {
    Write-Host '[1/4] Trusting the Open-GCCLaser test certificate...'
    $cer = Join-Path $pkg 'OpenGCCLaserTest.cer'
    # .NET store API, not the Cert: drive: that drive is missing when PowerShell's module path is broken
    $c = New-Object Security.Cryptography.X509Certificates.X509Certificate2 $cer
    foreach ($sn in 'Root', 'TrustedPublisher') {
        $st = New-Object Security.Cryptography.X509Certificates.X509Store $sn, 'LocalMachine'
        $st.Open('ReadWrite'); $st.Add($c); $st.Close()
    }

    Write-Host '[2/4] Installing the driver...'
    pnputil.exe /add-driver (Join-Path $pkg 'ogl_test.inf') | Out-Host
    if ($LASTEXITCODE -and $LASTEXITCODE -ne 259) { throw "pnputil failed ($LASTEXITCODE)" }
    Add-PrinterDriver -Name $model

    Write-Host '[3/4] File printer...'
    if (Get-Printer -Name $fileP -ErrorAction SilentlyContinue) {
        Set-Printer -Name $fileP -DriverName $model
        Write-Host "  already there, now using the new driver: $fileP"
    } else {
        Add-Printer -Name $fileP -DriverName $model -PortName 'FILE:'
        Write-Host "  added: $fileP (asks for a file name when you print)"
    }

    Write-Host '[4/4] Laser printer...'
    $existing = Get-Printer -Name $laser -ErrorAction SilentlyContinue
    if ($existing) {
        Set-Printer -Name $laser -DriverName $model
        Write-Host "  already there on $($existing.PortName), now using the new driver: $laser"
        Write-Host '  (to change its port: Printer properties > Ports)'
    } elseif (-not $NoLaser) {
        $ports = @(Get-PrinterPort | Where-Object { $_.Name -match '^(LPT\d+:?|USB\d+)$' } |
                   Select-Object Name, Description)
        # COM ports: only those with hardware behind them (Windows lists COM1-COM4 regardless)
        $sc = Get-ItemProperty 'HKLM:\HARDWARE\DEVICEMAP\SERIALCOMM' -ErrorAction SilentlyContinue
        if ($sc) {
            foreach ($v in $sc.PSObject.Properties | Where-Object { $_.Name -notlike 'PS*' }) {
                $ports += [pscustomobject]@{ Name = "$($v.Value):"; Description = "serial port ($($v.Name))" }
            }
        }
        $ports = @($ports | Sort-Object Name)
        if (-not $LaserPort) {
            Write-Host ''
            Write-Host '  Which port is the laser on? A USB-to-parallel cable shows up as USB001 (USB002, ...)'
            Write-Host '  once Windows has set it up; a built-in or card parallel port is LPT1:; the serial'
            Write-Host '  port (null modem cable, or a USB-to-serial adapter) is COMn:.'
            for ($i = 0; $i -lt $ports.Count; $i++) {
                $desc = $ports[$i].Description
                Write-Host ("   {0}) {1}  {2}" -f ($i + 1), $ports[$i].Name, $desc)
            }
            Write-Host '   0) none - skip the laser printer for now'
            $ans = Read-Host '  Number'
            if ($ans -match '^\d+$' -and [int]$ans -ge 1 -and [int]$ans -le $ports.Count) {
                $LaserPort = $ports[[int]$ans - 1].Name
            }
        }
        if ($LaserPort -match '^COM\d+:?$') {
            # Serial: the spooler takes the port settings from this key (what Ports > Configure Port writes)
            $LaserPort = $LaserPort.TrimEnd(':') + ':'
            if (-not (Get-PrinterPort -Name $LaserPort -ErrorAction SilentlyContinue)) { Add-PrinterPort -Name $LaserPort }
            Set-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Ports' -Name $LaserPort -Value $Serial
            Restart-Service Spooler
            Write-Host "  $LaserPort set to $Serial (the Mercury's factory setting is 57600, 8 bits, no parity)"
        }
        if ($LaserPort) {
            if (-not (Get-PrinterPort -Name $LaserPort -ErrorAction SilentlyContinue)) { throw "No port named $LaserPort" }
            Add-Printer -Name $laser -DriverName $model -PortName $LaserPort
            Write-Host "  added: $laser on $LaserPort"
        } else {
            Write-Host '  skipped. Run install.cmd again once the cable shows up as a port.'
        }
    }

    $sdir = Join-Path $env:SystemRoot ('System32\spool\drivers\' + $(if ([Environment]::Is64BitOperatingSystem) { 'x64\3' } else { 'W32X86\3' }))
    $adir = if ([Environment]::Is64BitOperatingSystem) { 'amd64' } else { 'x86' }
    $hash = { param($f) if (Test-Path $f) { $h = [Security.Cryptography.SHA256]::Create()
              $fs = [IO.File]::OpenRead($f); try { [BitConverter]::ToString($h.ComputeHash($fs)) } finally { $fs.Close() } } }
    $a = & $hash (Join-Path $pkg "$adir\oglplot.dll")
    $b = & $hash (Join-Path $sdir 'oglplot.dll')
    if ($a -ne $b) {
        Write-Host ''
        Write-Host 'WARNING: Windows kept an older oglplot.dll. Close all programs that print, run uninstall.cmd,'
        Write-Host 'restart, then run install.cmd again.'
        exit 1
    }
    $ver = (Get-PrinterDriver -Name $model).DriverVersion
    Write-Host ''
    Write-Host ("INSTALL OK, driver {0}.{1}.{2}.{3}" -f (($ver -shr 48) -band 0xffff), (($ver -shr 32) -band 0xffff), (($ver -shr 16) -band 0xffff), ($ver -band 0xffff))
    Write-Host 'Set the job up in the printer''s Printing Preferences ("Mercury laser" tree).'
    Write-Host 'Check a job with the (file) printer before you send it to the laser.'
} catch {
    Write-Host "INSTALL FAILED: $_"
    Write-Host "Details: $log"
    exit 1
} finally {
    Stop-Transcript | Out-Null
}
