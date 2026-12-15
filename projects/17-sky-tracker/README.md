# Project 17: Sun, Moon and planet tracker

Arduino sketch for the Waveshare ESP32-S3-Touch-LCD-1.46B, based on project 16.
Configured for **latitude 54.0, longitude -1.2** (north positive, east positive).
Observer height defaults to 0 metres; edit it if known.

Hold the display facing you, with the back pointing toward the sky you want to
identify. Coloured, labelled markers for the Sun, Moon and all seven other
planets appear over very dark blue sky and dark green ground. The crosshair
is the viewing direction; the circular field of view spans 80 degrees.

## Build and upload

Use Arduino CLI and Espressif's ESP32 core 3.1.1, as for project 16. The helper
downloads pinned display drivers and Astronomy Engine; no Python is needed.
From PowerShell in this folder:

```powershell
# Compile only
.\build.ps1

# Upload and set UTC from your PC; replace COM5 if needed
.\build.ps1 -Port COM5 -Upload
```

Close other serial monitors. Upload replaces the program on the board;
project 16's source files are unchanged. Downloads and compiler progress are
shown. A full compile can take several minutes. Use the build helper, because
the sketch needs vendor sources and a display DMA completion callback.

## First use

1. Hold the display upright with its back aimed horizontally during calibration
   (about two seconds). This learns screen-up and gyro bias. Movement restarts
   the sample window; after ten seconds calibration reports failure.
2. Wait for time to be set. The upload helper reports `UTC confirmed by tracker`
   when the board acknowledges the PC time. Your PC clock must be correct.
3. Hold the screen upright, with its back pointing toward **true north**, near
   the horizon. Briefly press and release BOOT to align. Use a known landmark
   or a phone compass configured for true north as your reference.
4. Turn or tilt the board to explore. Objects appear when their directions are
   within the field of view, including below the astronomical horizon.
5. Realign north periodically. A reminder appears after two minutes, but this
   is not an accuracy guarantee: realign sooner if markers drift.

The QMI8658 has no compass. The gyro tracks relative turns but heading drifts;
the accelerometer corrects tilt, not north. This is a sky-finding demonstration,
not telescope-grade pointing. Near straight up/down, azimuth is ambiguous,
although the vector-based object projection still works.

## Controls

| Control | Action |
|---|---|
| BOOT: short press/release | Set current horizontal viewing direction to true north |
| BOOT: hold 1.2 seconds, release | Recalibrate gyro; keep still, then align north again |
| PWR: hold until startup, release | Turn on from battery |
| PWR: hold two seconds, release | Disable battery power; USB can still power the board |

Do not hold BOOT during reset unless you want the bootloader. Touch is not
used. Sensor/timing faults suppress object markers; hold BOOT to recalibrate.

## Clock: USB or optional Wi-Fi

The upload helper calls `set-time.ps1` automatically. To set time without
compiling or uploading again:

```powershell
.\set-time.ps1 -Port COM5
```

Time continues when you unplug USB and stay powered by the battery.
**After a reset or power-off, set time again.** This version does not read/write
the onboard RTC. Without time it shows `SET TIME VIA USB` and hides objects;
it does not substitute firmware build time. If time setting after upload
fails, the firmware may still have uploaded: close serial monitors and retry
`set-time.ps1`.

For Wi-Fi time at startup, copy `wifi_secrets.example.h` to `wifi_secrets.h`,
enter SSID/password locally, and rebuild/upload. The private file is ignored
by Git. NTP gets up to 30 seconds, then Wi-Fi turns off. USB time remains
available if Wi-Fi fails. Astronomy calculations run entirely on the ESP32.

## Settings and first hardware check

`TrackerConfig.h` holds location, height, field of view, below-horizon display
and the outward screen normal. Forward is sensor +Z, corrected following the
on-board report of inverted elevation. Calibration learns screen-up from
gravity and derives screen-right, accounting for the observed 45-degree sensor
mounting offset. Hold the display upright in the orientation you intend to use,
with its back aimed horizontally. Calibration rejects a nearly flat display.

The learned screen frame stays fixed until the next gyro calibration. A short
BOOT press changes only the north reference; it does not redefine screen-up.
Check after upload:

- Upright/level: blue sky above green ground, horizon horizontal.
- Point upward: more sky, increasing ALT.
- Point downward: more ground, decreasing ALT.
- Turn north toward east: AZ increases toward 90.
- Roll: the horizon tilts rather than being forced level.

If calibration fails, hold BOOT for 1.2 seconds, release, then keep the board
upright and stationary. Do not change observer coordinates to fix orientation.
The software regression tests cover the 45-degree mounting and up/down signs;
physical behavior still needs an on-board check.

## What the markers mean

Astronomy Engine calculates topocentric positions (including lunar parallax),
coordinates of date, aberration and standard refraction. A separate task updates
positions every five seconds; rendering targets 20 FPS. Stale positions are
hidden after 15 seconds. Actual performance needs hardware verification.

The view does not model cloud, buildings, terrain, daylight visibility or
limiting magnitude. A marker does not guarantee naked-eye visibility. Sun/Moon
symbols are enlarged markers, not angular-size or Moon-phase illustrations.
Below-horizon objects appear over the green ground. Set SHOW_BELOW_HORIZON to
false in TrackerConfig.h to hide them again. Labels
try to avoid each other; crowded objects may show only their dots.

Serial at 115200 baud accepts newline-terminated `N` (north alignment), `C`
(calibration), and `T <Unix seconds>` (UTC). Prefer set-time.ps1 for actual time.

## Tests and sources

`tests.cpp` tests actual tracking/projection code, eastward turns, zenith,
combined rotations, gravity correction, solar-coordinate sanity checks at the
configured location, longitude changes and invalid inputs. Run `test.ps1` with
MinGW installed, or pass its bin folder with -CompilerDirectory. Physical
orientation, clock communication, display appearance and tracking accuracy
still need on-board checks.

Build dependencies are downloaded at pinned revisions, retaining source notices:

- [Waveshare drivers](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.46/tree/fda89ff2ff32eb1bce561901225c6a36fa684237/example/Arduino-3.1.1/examples/LVGL_Arduino): fda89ff2ff32eb1bce561901225c6a36fa684237.
- [Astronomy Engine (MIT)](https://github.com/cosinekitty/astronomy/tree/865d3da7d8112bbc7911238052c6af4aaf877181/source/c): 865d3da7d8112bbc7911238052c6af4aaf877181.
- [Board specifications](https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.46).

