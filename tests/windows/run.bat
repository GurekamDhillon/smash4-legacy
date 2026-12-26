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
set "scheduler=OFF"
set "rollback=OFF"
set "os_test=OFF"
set "core_test=OFF"
if not "%~1"=="" if /i not "%~1"=="scheduler" if /i not "%~1"=="rollback" if /i not "%~1"=="os" if /i not "%~1"=="core" exit /b 2
if /i "%~1"=="scheduler" (
  set "build=%~dp0..\..\build\windows-scheduler"
  set "scheduler=ON"
)
if /i "%~1"=="rollback" (
  set "build=%~dp0..\..\build\windows-rollback"
  set "scheduler=ON"
  set "rollback=ON"
  python "%~dp0rollback.py" prepare
  if errorlevel 1 exit /b 1
)
if /i "%~1"=="os" (
  set "build=%~dp0..\..\build\windows-os"
  set "scheduler=ON"
  set "os_test=ON"
  set "CC=clang"
  python "%~dp0rollback.py" prepare-os
  if errorlevel 1 exit /b 1
)
if /i "%~1"=="core" (
  set "build=%~dp0..\..\build\windows-core"
  set "scheduler=ON"
  set "core_test=ON"
  set "CC=clang"
  python "%~dp0rollback.py" prepare-core
  if errorlevel 1 exit /b 1
)
cmake -S "%~dp0." -B "%build%" -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release -DCHECK_SCHEDULER=%scheduler% -DCHECK_ROLLBACK=%rollback% -DCHECK_OS=%os_test% -DCHECK_CORE=%core_test%
if errorlevel 1 exit /b 1
cmake --build "%build%" --clean-first
if errorlevel 1 exit /b 1
"%build%\toolchain_check.exe"
if errorlevel 1 exit /b 1
if "%scheduler%"=="ON" "%build%\scheduler_rules.exe"
if errorlevel 1 exit /b 1
if "%rollback%"=="ON" python "%~dp0rollback.py" check
if errorlevel 1 exit /b 1
if "%os_test%"=="ON" python "%~dp0rollback.py" check-os
if errorlevel 1 exit /b 1
if "%core_test%"=="ON" python "%~dp0rollback.py" check-core
exit /b %errorlevel%

:missing
echo Visual Studio 2022 C++ Build Tools not found. 1>&2
exit /b 1
