@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0ci-cd.ps1" %*
exit /b %errorlevel%
