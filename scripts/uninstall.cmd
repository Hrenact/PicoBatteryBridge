@echo off
rem Unregister and remove the picobatterybridge SteamVR driver.
set VRPATHREG=C:\Program Files (x86)\Steam\steamapps\common\SteamVR\bin\win64\vrpathreg.exe
set DEST=%LOCALAPPDATA%\PicoBatteryBridge\picobatterybridge
"%VRPATHREG%" removedriver "%DEST%"
if errorlevel 1 (
  echo vrpathreg failed - is SteamVR fully exited?
  pause
  exit /b 1
)
rmdir /s /q "%LOCALAPPDATA%\PicoBatteryBridge"
if exist "%DEST%" (
  echo Some files are still in use by SteamVR; delete %LOCALAPPDATA%\PicoBatteryBridge after SteamVR exits.
) else (
  echo Removed. Restart SteamVR (fully exit first) to unload the driver.
)
pause
