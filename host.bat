@echo off
setlocal
pushd "%~dp0" >nul
"%~dp0steam-tunnel.exe" host %*
set "exit_code=%errorlevel%"
popd >nul
if not "%exit_code%"=="0" (
    echo.
    echo Host exited with error code %exit_code%.
    pause
)
exit /b %exit_code%
