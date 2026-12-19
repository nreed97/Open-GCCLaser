@echo off
rem Removes what install-win7.cmd added. Run as administrator.
setlocal
set ARCH=x86
if /i "%PROCESSOR_ARCHITECTURE%"=="AMD64" set ARCH=x64
if /i "%PROCESSOR_ARCHITEW6432%"=="AMD64" set ARCH=x64
net session >nul 2>&1
if errorlevel 1 (echo Run as administrator. & pause & exit /b 1)

rundll32 printui.dll,PrintUIEntry /dl /q /n "Open-GCCLaser Mercury (file)"
rundll32 printui.dll,PrintUIEntry /dl /q /n "Open-GCCLaser MSPLOT Test DJ"
rundll32 printui.dll,PrintUIEntry /dl /q /n "Open-GCCLaser MSPLOT Test"
ping -n 4 127.0.0.1 >nul
rundll32 printui.dll,PrintUIEntry /dd /q /m "Open-GCCLaser GCC Mercury LaserPro I" /h %ARCH% /v 3
rundll32 printui.dll,PrintUIEntry /dd /q /m "Open-GCCLaser MSPLOT Test (DesignJet 750C raster)" /h %ARCH% /v 3
rundll32 printui.dll,PrintUIEntry /dd /q /m "Open-GCCLaser MSPLOT Test (HP-GL/2)" /h %ARCH% /v 3
ping -n 4 127.0.0.1 >nul

certutil -delstore Root "Open-GCCLaser Test Signing" >nul
certutil -delstore TrustedPublisher "Open-GCCLaser Test Signing" >nul
echo Done. (If a driver is still listed in Print Server Properties, remove it there; it can stay in use until the spooler restarts.)
pause
