@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup_windows.ps1" %*
set "setup_result=%errorlevel%"
if "%~1"=="" pause
exit /b %setup_result%
