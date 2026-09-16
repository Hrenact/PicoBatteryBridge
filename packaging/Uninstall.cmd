@echo off
setlocal

powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\uninstall.ps1" %*
set "PBB_EXIT_CODE=%ERRORLEVEL%"

echo.
if "%PBB_EXIT_CODE%"=="0" (
    echo PicoBatteryBridge uninstallation completed successfully.
) else (
    echo PicoBatteryBridge uninstallation failed with exit code %PBB_EXIT_CODE%.
    echo See README.zh-CN.md or README.md for manual cleanup instructions.
)
echo.
pause
exit /b %PBB_EXIT_CODE%
