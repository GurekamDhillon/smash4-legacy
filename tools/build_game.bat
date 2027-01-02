@echo off
setlocal
rem Finds Visual Studio's C++ tools, then runs build_game.py with the same arguments.
rem Re-entering VsDevCmd in an initialized prompt can overflow cmd's line limit.
if not defined VSCMD_VER goto :find_tools
if "%VSCMD_VER:~0,3%"=="17." if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" if /i "%VSCMD_ARG_HOST_ARCH%"=="x64" if defined VCToolsInstallDir if defined WindowsSdkDir goto :tools_ready
:find_tools
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" goto :missing
set "vsroot="
for /f "usebackq delims=" %%i in (`call "%vswhere%" -products * -version "[17.0,18.0)" -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -latest -property installationPath`) do set "vsroot=%%i"
if not defined vsroot goto :missing
call "%vsroot%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo
if errorlevel 1 exit /b 1
:tools_ready
set "build_python="
for /f "usebackq delims=" %%P in (`powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0python312.ps1"`) do set "build_python=%%P"
if not defined build_python goto :missing_python
"%build_python%" "%~dp0build_game.py" %*
exit /b %errorlevel%

:missing_python
echo Python 3.12 not found. Run tools\setup_windows.bat -CheckOnly. 1>&2
exit /b 1

:missing
echo Visual Studio 2022 C++ Build Tools not found. See docs\TASK-4.md 1>&2
exit /b 1
