# Project 18: LCARS-style pocket watch

A Star Trek LCARS-style pocket watch for the Waveshare ESP32-S3-Touch-LCD-1.46B
(the same board as projects 16, 17 and 17b). It is a personal, fan-made design
in the LCARS style, not studio artwork.

The face shows:

- the time as large HH:MM digits, plus seconds
- a ring of 60 segments around the edge that fills in as the seconds pass
- the date, and a stardate from a simple fan formula
- black codes on the colour blocks: day of year, time zone (GMT, BST or UTC),
  time source (NTP, USB or OFF), ISO week and year
- the sync status under the frame

**Swipe across the screen** to switch to the analogue face, and swipe again to
switch back. The faces slide across in the direction your finger moves, over
about a third of a second. Taps are ignored. The analogue face has:

- LCARS pill-shaped hands with black edges, and a sweeping red second hand
- a band of curved LCARS bars with 12, 3, 6 and 9 in the gaps
- a minute track with the hours marked in lilac and the quarters in orange
- the date, the stardate, and pills for the time zone and time source

The watch remembers which face you chose, even after a power-off.

The design rules (colours, sizes, layout and states) are in
[LCARS_SCHEMA.md](LCARS_SCHEMA.md). Reuse `LcarsStyle.h` and `WatchFace.h` for
later LCARS apps on this display.

## Build and upload

You need Arduino CLI and Espressif's ESP32 core 3.1.1, as for project 17. Run
these from PowerShell in this folder:

```powershell
# Compile only
.\build.ps1

# Upload, then set the time from your PC; replace COM5 if needed
.\build.ps1 -Port COM5 -Upload
```

The helper downloads the pinned Waveshare display drivers. Close any serial
monitor before you upload.

## Wi-Fi time

1. Copy `wifi_secrets.example.h` to `wifi_secrets.h`.
2. Enter your SSID and password.
3. Rebuild and upload.

`wifi_secrets.h` is ignored by Git.

At startup the watch turns Wi-Fi on, gets the time from NTP and turns Wi-Fi off
again. It does this again every 6 hours, which keeps the clock accurate while
saving battery. If an attempt fails (30-second limit) it retries after 15
minutes. These values are in `WatchConfig.h`.

The watch shows UK local time, switching between GMT and BST automatically. To
use another zone, change `TIMEZONE` in `WatchConfig.h` to a POSIX time zone
string.

Without Wi-Fi, set the time over USB:

```powershell
.\set-time.ps1 -Port COM5
```

USB time keeps running on battery, but is lost after a reset or power-off.

## Controls

| Control | Action |
|---|---|
| Swipe across the screen (any direction) | Slide to the other face |
| BOOT: short press | Switch between local time and UTC |
| BOOT: hold 1.2 seconds, release | Sync with NTP now |
| PWR: hold until startup, release | Turn on from battery |
| PWR: hold two seconds, release | Turn off battery power (USB can still power the board) |

Over serial (115200 baud, one command per line), `T <Unix seconds>` sets UTC,
`S` syncs now, `U` switches between local time and UTC, `F` slides to the other
face, and `D` turns on debug reports (frame times, slide timing and each touch
stroke's start and end coordinates).

If a swipe makes the faces slide the wrong way, set `TOUCH_FLIP_X`,
`TOUCH_FLIP_Y` or `TOUCH_SWAP_XY` in `WatchConfig.h`. The `D` touch reports show
which way the panel's axes run.

## How drawing stays fast

Drawing every anti-aliased curve from scratch takes a few hundred ms per frame
on the ESP32, so the watch caches what does not change:

- Each face's static layer (the frame, curved bars and, for the digital face,
  HH:MM) is drawn once into PSRAM and only redrawn when it changes.
- The seconds ring's pixel positions and the digit outlines are worked out at
  startup.
- Frames are drawn in the panel's byte order and sent by a separate display
  task, so one frame is sent while the next is drawn.
- A slide prepares both faces once, then each animation frame just copies
  rows from the two pictures.

On the watch this measures about 28 ms to draw a digital frame, 50 ms for an
analogue frame and 19 ms to send one. The slide runs at about 43 frames per
second. `tests.cpp` checks that the cached drawing matches the full drawing
pixel for pixel.

## What the link block colour means

The second block on the left shows the time link:

| Colour | Meaning |
|---|---|
| Ice blue | Synced with NTP in the last 24 hours |
| Orange, blinking | Syncing now |
| Red | Last sync failed, or the last sync was more than 24 hours ago |
| Grey | No Wi-Fi configured |

## Tests and preview

`test.ps1` compiles `tests.cpp` on the PC with MinGW (default
`C:/msys64/mingw64/bin`). It tests the calendar maths (ISO weeks, stardates,
the `millis()` wrap) and checks that the face stays inside the screen.
To also save preview images of the face:

```powershell
.\test.ps1 -PreviewDirectory .test-build
```

This writes `preview-synced.bmp`, `preview-analogue.bmp` and `preview-waiting.bmp`. The images come from
the same drawing code the watch uses. Colours and brightness on the real panel
still need checking by eye.

## Sources

- [LCARS (Wikipedia)](https://en.wikipedia.org/wiki/LCARS): background on Michael Okuda's interface design.
- [Design lessons from Star Trek interfaces (Gizmodo)](https://gizmodo.com/5945379/consider-these-crucial-star-trek-lessons-before-creating-your-next-user-interface)
- [Experimental Okudagram interfaces (Hackaday.io)](https://hackaday.io/project/7128-experimental-okudagram-interfaces)
- [Waveshare drivers](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.46/tree/fda89ff2ff32eb1bce561901225c6a36fa684237/example/Arduino-3.1.1/examples/LVGL_Arduino), pinned at fda89ff2ff32eb1bce561901225c6a36fa684237.
