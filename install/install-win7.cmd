@echo off
rem Open-GCCLaser test driver - installer for Windows 7 SP1, 32-bit or 64-bit (also works on 8/10/11).
rem Extract the zip first, then right-click this file and choose "Run as administrator".
rem Adds local printers that print to a file (Windows asks for the file name each time):
rem   "Open-GCCLaser Mercury (file)"  - GCC Mercury LaserPro I driver (Phase 3): writes the laser's job format
rem   "Open-GCCLaser MSPLOT Test DJ"  - DesignJet 750C raster model (use this one)
rem   "Open-GCCLaser MSPLOT Test"     - HP-GL/2 pen plotter model (needs pens set in Properties first)
rem Each step is checked in the registry; on failure the details go to install-log.txt.
rem NOTE: test build. The Mercury printer writes to a FILE so its output can be compared with the GCC
rem driver's. Do not send its files to the laser until they have been checked.
setlocal
set "PKG=%~dp0"
cd /d "%PKG%"
set "LOG=%PKG%install-log.txt"

net session >nul 2>&1
if errorlevel 1 (
  echo This must be run as administrator. Right-click install-win7.cmd and choose "Run as administrator".
  pause & exit /b 1
)

rem Pick the driver architecture. PROCESSOR_ARCHITEW6432 is set when a 32-bit cmd runs on 64-bit Windows.
set ARCH=
if /i "%PROCESSOR_ARCHITECTURE%"=="AMD64" set ARCH=x64
if /i "%PROCESSOR_ARCHITEW6432%"=="AMD64" set ARCH=x64
if /i "%PROCESSOR_ARCHITECTURE%"=="x86" if not defined PROCESSOR_ARCHITEW6432 set ARCH=x86
if not defined ARCH (
  echo Unsupported Windows architecture: %PROCESSOR_ARCHITECTURE%
  pause & exit /b 1
)
set ADIR=x86
set "PENV=Windows NT x86"
if "%ARCH%"=="x64" set ADIR=amd64
if "%ARCH%"=="x64" set "PENV=Windows x64"
echo Installing the %ARCH% driver from %PKG%

set MISSING=
for %%f in (OpenGCCLaserTest.cer ogl_test.inf ogl_test.cat hpgl2pen.pcd hp75036.pcd mercury.pcd mercury.ini %ADIR%\oglplot.dll %ADIR%\oglplui.dll) do if not exist "%PKG%%%f" (
  echo   missing: %%f
  set MISSING=1
)
if defined MISSING (
  echo.
  echo Files are missing next to this script. If you opened the zip and ran the script from
  echo inside it, Windows only extracted the script. Close this window, right-click the zip,
  echo choose "Extract All...", open the extracted folder, and run install-win7.cmd from there.
  pause & exit /b 1
)

set "DRVKEY=HKLM\SYSTEM\CurrentControlSet\Control\Print\Environments\%PENV%\Drivers\Version-3"
set "PRNKEY=HKLM\SYSTEM\CurrentControlSet\Control\Print\Printers"
set "M_MERC=Open-GCCLaser GCC Mercury LaserPro I"
set "P_MERC=Open-GCCLaser Mercury (file)"
set "M_DJ=Open-GCCLaser MSPLOT Test (DesignJet 750C raster)"
set "M_PEN=Open-GCCLaser MSPLOT Test (HP-GL/2)"
set "P_DJ=Open-GCCLaser MSPLOT Test DJ"
set "P_PEN=Open-GCCLaser MSPLOT Test"
set "FAILSTEP="

echo [1/3] Trusting the Open-GCCLaser test certificate...
set "FAILSTEP=certificate"
certutil -f -addstore Root "%PKG%OpenGCCLaserTest.cer" >nul || goto :fail
certutil -f -addstore TrustedPublisher "%PKG%OpenGCCLaserTest.cer" >nul || goto :fail

echo [2/3] Installing the printer drivers...
set "FAILSTEP=driver"
call :driver "%M_MERC%" || goto :fail
call :driver "%M_DJ%" || goto :fail
call :driver "%M_PEN%" || goto :fail

echo [3/3] Adding the printers on the FILE: port...
set "FAILSTEP=printer"
call :printer "%P_MERC%" "%M_MERC%" || goto :fail
call :printer "%P_DJ%" "%M_DJ%" || goto :fail
call :printer "%P_PEN%" "%M_PEN%" || goto :fail

