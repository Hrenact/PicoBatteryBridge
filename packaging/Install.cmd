@echo off
setlocal

powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\install.ps1" -DriverSource "%~dp0driver\picobatterybridge" %*
set "PBB_EXIT_CODE=%ERRORLEVEL%"

echo.
if "%PBB_EXIT_CODE%"=="0" (
    echo PicoBatteryBridge installation completed successfully.
) else (
    echo PicoBatteryBridge installation failed with exit code %PBB_EXIT_CODE%.
    echo See README.zh-CN.md or README.md for troubleshooting instructions.
)
echo.
pause
exit /b %PBB_EXIT_CODE%
