@echo off
setlocal

set "source_dir=%~dp0."
set "build_dir=%~dp0build"
set "dist_dir=%~dp0dist"

where cmake >nul 2>nul
if errorlevel 1 goto missing_cmake

if not defined VCPKG_ROOT goto missing_vcpkg
if not exist "%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" goto missing_vcpkg

if exist "%~dp0steamworks_sdk\sdk\public\steam\steam_api.h" if exist "%~dp0steamworks_sdk\sdk\redistributable_bin\win64\steam_api64.lib" if exist "%~dp0steamworks_sdk\sdk\redistributable_bin\win64\steam_api64.dll" goto sdk_ready
if not defined STEAMWORKS_SDK_PATH goto missing_sdk
if not exist "%STEAMWORKS_SDK_PATH%\public\steam\steam_api.h" goto missing_sdk
if not exist "%STEAMWORKS_SDK_PATH%\redistributable_bin\win64\steam_api64.lib" goto missing_sdk
if not exist "%STEAMWORKS_SDK_PATH%\redistributable_bin\win64\steam_api64.dll" goto missing_sdk

:sdk_ready
echo Configuring Release build...
cmake -S "%source_dir%" -B "%build_dir%" -A x64 ^
    "-DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" ^
    -DVCPKG_TARGET_TRIPLET=x64-windows-static ^
    -DSTEAM_TUNNEL_BUILD_TESTS=ON ^
    "-DSTEAMWORKS_SDK_PATH=%STEAMWORKS_SDK_PATH%"
if errorlevel 1 goto failed

echo Building Release...
cmake --build "%build_dir%" --config Release --parallel
if errorlevel 1 goto failed

echo Running tests...
ctest --test-dir "%build_dir%" -C Release --output-on-failure
if errorlevel 1 goto failed

echo Preparing distribution directory...
cmake -E remove_directory "%dist_dir%"
if errorlevel 1 goto failed
cmake --install "%build_dir%" --config Release --prefix "%dist_dir%"
if errorlevel 1 goto failed
if not exist "%dist_dir%\steam-tunnel.exe" goto failed

echo.
echo Release package is ready:
echo %dist_dir%
pause
exit /b 0

:missing_cmake
echo CMake was not found in PATH.
goto failed

:missing_vcpkg
echo VCPKG_ROOT is missing or does not contain scripts\buildsystems\vcpkg.cmake.
goto failed

:missing_sdk
echo Steamworks SDK was not found. Set STEAMWORKS_SDK_PATH or use steamworks_sdk\sdk.
goto failed

:failed
set "exit_code=%errorlevel%"
if "%exit_code%"=="0" set "exit_code=1"
echo.
echo Build failed with error code %exit_code%.
pause
exit /b %exit_code%
