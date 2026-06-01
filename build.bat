@echo off
REM Builds d3d11.dll (the Background Launch Crash Fix proxy).
REM Requires Visual Studio 2022 with the "Desktop development with C++" workload (x64).
setlocal
cd /d "%~dp0"

REM Locate the latest VS install that has the C++ x64 toolset.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSPATH="
if exist "%VSWHERE%" (
  for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
)
if not defined VSPATH (
  echo [ERROR] Visual Studio 2022 with C++ tools not found.
  exit /b 1
)
call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1

cl /nologo /O2 /MT /LD /EHsc /I src\minhook\include ^
   src\d3d11.cpp ^
   src\minhook\src\buffer.c src\minhook\src\hook.c src\minhook\src\trampoline.c src\minhook\src\hde\hde64.c ^
   /Fe:d3d11.dll /link User32.lib

if exist d3d11.dll ( echo. & echo [OK] Built d3d11.dll ) else ( echo [ERROR] Build failed & exit /b 1 )
