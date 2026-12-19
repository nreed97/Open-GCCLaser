@echo off
rem Open-GCCLaser Phase 1 test driver - installer for Windows 7 SP1 x64 (also works on 8/10/11).
rem Right-click this file and choose "Run as administrator".
rem Adds two printers that print to a file (Windows asks for the file name each time):
rem   "Open-GCCLaser MSPLOT Test DJ"  - DesignJet 750C raster model (use this one)
rem   "Open-GCCLaser MSPLOT Test"     - HP-GL/2 pen plotter model (needs pens set in Properties first)
rem NOTE: this is the stock MSPLOT test driver. It does NOT drive the laser yet.
setlocal
cd /d "%~dp0"

net session >nul 2>&1
if errorlevel 1 (
  echo This must be run as administrator. Right-click install-win7.cmd and choose "Run as administrator".
  pause & exit /b 1
)
if not "%PROCESSOR_ARCHITECTURE%%PROCESSOR_ARCHITEW6432%"=="AMD64" (
  echo This package is for 64-bit Windows only.
  pause & exit /b 1
)

echo [1/3] Trusting the Open-GCCLaser test certificate...
certutil -f -addstore Root OpenGCCLaserTest.cer >nul || goto :fail
certutil -f -addstore TrustedPublisher OpenGCCLaserTest.cer >nul || goto :fail

echo [2/3] Installing the printer driver...
rundll32 printui.dll,PrintUIEntry /ia /q /m "Open-GCCLaser MSPLOT Test (DesignJet 750C raster)" /h x64 /f "%~dp0msplot64_test.inf" || goto :fail
rundll32 printui.dll,PrintUIEntry /ia /q /m "Open-GCCLaser MSPLOT Test (HP-GL/2)" /h x64 /f "%~dp0msplot64_test.inf" || goto :fail

echo [3/3] Adding the printers on the FILE: port...
rundll32 printui.dll,PrintUIEntry /if /q /b "Open-GCCLaser MSPLOT Test DJ" /f "%~dp0msplot64_test.inf" /r "FILE:" /m "Open-GCCLaser MSPLOT Test (DesignJet 750C raster)" || goto :fail
rundll32 printui.dll,PrintUIEntry /if /q /b "Open-GCCLaser MSPLOT Test" /f "%~dp0msplot64_test.inf" /r "FILE:" /m "Open-GCCLaser MSPLOT Test (HP-GL/2)" || goto :fail

rem printui returns before it finishes; give it a moment, then show what is installed.
ping -n 4 127.0.0.1 >nul
echo.
echo Installed printers:
wmic printer where "Name like 'Open-GCCLaser%%'" get Name,DriverName,PortName
echo If the two printers are listed above, the install worked.
pause
exit /b 0

:fail
echo INSTALL FAILED (step above). Error %errorlevel%.
pause
exit /b 1
