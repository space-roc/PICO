# Project status

Where work stands, so a new session can pick up from here. Last updated
30 December 2026, after commit `5be19f9` ("Latest LCARS project update").

## Current focus: ESP32 LCARS clock

Project folder: [projects-ESP32-1.8inch/1-lcars-clock](projects-ESP32-1.8inch/1-lcars-clock/).
Its [README](projects-ESP32-1.8inch/1-lcars-clock/README.md) covers the
features, controls, build and tests. Its
[LCARS_SCHEMA.md](projects-ESP32-1.8inch/1-lcars-clock/LCARS_SCHEMA.md) covers
the screen layouts.

Screens, all committed and on the board: clock (digital and analogue),
stopwatch, countdown timer, sky map (planets, stars, constellations, deep-sky
objects), **Starlink tracker** and **Star Trek facts**.

### Open item: Starlink download not yet seen working on the board

Everything else is tested on the board. The Starlink screen draws (about
22 ms a frame), but the board has not yet completed a download of the orbits.

What happened on 29 December:

1. First try: `SSL - Memory allocation failed`. The free internal RAM was too
   low for TLS. Fixed by putting the glyph cache and the sky task's stack in
   PSRAM. About 112 KB of internal RAM is now free at start-up.
2. Second try: the download started, but the board was restarted before it
   finished, because reopening COM9 from Python restarts the S3. It was also
   slow, because the CSV was read one byte at a time. Fixed: it now reads
   4 KB blocks and stops at Content-Length.
3. Third try: `403 GP data has not updated since your last successful
   download`. CelesTrak had counted the interrupted download. Fixed: this
   kind of 403 now waits 2 hours, not 24 (`NOT_UPDATED` in `SatService.h`).
4. Fourth try (18:46 UTC): CelesTrak returned `HTTP 500 Internal Server
   Error` for the Starlink group. A small ISS query from the PC worked at the
   same moment, so the fault was at CelesTrak's end. The board retries on its
   own about every 2 hours while it is powered and has Wi-Fi.

Next steps:

- Plug in the S3 side and **read the serial log only**. Don't send `L` first:
  the board may already have downloaded on its own. Look for:
  - At start-up: `Starlink: N orbits from flash` (the data is saved), or
    `Starlink: no orbits in flash yet`.
  - `Starlink pass 1: N satellites in X s`: how long a full SGP4 pass takes.
- If it has no data, send `L` once and keep the **same** serial session open
  for at least 3 minutes. Expect `Starlink: N orbits downloaded in X s`, then
  `orbits saved to flash`.
- Not yet tried on the board: tapping a satellite to track it, and frame
  times with about 10,000 satellites loaded (serial `D`).
- Possible later feature: loading the Starlink catalogue over USB, for use
  without Wi-Fi (as `projects/17b-starlink-tracker` does).

## Board: Waveshare ESP32-S3-Knob-Touch-LCD-1.8

The board has two chips behind one USB-C port. Turning the plug over
switches which chip is connected.

| Chip | Port (usual) | Shows as | Notes |
|------|--------------|----------|-------|
| ESP32-S3 | COM9 | USB Serial Device, `VID_303A&PID_1001` | Runs the LCARS clock. Upload here. |
| ESP32-U4WDH | COM8 | USB-SERIAL CH340, `VID_1A86` | Factory Bluetooth firmware. **Never flash.** |

- Before every upload, check the port is `VID_303A`:
  `Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -match 'VID_303A|VID_1A86' }`.
- The factory firmware of both chips is backed up in
  [projects-ESP32-1.8inch/0-factory-firmware-backup](projects-ESP32-1.8inch/0-factory-firmware-backup/).

## Working notes

- **Build and upload** (from the project folder): `.\build.ps1 -Port COM9 -Upload`.
  This uses arduino-cli with esp32 core 3.1.1, 16 MB flash, the
  `app3M_fat9M_16MB` partitions and OPI PSRAM. `fetch-deps.ps1` downloads
  astronomy.c and SGP4.c, pinned by SHA-256, into `.deps/`.
- **PC tests:** `.\test.ps1`. Add `-PreviewDirectory <dir>` to also write
  preview BMPs of every screen. It needs MinGW in `C:/msys64/mingw64/bin`.
- **Serial (115200):** opening COM9 from Python restarts the S3, and lines
  printed in the first ~2 s after a restart are lost. Use one long session
  rather than reopening the port. Commands: `T` (set time), `S` (sync),
  `U` (UTC or local), `F`/`R`/`M`/`B` (swipes), `P x y` (tap), `K n` (knob),
  `G dx dy` (drag), `L` (download Starlink now), `D` (debug and frame times).
- **Menu tap points** (for `P x y`): discs sit 96 px from the centre
  (180,180), clockwise from the top, in this order: clock, stopwatch, timer,
  sky, Starlink, facts. Starlink is at `P 97 228` and Facts at `P 97 132`.
- **CelesTrak:** download a group at most once every 2 hours. Downloading
  more often gets the address blocked. A PC download of the Starlink group
  counts against the board's address too.
- **Memory:** mbedTLS in this core can only use internal RAM. Keep new large
  buffers in PSRAM; the start-up line `Internal RAM: N bytes free` shows the
  headroom.
- **Secrets:** each project's `wifi_secrets.h` holds Wi-Fi credentials. It is
  gitignored; only the `wifi_secrets.example.h` files are committed.

## Other projects

- Raspberry Pi Pico projects and tutorials: see the main [README](README.md).
- `projects/17b-starlink-tracker` is the source of the clock's orbit code
  (`Orbit.c`, `CatalogCsv.h`, `CelestrakCA.h`).
