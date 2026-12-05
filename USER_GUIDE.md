# PICO Connect battery → SteamVR (installed on this PC)

PICO Connect knows the headset/controller battery levels but never reports them to
SteamVR, so the PICO devices show no battery in SteamVR. This bridge fixes that:

- **Where the data comes from (live):** PICO Connect writes a
  `DeviceBatteryVolumesEvent` (HMD + left/right controller percent + active flag)
  every ~30 s while it is connected to the headset. The bridge follows PICO
  Connect's log files and reads the events from there.
- **How it gets into SteamVR:** a companion SteamVR driver (`picobatterybridge`)
  runs inside `vrserver`. It finds the devices `PICO_HMD`, `PICO_CONTROLLER_LEFT`,
  `PICO_CONTROLLER_RIGHT` (owned by PICO's own driver) and sets the OpenVR
  properties `Prop_DeviceProvidesBatteryStatus_Bool=true`,
  `Prop_DeviceBatteryPercentage_Float` and `Prop_DeviceIsCharging_Bool` on them.
  Battery icons then appear on the real devices in SteamVR / VR overlays
  (XSOverlay, OVR Toolkit, headset HUD).
- It is well-behaved: if the events stop (>90 s, e.g. streaming stopped) or a
  device becomes inactive, it restores the original properties. If PICO ever adds
  native battery reporting, it detects that and stands down automatically.

## Status

| Date | PICO Connect | State |
|---|---|---|
| 2026-10-27 | 10.6.6 | Verified end-to-end in SteamVR (`PICO_HMD battery=65% battery_error=0`). |
| 2026-12-02 | 10.6.6 → 20.6.7 | **Broke**: PICO moved the event to another log file in another folder (details below). |
| 2026-12-04 | 20.6.7 | Reader patched and reinstalled. Verified without SteamVR: reader against the live 20.6.7 logs (including a real log rotation) and the installed driver hosted the way vrserver hosts it (see "Tests"). It loads into SteamVR on the **next SteamVR start** — confirm with `scripts\verify_battery.cmd`. |

Based on the MIT-licensed project https://github.com/Hrenact/PicoBatteryBridge
(local changes: charging-state inference, version-proof log reader), built here
with a portable MinGW-w64 (`C:\pico4\tools\mingw64`) because VS2022 has no C++
workload installed. Upstream has no fix for 20.x (last commit 2026-09-17).

## Where PICO Connect writes the event

The event has moved between releases, which is what broke the first version of
the bridge (it followed one hard-coded file):

| PICO Connect | Data folder | File with the event | Line shape |
|---|---|---|---|
| 10.x | `%APPDATA%\PICO Connect\logs\` | `pico_connect_sdk.log` | `[2026-10-27 00:39:19.973] … receive event DeviceBatteryVolumesEvent, {…}, json_str= {"device_battery_volume":[…]}` |
| 10.x and 20.x | `%APPDATA%\PICO Connect\logs\` / `%APPDATA%\PICO Connect TMP\logs\` | `pico_connect<N>.log` (rotates to `<N+1>` at 2 MB, about every 30–40 min) | `[Dec-04-2026 01:15:20.497] [info]  receive json event, type: DeviceBatteryVolumesEvent, content: {"device_battery_volume":[…]}` (plus an `update battery info callback, battery_info: [...]` line with the same values) |

20.x installs itself as `PICO Connect TMP.exe` and splits streaming into a
separate "PICO Streaming Service V2" Windows service; its `pico_connect_sdk.log`
no longer contains the event at all.

The reader therefore no longer pins a file name. It scans every
`%APPDATA%\PICO Connect*\logs` folder, follows every `*.log` file in them that
is being written (picked up at their tail, so no start-up replay), switches to
new files as the logs rotate, and parses all three line shapes above with both
timestamp formats. Only a change of the **line format itself** could break it
again — see "If it stops working after a PICO update".

## Tests

Two test programs run on every build (`scripts\build_mingw.cmd` stops before
installing if either fails; binaries in `build\tests\`):

| Test | What it proves |
|---|---|
| `battery_log_reader_test.exe` | Every log line shape and timestamp format, and the file logic: both data folders found, stale old files ignored, appends followed, rotation to a new file followed, older data in another file never wins, truncated files re-read, unfinished lines wait. Run under an ASCII and a Chinese-named profile path. |
| `driver_host_test.exe [dll]` | Loads the real DLL the way vrserver does (`Init` → `RunFrame` → `Cleanup` against mock SteamVR interfaces), feeds it events from a temporary PICO Connect data folder and checks the properties written: battery on HMD and controllers, charging inferred from a rise/fall, an inactive controller restored, stale events restoring everything, recovery afterwards, and a device with its own battery reporting left untouched. Without a path it tests the installed DLL. |

They need neither SteamVR nor a headset. What they cannot show is SteamVR's own
UI (the battery icon in its device list) — that is what `verify_battery.cmd`
after a SteamVR start is for.

## Charging state (⚡ bolt)

PICO Connect itself does **not** have the charging state anywhere PC-side —
verified: no field in the battery event, no other power event in its event
stream, no charging indicator in its UI code. The bridge therefore derives it
by **inference** and sets `Prop_DeviceIsCharging_Bool` (SteamVR shows a
lightning bolt): battery percentage rising between events ⇒ charging, falling ⇒
discharging, steady ⇒ keeps the previous state.

- A plug-in/unplug is detected within ~1–2 events (30–60 s).
- Caveats: a battery sitting at 100 % or in slow standby discharge keeps the
  last shown state, and controllers only report while they are on.

## Headset

The SteamVR serials are the same for the PICO 4 Pro used in October
(`PICO_HMD`, `PICO_CONTROLLER_LEFT/RIGHT`) and for the headset PICO Connect
reports as `swan` since December 2026, so the bridge needed no change for the
headset swap. If a future
PICO driver renames them, the names are listed in
`C:\Program Files (x86)\Steam\logs\vrserver.txt` as
`Driver 'pico' started activation of tracked device with serial number '…'`.

## What is installed

| Thing | Path |
|---|---|
| Driver (registered with SteamVR) | `%LOCALAPPDATA%\PicoBatteryBridge\picobatterybridge` |
| Registration | `vrpathreg adddriver`, recorded in `%LOCALAPPDATA%\openvr\openvrpaths.vrpath` → `external_drivers` |
| Sources, build output + tools | `C:\pico4\PicoBatteryBridge\` (output in `build\`) |
| `pico_log_probe.exe` | prints the current battery straight from the PICO Connect logs (no SteamVR needed); `--watch` prints one line per event |
| `openvr_battery_probe.exe` | asks the running SteamVR what battery/charging it sees on the PICO devices |

A `driver_picobatterybridge.dll.old` next to the DLL exists after an update
while SteamVR was running (the loaded file is renamed to swap in the new one).
It cannot be deleted while SteamVR runs; the next build removes it.

## Verify / troubleshoot

```
C:\pico4\PicoBatteryBridge\scripts\verify_battery.cmd
```

Expected while PICO Connect is connected and streaming (instead of
`battery_error=4`):

```
PICO_HMD index=0 provides=true ... battery=100% battery_error=0 charging=... charging_error=0 ...
PICO_CONTROLLER_LEFT ... battery=NN% battery_error=0 ...
```

- **`battery_error=4` on all devices** → the driver is not (yet) loaded: fully
  exit SteamVR (check `vrserver.exe` in Task Manager) and start it again.
- **Is the driver reading the events?** `C:\Program Files (x86)\Steam\logs\vrserver.txt`,
  lines starting `[PicoBatteryBridge]`:
  - `watching <folder>` — the log folders found at start-up (there should be
    one per PICO Connect version installed).
  - `battery source: <file>` — the file the events are currently read from;
    it changes when the log rotates.
  - `received battery event HMD=…% L=…% R=…%` — one per event.
  - `set PICO_HMD battery to NN% charging=… (inferred)` — written to SteamVR.
  - `battery source unavailable: …` — no PICO Connect log folder was found.
- **Is PICO Connect writing the events?** `scripts\watch_battery.cmd` shows
  one line per event (about every 30 s, `age=0s`). `pico_log_probe.exe`
  without arguments gives the folders and file it looked at.
- **Controllers show nothing** → they report `active:false` when off/asleep; the
  bridge restores their properties then (icon reappears when they wake).
- **Updates are only every ~30 s** — that is how often PICO Connect itself emits
  the event; the driver applies each new event within ~1 s.

## If it stops working after a PICO update

The reader is found in `C:\pico4\PicoBatteryBridge\src\battery_log_reader.cpp`.

1. Find the new data folder: it is `%APPDATA%\PICO Connect…` (name starts with
   `PICO Connect`, e.g. `PICO Connect TMP`). The reader already scans all of
   them, so a renamed folder is not a problem.
2. Find where the event went (Command Prompt; in a batch file write `%%d`):
   `for /d %d in ("%APPDATA%\PICO Connect*") do @findstr /s /m /i /c:"DeviceBatteryVolumesEvent" /c:"battery_info" "%d\logs\*.log"`
   It lists every log file that contains the event. If the event moves to a
   file with another extension or outside the `logs` folder, adjust
   `RefreshFiles`.
3. If the line shape changed, add it to `ParseEventLine` and a case to
   `tests\battery_log_reader_test.cpp`, then run `scripts\build_mingw.cmd`.
4. If PICO's driver starts reporting battery itself, the bridge stands down by
   design (`native battery support detected for …` in vrserver.txt).

## Rebuild / uninstall

- Rebuild + reinstall: `scripts\build_mingw.cmd` (compiles, runs both tests,
  and installs — if SteamVR is running it hot-swaps the DLL via rename;
  restart SteamVR to activate).
- Uninstall: `scripts\uninstall.cmd` (unregisters + deletes; restart SteamVR
  afterwards). Or the original `scripts\uninstall.ps1` with SteamVR stopped.

## History of local changes

- **2026-10-27** — built from upstream; charging-state inference added.
- **2026-12-04** — broke after PICO Connect 20.6.7 (see above). Rewrote the log
  reader to be version-proof, added the `--watch` probe mode and the two tests.
  The driver host test also caught a bug from October: after "restoring
  original properties", a device last seen *discharging* kept the
  `Prop_DeviceIsCharging_Bool=false` the bridge had written. Restore now undoes
  every property the bridge wrote, whatever its value.
