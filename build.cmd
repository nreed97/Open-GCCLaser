@echo off
rem Builds the plotter driver (render DLL, UI DLL, PCD compiler) with
rem VS 2022 Build Tools + Windows SDK 10.0.22621. No WDK needed.
rem Usage: build.cmd [debug] [x86]     (default: release, x64; args in any order)
setlocal enableextensions

set ROOT=%~dp0
set SRC=%ROOT%src
set CFG=release
set ARCH=x64
for %%a in (%*) do (
  if /i "%%~a"=="debug" set CFG=debug
  if /i "%%~a"=="x86" set ARCH=x86
  if /i "%%~a"=="x64" set ARCH=x64
)
set OUT=%ROOT%build\%ARCH%\%CFG%
set OBJ=%OUT%\obj
set VCVARS=vcvars64.bat
set MACHINE=X64
if /i "%ARCH%"=="x86" (set VCVARS=vcvars32.bat& set MACHINE=X86)

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`call "%VSWHERE%" -latest -products * -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio Build Tools not found & goto :fail)
call "%VSDIR%\VC\Auxiliary\Build\%VCVARS%" >nul || goto :fail
echo Building %ARCH% %CFG%

for %%d in (plotlib_km plotlib_um plotter plotui plotgpc merctest gditest testrun uitest lptdiag mertest) do if not exist "%OBJ%\%%d" mkdir "%OBJ%\%%d"

rem /MT: static CRT, so the spooler doesn't need the VC++ redistributable.
set CFLAGS=/nologo /c /W3 /GS /Gy /guard:cf /Zi /MT /DSTRICT /DUNICODE /D_UNICODE /wd4005
if /i "%CFG%"=="debug" (set CFLAGS=%CFLAGS% /Od /DDBG=1) else (set CFLAGS=%CFLAGS% /O2 /DNDEBUG)
set INCS=/I"%SRC%\inc" /I"%SRC%\lib" /I"%SRC%\plotter"
set LFLAGS=/nologo /DEBUG /OPT:REF /OPT:ICF /GUARD:CF /DYNAMICBASE /NXCOMPAT /MACHINE:%MACHINE%

set LIBSRC=cachegpc devmode drvinfo file forms halftone mercfile mercset plotdbg plotdm readgpc regdata widechar

echo [1/5] plotlib (render-side flavour)
set FILES=
for %%f in (%LIBSRC%) do call set FILES=%%FILES%% "%SRC%\lib\%%f.c"
cl %CFLAGS% %INCS% /DKERNEL_MODE /DUSERMODE_DRIVER /Fo"%OBJ%\plotlib_km\\" /Fd"%OBJ%\plotlib_km\vc.pdb" %FILES% || goto :fail
lib /nologo /out:"%OBJ%\plotlib_km.lib" "%OBJ%\plotlib_km\*.obj" || goto :fail

echo [2/5] plotlib (UI-side flavour)
cl %CFLAGS% %INCS% /DUMODE /Fo"%OBJ%\plotlib_um\\" /Fd"%OBJ%\plotlib_um\vc.pdb" %FILES% || goto :fail
lib /nologo /out:"%OBJ%\plotlib_um.lib" "%OBJ%\plotlib_um\*.obj" || goto :fail

echo [3/5] oglplot.dll (render)
cl %CFLAGS% %INCS% /I"%SRC%\gcc" /DUSERMODE_DRIVER /Fo"%OBJ%\plotter\\" /Fd"%OBJ%\plotter\vc.pdb" "%SRC%\plotter\*.c" "%SRC%\gcc\merc.c" || goto :fail
rc /nologo /i "%SRC%\plotter" /fo "%OBJ%\plotter\plotter.res" "%SRC%\plotter\plotter.rc" || goto :fail
link %LFLAGS% /DLL /DEF:"%SRC%\plotter\plotter.def" /OUT:"%OUT%\oglplot.dll" /PDB:"%OUT%\oglplot.pdb" ^
  "%OBJ%\plotter\*.obj" "%OBJ%\plotter\plotter.res" "%OBJ%\plotlib_km.lib" ^
  winspool.lib user32.lib kernel32.lib advapi32.lib umpdddi.lib ntdll.lib || goto :fail

echo [4/5] oglplui.dll (UI)
cl %CFLAGS% %INCS% /I"%SRC%\plotui" /DUMODE /Fo"%OBJ%\plotui\\" /Fd"%OBJ%\plotui\vc.pdb" "%SRC%\plotui\*.c" || goto :fail
rc /nologo /i "%SRC%\plotui" /fo "%OBJ%\plotui\plotui.res" "%SRC%\plotui\plotui.rc" || goto :fail
link %LFLAGS% /DLL /DEF:"%SRC%\plotui\plotui.def" /OUT:"%OUT%\oglplui.dll" /PDB:"%OUT%\oglplui.pdb" ^
  "%OBJ%\plotui\*.obj" "%OBJ%\plotui\plotui.res" "%OBJ%\plotlib_um.lib" ^
  advapi32.lib user32.lib kernel32.lib winspool.lib shell32.lib ole32.lib uuid.lib gdi32.lib compstui.lib comctl32.lib comdlg32.lib || goto :fail

echo [5/5] plotgpc.exe (PCD compiler)
cl %CFLAGS% %INCS% /DUMODE /Fo"%OBJ%\plotgpc\\" /Fd"%OBJ%\plotgpc\vc.pdb" "%SRC%\plotgpc\plotgpc.c" || goto :fail
rc /nologo /i "%SRC%\plotgpc" /fo "%OBJ%\plotgpc\plotgpc.res" "%SRC%\plotgpc\plotgpc.rc" || goto :fail
link %LFLAGS% /OUT:"%OUT%\plotgpc.exe" /PDB:"%OUT%\plotgpc.pdb" "%OBJ%\plotgpc\*.obj" "%OBJ%\plotgpc\plotgpc.res" ^
  "%OBJ%\plotlib_um.lib" user32.lib winspool.lib advapi32.lib kernel32.lib || goto :fail

echo [6/6] merctest.exe (encoder replay test)
cl %CFLAGS% /I"%SRC%\gcc" /Fo"%OBJ%\merctest\\" /Fd"%OBJ%\merctest\vc.pdb" "%SRC%\gcc\merc.c" "%ROOT%tools\merctest\merctest.c" || goto :fail
link %LFLAGS% /SUBSYSTEM:CONSOLE /OUT:"%OUT%\merctest.exe" /PDB:"%OUT%\merctest.pdb" "%OBJ%\merctest\*.obj" kernel32.lib || goto :fail
cl %CFLAGS% /I"%SRC%\inc" /Fo"%OBJ%\gditest\\" /Fd"%OBJ%\gditest\vc.pdb" "%ROOT%tools\gditest\gditest.c" "%SRC%\lib\mercset.c" || goto :fail
link %LFLAGS% /SUBSYSTEM:CONSOLE /OUT:"%OUT%\gditest.exe" /PDB:"%OUT%\gditest.pdb" "%OBJ%\gditest\*.obj" gdi32.lib user32.lib kernel32.lib winspool.lib || goto :fail
cl %CFLAGS% /I"%SRC%\inc" /Fo"%OBJ%\mertest\\" /Fd"%OBJ%\mertest\vc.pdb" "%SRC%\lib\mercfile.c" "%SRC%\lib\mercset.c" "%ROOT%tools\mertest\mertest.c" || goto :fail
link %LFLAGS% /SUBSYSTEM:CONSOLE /OUT:"%OUT%\mertest.exe" /PDB:"%OUT%\mertest.pdb" "%OBJ%\mertest\*.obj" kernel32.lib || goto :fail
cl %CFLAGS% /I"%SRC%\inc" /Fo"%OBJ%\uitest\uitest.obj" /Fd"%OBJ%\uitest\vc.pdb" "%ROOT%tools\uitest\uitest.c" || goto :fail
link %LFLAGS% /SUBSYSTEM:CONSOLE /OUT:"%OUT%\uitest.exe" /PDB:"%OUT%\uitest.pdb" "%OBJ%\uitest\uitest.obj" user32.lib kernel32.lib winspool.lib comctl32.lib || goto :fail
cl %CFLAGS% /Fo"%OBJ%\lptdiag\lptdiag.obj" /Fd"%OBJ%\lptdiag\vc.pdb" "%ROOT%tools\lptdiag\lptdiag.c" || goto :fail
link %LFLAGS% /SUBSYSTEM:CONSOLE /OUT:"%OUT%\lptdiag.exe" /PDB:"%OUT%\lptdiag.pdb" "%OBJ%\lptdiag\lptdiag.obj" setupapi.lib advapi32.lib kernel32.lib || goto :fail
cl %CFLAGS% /Fo"%OBJ%\testrun\testrun.obj" /Fd"%OBJ%\testrun\vc.pdb" "%ROOT%tools\testrun\testrun.c" || goto :fail
link %LFLAGS% /SUBSYSTEM:CONSOLE /MANIFEST:EMBED /MANIFESTUAC:"level='requireAdministrator'" /OUT:"%OUT%\testrun.exe" /PDB:"%OUT%\testrun.pdb" "%OBJ%\testrun\testrun.obj" gdi32.lib user32.lib kernel32.lib winspool.lib || goto :fail

echo.
echo Built: %OUT%
dir /b "%OUT%\*.dll" "%OUT%\*.exe"
exit /b 0

:fail
echo BUILD FAILED
exit /b 1
