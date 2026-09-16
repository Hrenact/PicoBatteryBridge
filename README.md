# PicoBatteryBridge

An unofficial SteamVR integration that reads battery information for devices connected through PICO Connect and exposes it in SteamVR's device battery display.

## Status

Working development prototype. It has been validated with PICO Connect 10.6.6,
SteamVR 2.17.9, and a PICO 4 Pro on Windows.

## Goals

- Read the current battery level of a PICO headset connected through PICO Connect.
- Expose the battery level to SteamVR alongside headset and controller battery information.
- Keep the integration lightweight and easy to install.

## How it works

PicoBatteryBridge runs as a companion OpenVR server driver. It does not create
virtual devices or provide tracking and input. Instead, it:

1. Incrementally reads `DeviceBatteryVolumesEvent` records from PICO Connect's
   `pico_connect_sdk.log`.
2. Finds the existing `PICO_HMD`, `PICO_CONTROLLER_LEFT`, and
   `PICO_CONTROLLER_RIGHT` devices.
3. Sets only the OpenVR battery-status and battery-percentage properties.

Battery events older than 90 seconds are rejected. If the source becomes stale
or a device becomes inactive, the original OpenVR properties are restored. If a
future PICO driver provides valid battery information itself, native support is
left untouched.

## Build

Requirements:

- 64-bit Windows
- Visual Studio 2022 with the Desktop development with C++ workload
- CMake 3.21 or newer

```powershell
git submodule update --init --recursive
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The packaged development driver is created under
`build/picobatterybridge`.

## Development installation

Register the driver using the `vrpathreg.exe` shipped with SteamVR:

```powershell
vrpathreg.exe adddriver "<repository>\build\picobatterybridge"
```

Remove it with:

```powershell
vrpathreg.exe removedriver "<repository>\build\picobatterybridge"
```

Restart SteamVR after registering or replacing the driver.

## Disclaimer

PicoBatteryBridge is an independent, unofficial project and is not affiliated with or endorsed by PICO or Valve.
