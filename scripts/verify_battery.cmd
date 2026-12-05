@echo off
rem Ask the running SteamVR what battery it currently sees on the PICO devices.
"%~dp0..\build\tools\openvr_battery_probe.exe"
echo.
echo battery_error=0 and provides=true means the bridge is feeding SteamVR.
pause
