@echo off
rem Removes what install-win7.cmd added, including extra copies such as "Open-GCCLaser Mercury (file) (Copy 1)".
rem Run as administrator. Leaves GCC's own driver and printers alone.
setlocal
set ARCH=x86
if /i "%PROCESSOR_ARCHITECTURE%"=="AMD64" set ARCH=x64
if /i "%PROCESSOR_ARCHITEW6432%"=="AMD64" set ARCH=x64
net session >nul 2>&1
if errorlevel 1 (echo Run as administrator. & pause & exit /b 1)

echo Printers using the Open-GCCLaser drivers:
wmic printer where "DriverName like 'Open-GCCLaser%%'" get Name
echo Removing them...
wmic printer where "DriverName like 'Open-GCCLaser%%'" delete >nul 2>&1

echo Restarting the print spooler so the old driver files are released...
net stop spooler /y >nul 2>&1
net start spooler >nul 2>&1
ping -n 3 127.0.0.1 >nul

echo Removing the drivers...
rundll32 printui.dll,PrintUIEntry /dd /q /m "Open-GCCLaser GCC Mercury LaserPro I" /h %ARCH% /v 3
rundll32 printui.dll,PrintUIEntry /dd /q /m "Open-GCCLaser MSPLOT Test (DesignJet 750C raster)" /h %ARCH% /v 3
rundll32 printui.dll,PrintUIEntry /dd /q /m "Open-GCCLaser MSPLOT Test (HP-GL/2)" /h %ARCH% /v 3
ping -n 4 127.0.0.1 >nul

certutil -delstore Root "Open-GCCLaser Test Signing" >nul
certutil -delstore TrustedPublisher "Open-GCCLaser Test Signing" >nul

set LEFT=
wmic printer where "DriverName like 'Open-GCCLaser%%'" get Name 2>nul | find "Open-GCCLaser" >nul && set LEFT=1
reg query "HKLM\SYSTEM\CurrentControlSet\Control\Print\Environments" /s /f "Open-GCCLaser" /k 2>nul | find "Open-GCCLaser" >nul && set LEFT=1
if defined LEFT (
  echo.
  echo Something is still installed ^(Windows may be holding the files^). Restart the computer and run this again.
) else (
  echo Done: no Open-GCCLaser printers or drivers are left.
)
pause
