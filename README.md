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

Exit SteamVR, then run the development installer from the repository root:

```powershell
.\scripts\install.ps1
```

It copies the packaged driver to
`%LOCALAPPDATA%\PicoBatteryBridge\picobatterybridge`, discovers the active SteamVR runtime,
registers the driver with `vrpathreg.exe`, and verifies the registration.

To uninstall, exit SteamVR and run:

```powershell
.\scripts\uninstall.ps1
```

Both scripts refuse to continue while `vrserver.exe` is running, preventing an
in-use driver DLL from being replaced or removed.

For portable or development installations, both scripts accept an explicit
root directory whose final component must be `PicoBatteryBridge`:

```powershell
.\scripts\install.ps1 -InstallRoot "F:\VRTools\PicoBatteryBridge"
.\scripts\uninstall.ps1 -InstallRoot "F:\VRTools\PicoBatteryBridge"
```

## Release package

Build a distributable ZIP after compiling the Release configuration:

```powershell
.\scripts\package.ps1
```

The archive is written to `dist/PicoBatteryBridge-v0.1.0.zip`. It contains the
driver, double-clickable `Install.cmd` and `Uninstall.cmd` launchers, the
PowerShell scripts, and English and Chinese documentation.

See [README.zh-CN.md](README.zh-CN.md) for end-user installation,
uninstallation, and manual cleanup instructions. Manual cleanup removes the
driver registration with SteamVR's `vrpathreg.exe` before deleting the exact
PicoBatteryBridge installation directory. Do not delete the complete
`openvrpaths.vrpath` file because it also records SteamVR and other external
drivers.

## Disclaimer

PicoBatteryBridge is an independent, unofficial project and is not affiliated with or endorsed by PICO or Valve.

## License

PicoBatteryBridge is released under the [MIT License](LICENSE).
