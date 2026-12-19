@echo off
rem Builds the x64 plotter driver (render DLL, UI DLL, PCD compiler) with
rem VS 2022 Build Tools + Windows SDK 10.0.22621. No WDK needed.
rem Usage: build.cmd [debug]
setlocal enableextensions

set ROOT=%~dp0
set SRC=%ROOT%src
set CFG=release
if /i "%~1"=="debug" set CFG=debug
set OUT=%ROOT%build\x64\%CFG%
set OBJ=%OUT%\obj

if defined VCToolsInstallDir goto :haveenv
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`call "%VSWHERE%" -latest -products * -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio Build Tools not found & goto :fail)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || goto :fail
:haveenv

for %%d in (plotlib_km plotlib_um plotter plotui plotgpc) do if not exist "%OBJ%\%%d" mkdir "%OBJ%\%%d"

rem /MT: static CRT, so the spooler doesn't need the VC++ redistributable.
set CFLAGS=/nologo /c /W3 /GS /Gy /guard:cf /Zi /MT /DSTRICT /DUNICODE /D_UNICODE /wd4005
if /i "%CFG%"=="debug" (set CFLAGS=%CFLAGS% /Od /DDBG=1) else (set CFLAGS=%CFLAGS% /O2 /DNDEBUG)
set INCS=/I"%SRC%\inc" /I"%SRC%\lib" /I"%SRC%\plotter"
set LFLAGS=/nologo /DEBUG /OPT:REF /OPT:ICF /GUARD:CF /DYNAMICBASE /NXCOMPAT /MACHINE:X64

set LIBSRC=cachegpc devmode drvinfo file forms halftone plotdbg plotdm readgpc regdata widechar

echo [1/5] plotlib (render-side flavour)
set FILES=
for %%f in (%LIBSRC%) do call set FILES=%%FILES%% "%SRC%\lib\%%f.c"
cl %CFLAGS% %INCS% /DKERNEL_MODE /DUSERMODE_DRIVER /Fo"%OBJ%\plotlib_km\\" /Fd"%OBJ%\plotlib_km\vc.pdb" %FILES% || goto :fail
lib /nologo /out:"%OBJ%\plotlib_km.lib" "%OBJ%\plotlib_km\*.obj" || goto :fail

echo [2/5] plotlib (UI-side flavour)
cl %CFLAGS% %INCS% /DUMODE /Fo"%OBJ%\plotlib_um\\" /Fd"%OBJ%\plotlib_um\vc.pdb" %FILES% || goto :fail
lib /nologo /out:"%OBJ%\plotlib_um.lib" "%OBJ%\plotlib_um\*.obj" || goto :fail

echo [3/5] msplot64.dll (render)
cl %CFLAGS% %INCS% /DUSERMODE_DRIVER /Fo"%OBJ%\plotter\\" /Fd"%OBJ%\plotter\vc.pdb" "%SRC%\plotter\*.c" || goto :fail
rc /nologo /i "%SRC%\plotter" /fo "%OBJ%\plotter\plotter.res" "%SRC%\plotter\plotter.rc" || goto :fail
link %LFLAGS% /DLL /DEF:"%SRC%\plotter\plotter.def" /OUT:"%OUT%\msplot64.dll" /PDB:"%OUT%\msplot64.pdb" ^
  "%OBJ%\plotter\*.obj" "%OBJ%\plotter\plotter.res" "%OBJ%\plotlib_km.lib" ^
  winspool.lib user32.lib kernel32.lib advapi32.lib umpdddi.lib ntdll.lib || goto :fail

echo [4/5] msplui64.dll (UI)
cl %CFLAGS% %INCS% /I"%SRC%\plotui" /DUMODE /Fo"%OBJ%\plotui\\" /Fd"%OBJ%\plotui\vc.pdb" "%SRC%\plotui\*.c" || goto :fail
rc /nologo /i "%SRC%\plotui" /fo "%OBJ%\plotui\plotui.res" "%SRC%\plotui\plotui.rc" || goto :fail
link %LFLAGS% /DLL /DEF:"%SRC%\plotui\plotui.def" /OUT:"%OUT%\msplui64.dll" /PDB:"%OUT%\msplui64.pdb" ^
  "%OBJ%\plotui\*.obj" "%OBJ%\plotui\plotui.res" "%OBJ%\plotlib_um.lib" ^
  advapi32.lib user32.lib kernel32.lib winspool.lib shell32.lib gdi32.lib compstui.lib || goto :fail

echo [5/5] plotgpc.exe (PCD compiler)
cl %CFLAGS% %INCS% /DUMODE /Fo"%OBJ%\plotgpc\\" /Fd"%OBJ%\plotgpc\vc.pdb" "%SRC%\plotgpc\plotgpc.c" || goto :fail
rc /nologo /i "%SRC%\plotgpc" /fo "%OBJ%\plotgpc\plotgpc.res" "%SRC%\plotgpc\plotgpc.rc" || goto :fail
link %LFLAGS% /OUT:"%OUT%\plotgpc.exe" /PDB:"%OUT%\plotgpc.pdb" "%OBJ%\plotgpc\*.obj" "%OBJ%\plotgpc\plotgpc.res" ^
  "%OBJ%\plotlib_um.lib" user32.lib winspool.lib advapi32.lib kernel32.lib || goto :fail

echo.
echo Built: %OUT%
dir /b "%OUT%\*.dll" "%OUT%\*.exe"
exit /b 0

:fail
echo BUILD FAILED
exit /b 1
