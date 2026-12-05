@echo off
rem Rebuild the driver and tools with the portable MinGW at C:\pico4\tools\mingw64,
rem run the reader tests and the driver host test, then reinstall the driver
rem (takes effect on the next full SteamVR restart).
setlocal
cd /d "%~dp0.."
set GXX=C:\pico4\tools\mingw64\bin\g++.exe
if not exist "%GXX%" (
  echo MinGW not found at %GXX%
  exit /b 1
)
if not exist build\tests mkdir build\tests
if not exist build\tools mkdir build\tools
if not exist build\picobatterybridge\bin\win64 mkdir build\picobatterybridge\bin\win64

rem The tests cover every log line shape and the file following/rotation logic.
"%GXX%" -std=c++17 -O2 -static -static-libgcc -static-libstdc++ -Isrc ^
  tests\battery_log_reader_test.cpp src\battery_log_reader.cpp ^
  -o build\tests\battery_log_reader_test.exe || exit /b 1
build\tests\battery_log_reader_test.exe || exit /b 1

"%GXX%" -std=c++17 -O2 -shared -static -static-libgcc -static-libstdc++ ^
  -DWIN32_LEAN_AND_MEAN -DNOMINMAX ^
  -Ithird_party\openvr\headers -Isrc ^
  src\device_provider.cpp src\driver_factory.cpp src\battery_log_reader.cpp ^
  -o build\picobatterybridge\bin\win64\driver_picobatterybridge.dll || exit /b 1
copy /y driver\driver.vrdrivermanifest build\picobatterybridge\ >nul

rem The host test loads the freshly built dll the way vrserver does and checks
rem the battery properties it writes, so a broken build is never installed.
"%GXX%" -std=c++17 -O2 -static -static-libgcc -static-libstdc++ ^
  -DWIN32_LEAN_AND_MEAN -DNOMINMAX -Ithird_party\openvr\headers ^
  tools\driver_host_test.cpp ^
  -o build\tests\driver_host_test.exe || exit /b 1
build\tests\driver_host_test.exe "%CD%\build\picobatterybridge\bin\win64\driver_picobatterybridge.dll" || exit /b 1

"%GXX%" -std=c++17 -O2 -static -static-libgcc -static-libstdc++ -Isrc ^
  tools\pico_log_probe.cpp src\battery_log_reader.cpp ^
  -o build\tools\pico_log_probe.exe || exit /b 1

"%GXX%" -std=c++17 -O2 -static -static-libgcc -static-libstdc++ ^
  -DWIN32_LEAN_AND_MEAN -DNOMINMAX -Ithird_party\openvr\headers ^
  tools\openvr_battery_probe.cpp third_party\openvr\bin\win64\openvr_api.dll ^
  -o build\tools\openvr_battery_probe.exe || exit /b 1
copy /y third_party\openvr\bin\win64\openvr_api.dll build\tools\ >nul

rem Install: ensure registration exists, then refresh the installed dll.
set DEST=%LOCALAPPDATA%\PicoBatteryBridge\picobatterybridge
if not exist "%DEST%\driver.vrdrivermanifest" (
  "C:\Program Files (x86)\Steam\steamapps\common\SteamVR\bin\win64\vrpathreg.exe" adddriver "%DEST%"
)
mkdir "%DEST%\bin\win64" 2>nul
copy /y build\picobatterybridge\driver.vrdrivermanifest "%DEST%\" >nul
del /q "%DEST%\bin\win64\driver_picobatterybridge.dll.old" 2>nul
copy /y build\picobatterybridge\bin\win64\driver_picobatterybridge.dll "%DEST%\bin\win64\" >nul
if errorlevel 1 (
  rem SteamVR holds the dll while it runs; rename the loaded file and retry.
  ren "%DEST%\bin\win64\driver_picobatterybridge.dll" driver_picobatterybridge.dll.old
  copy /y build\picobatterybridge\bin\win64\driver_picobatterybridge.dll "%DEST%\bin\win64\" >nul
)

echo Built and installed. Fully restart SteamVR to load the new driver.
pause
