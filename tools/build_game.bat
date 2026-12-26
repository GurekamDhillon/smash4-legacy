@echo off
setlocal
rem Finds Visual Studio's C++ tools, then runs build_game.py with the same arguments.
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" goto :missing
set "vsroot="
for /f "usebackq delims=" %%i in (`call "%vswhere%" -products * -version "[17.0,18.0)" -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -latest -property installationPath`) do set "vsroot=%%i"
if not defined vsroot goto :missing
call "%vsroot%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo
if errorlevel 1 exit /b 1
python "%~dp0build_game.py" %*
exit /b %errorlevel%

:missing
echo Visual Studio 2022 C++ Build Tools not found. See docs\TASK-4.md 1>&2
exit /b 1
