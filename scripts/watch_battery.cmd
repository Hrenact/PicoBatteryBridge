@echo off
rem Live battery feed straight from the PICO Connect logs (Ctrl+C to stop).
rem Prints one line per event PICO Connect writes, about every 30 seconds.
"%~dp0..\build\tools\pico_log_probe.exe" --watch
pause
