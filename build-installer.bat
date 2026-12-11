@echo off
setlocal

powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0cmake\build-installer.ps1"
exit /b %errorlevel%