echo Restarting the print spooler so it loads the new driver...
net stop spooler /y >nul 2>&1
net start spooler >nul 2>&1
set "SDIR=%SystemRoot%\System32\spool\drivers\W32X86\3"
if "%ARCH%"=="x64" set "SDIR=%SystemRoot%\System32\spool\drivers\x64\3"
fc /b "%PKG%%ADIR%\oglplot.dll" "%SDIR%\oglplot.dll" >nul 2>&1
if errorlevel 1 (
  echo.
  echo WARNING: the installed oglplot.dll is not the one in this package, so Windows kept an older
  echo driver. Run uninstall-win7.cmd, restart the computer, then run install-win7.cmd again.
  pause & exit /b 1
)
echo.
echo INSTALL OK. These local printers were added (ignore any "(redirected)" printers from Remote Desktop):
echo   %P_MERC%
echo   %P_DJ%
echo   %P_PEN%
pause
exit /b 0

rem ---- call :driver "<model name>"
:driver
rundll32 printui.dll,PrintUIEntry /ia /q /m "%~1" /h %ARCH% /f "%PKG%ogl_test.inf"
call :waitkey "%DRVKEY%\%~1"
if not errorlevel 1 goto :driver_ok
echo   Quiet driver install failed. Retrying with Windows' error messages shown...
rundll32 printui.dll,PrintUIEntry /ia /m "%~1" /h %ARCH% /f "%PKG%ogl_test.inf"
call :waitkey "%DRVKEY%\%~1"
if not errorlevel 1 goto :driver_ok
echo   FAILED to install driver: %~1
exit /b 1
:driver_ok
echo   driver installed: %~1
exit /b 0

rem ---- call :printer "<printer name>" "<model name>"
:printer
rem An existing printer keeps its name and picks up the updated driver; adding it again would make "(Copy 1)".
reg query "%PRNKEY%\%~1" >nul 2>&1
if not errorlevel 1 goto :printer_exists
rundll32 printui.dll,PrintUIEntry /if /q /b "%~1" /f "%PKG%ogl_test.inf" /r "FILE:" /m "%~2"
call :waitkey "%PRNKEY%\%~1"
if not errorlevel 1 goto :printer_ok
echo   Quiet printer add failed. Retrying with Windows' error messages shown...
rundll32 printui.dll,PrintUIEntry /if /b "%~1" /f "%PKG%ogl_test.inf" /r "FILE:" /m "%~2"
call :waitkey "%PRNKEY%\%~1"
if not errorlevel 1 goto :printer_ok
echo   FAILED to add printer: %~1
exit /b 1
:printer_ok
echo   printer added: %~1
exit /b 0
:printer_exists
echo   printer already there, now using the updated driver: %~1
exit /b 0

rem ---- call :waitkey "<registry key>"  - waits up to ~10 s for the key to appear
:waitkey
set /a WAITN=0
:waitkey_loop
reg query "%~1" >nul 2>&1
if not errorlevel 1 exit /b 0
set /a WAITN+=1
if %WAITN% geq 10 exit /b 1
ping -n 2 127.0.0.1 >nul
goto :waitkey_loop

:fail
echo.
echo INSTALL FAILED at the %FAILSTEP% step. Writing details to install-log.txt ...
call :diag > "%LOG%" 2>&1
echo Please send install-log.txt (in %PKG%) and a screenshot of any error message.
pause
exit /b 1

:diag
echo Open-GCCLaser install log
echo Failed step: %FAILSTEP%   Arch: %ARCH%   PROCESSOR_ARCHITECTURE=%PROCESSOR_ARCHITECTURE%
ver
date /t
time /t
echo.
echo ==== Installed %PENV% printer drivers
reg query "%DRVKEY%"
echo.
echo ==== Printers
reg query "%PRNKEY%"
echo.
echo ==== Test certificate in Root / TrustedPublisher
certutil -store Root "Open-GCCLaser Test Signing"
certutil -store TrustedPublisher "Open-GCCLaser Test Signing"
echo.
echo ==== PrintService Admin events (newest first)
wevtutil qe Microsoft-Windows-PrintService/Admin /c:30 /rd:true /f:text
echo.
echo ==== setupapi.app.log (last 300 lines)
powershell -NoProfile -Command "Get-Content $env:windir\inf\setupapi.app.log | Select-Object -Last 300"
echo.
echo ==== setupapi.dev.log (last 300 lines)
powershell -NoProfile -Command "Get-Content $env:windir\inf\setupapi.dev.log | Select-Object -Last 300"
exit /b 0
