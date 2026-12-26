@echo off
setlocal
rem Exercise the local x64 compiler and SDK without downloading anything.
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" goto :missing
set "vsroot="
for /f "usebackq delims=" %%i in (`call "%vswhere%" -products * -version "[17.0,18.0)" -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -latest -property installationPath`) do set "vsroot=%%i"
if not defined vsroot goto :missing
call "%vsroot%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo
if errorlevel 1 exit /b 1
set "build=%~dp0..\..\build\windows-smoke"
cmake -S "%~dp0." -B "%build%" -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 1
cmake --build "%build%" --clean-first
if errorlevel 1 exit /b 1
"%build%\toolchain_check.exe"
exit /b %errorlevel%

:missing
echo Visual Studio 2022 C++ Build Tools not found. 1>&2
exit /b 1
