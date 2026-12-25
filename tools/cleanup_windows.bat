@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0cleanup_windows.ps1" %*
pause
