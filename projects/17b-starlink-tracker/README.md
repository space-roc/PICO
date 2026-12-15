# Project 17b: Starlink sky tracker

Predict Starlink satellite positions on the Waveshare ESP32-S3-Touch-LCD-1.46B.
Based on project 17, including its tested upright calibration, manual north
alignment, dark blue sky, dark green ground and battery-power controls.
Location is **54.0 N, 1.2 W**, height 0 m (edit TrackerConfig.h if known).
This predicts orbits; it does not receive Starlink signals or detect satellites.

## Setup and upload

Use Arduino CLI with Espressif ESP32 core **3.1.1**, as in project 17.
From PowerShell in this folder:

```powershell
# Optional Wi-Fi configuration: edit the new file locally with your credentials
Copy-Item wifi_secrets.example.h wifi_secrets.h

# Compile without changing the board
.\build.ps1

# Upload and set UTC using your PC clock
.\build.ps1 -Port COM5 -Upload
```

Only run the copy command if wifi_secrets.h does not already exist; it is
git-ignored. The build needs Internet access for pinned source dependencies.
Close other serial monitors before uploading. Compilation can take several
minutes and prints progress. This project does not use Python.

The flash layout reserves a dedicated roughly 10 MB LittleFS partition for
orbit files. **Uploading changes the board's partition layout** from projects
using app3M_fat9M_16MB. The filesystem is formatted if it cannot mount. Do not
upload this over unrelated firmware whose stored filesystem data you need.
The source folders for projects 16 and 17 are unchanged. A later firmware update
with this same partition layout normally preserves the cached catalogue.

## Clock and orbital data

The tracker needs both an accurate UTC clock and current orbital elements.

- With Wi-Fi configured, it starts NTP and then downloads the CelesTrak Starlink
  catalogue over certificate-verified HTTPS. Wi-Fi remains available for later
  updates. A phone hotspot must support 2.4 GHz.
- Without Wi-Fi, preload a CSV catalogue over USB using the steps below. Once
  the clock is set, all orbit calculations run locally, including on battery.
- The clock continues when USB is unplugged and the battery keeps supplying
  power. After reset/power-off, synchronize again through Wi-Fi or USB:

```powershell
.\set-time.ps1 -Port COM5
```

The RTC is not used. Without a valid clock, no satellite markers are shown.
The upload helper automatically calls set-time.ps1, which checks the board's
acknowledgement. If it fails, firmware may still have uploaded: close serial
monitors and run set-time.ps1 again.

## Catalogue download and offline preload

The source is [CelesTrak's Starlink CSV catalogue](https://celestrak.org/NORAD/elements/gp.php?GROUP=starlink&FORMAT=csv).
CSV supports newer satellite catalogue IDs beyond the five-digit TLE limit.
Do not convert to legacy TLEs or trim the IDs.

If you prefer offline use, or CelesTrak rejects the board's download, save a
current CSV from that link on your PC, then run:

```powershell
.\upload-catalog.ps1 -Port COM5 -Path C:\path\to\starlink.csv
```

The helper streams lines over USB, waits for acknowledgements, and the ESP32
validates the entire file before replacing the cached catalogue. The transfer
can take several minutes for the full constellation. The old catalogue remains
available if transfer is interrupted or validation fails. Retry from the start.
Do not run two catalogue transfers simultaneously. The CSV has a 6 MB limit,
at most 20,000 records, and lines at most 510 characters. Oversized/invalid
catalogues fail visibly rather than silently dropping the remainder.

Downloads are attempted at most once every two hours, with the last attempt
persisted across restarts. Any non-200 HTTP response (including redirects) stops
automatic requests and displays the result; there is no repeated retry loop.
After investigating an error, send uppercase `R` plus newline at 115200 baud
to permit another request, still subject to the two-hour limit. Importing a
catalogue does not need an HTTP request. The last valid cache can be used offline.

The development environment returned HTTP 403 for the live catalogue request;
it was not retried. The parser and SGP4 engine are tested with reference data,
but successful live download, USB catalogue transfer and full-constellation
performance still require on-board validation. No stale or synthetic catalogue
is silently installed as if it were current Starlink data.

## Calibration and pointing

1. Hold the display upright, with its back aimed horizontally, during startup
   calibration. Keep it still for about two seconds.
2. Aim the back at **true north** and briefly press/release BOOT.
3. Point around. The field of view starts at 90 degrees across. Tap the screen to cycle 22.5, 45, 90 and 180 degrees. The top readout shows FOV in degrees and the number of Starlinks plotted within that circular view (including below the horizon). A stereographic projection keeps the 180-degree view finite; the ground and sky use the same projection. Allow time for the
   background scan to discover candidates after a large change in direction.
4. Realign north periodically; the onboard IMU has no compass and heading drifts.

| Control | Action |
|---|---|
| BOOT short press/release | Set the current direction as true north |
| BOOT hold 1.2 seconds then release | Recalibrate gyro/screen-up; hold upright and still, then align north |
| PWR hold until startup then release | Start on battery |
| PWR hold two seconds then release | Disable battery power; USB still supplies power if connected |

Do not hold BOOT during reset unless you intend to enter the bootloader.
Calibration learns the sensor's in-plane mounting offset. Forward remains +Z,
the orientation confirmed on the user's board in project 17. Touch is not used.

## Display and limits

- **Maroon to white:** above the horizon, interpolated by elevation from dark maroon at 0 degrees to white at 90 degrees, whether sunlit or in shadow.
- **Dim yellow:** below the horizon and sunlit.
- **Dark blue:** below the horizon and in Earth's shadow.
- **Purple:** orbit elements more than two days old, overriding elevation and below-horizon colours
  above. Elements over seven days old remain hidden.
- The selected satellite's name uses the same colour as its dot. A satellite
  exactly on the horizon uses the above-horizon colour.
- The satellite nearest the crosshair gets its name, range and illumination
  status. This avoids a screen full of overlapping labels.
- VIEW is markers within the displayed circle; MAP is cached valid positions;
  ALL is the loaded catalogue size. These are not counts of visible satellites.
- Below-horizon positions are shown over the green ground, as in project 17.
  Set SHOW_BELOW_HORIZON=false in TrackerConfig.h to hide them.

Initial discovery has priority: every catalogue entry is calculated once before
any entry is refreshed. Results are cached in PSRAM for the entire catalogue
(up to 20,000 records), so there is no 96-marker limit or viewing-direction
sampling. The field fills progressively; after the first pass, turning the
board reveals positions that are already cached. Invalid/expired orbits are
still excluded. Cached data gets its first pass before a network refresh.

Each pass calculates positions at its start time. Work runs in 12 ms budgets,
yielding between them so IMU and controls remain responsive. The display targets
5 FPS. After a completed pass, the worker pauses ten seconds before starting
the next full sweep. The interval between updates for an individual satellite
is therefore the sweep duration plus ten seconds, not 0.5 seconds.

FIRST/SCAN shows sweep progress. AGE is the age in seconds of the oldest
position visible in the current view (0 when no markers are drawn). MAP counts
cached valid results; a new pass replaces them progressively. This deliberately
favours a complete field over smooth, near-live motion. Markers are hidden once
their calculated positions are over five minutes old. Ephemeris-age colours
are separate: purple still means orbital elements over two days old.

Actual full-pass duration is measured on the board and printed to serial at
115200 baud. Adjust POSITION_REFRESH_PAUSE_SECONDS, CATALOG_WORK_BUDGET_MS,
DISPLAY_FRAME_MS and MAX_POSITION_AGE_SECONDS in TrackerConfig.h if needed.
Network downloads pause scanning, but cached positions remain displayed within
the age limit. A new catalogue starts a new first pass.

Elements more than seven days from their epoch are excluded. The display warns
when stale elements are being skipped. Manoeuvres and atmospheric drag can make
predictions inaccurate sooner. There is no guaranteed pointing accuracy.

SGP4 uses WGS72 orbital constants. TEME positions are rotated using GMST and
converted to local east/north/up using a WGS84 observer. UT1 is approximated by
UTC; polar motion and atmospheric refraction are omitted. Earth shadow is a
cylindrical approximation using Astronomy Engine's Sun direction, with its
equator-of-date frame approximated as TEME for this indicator. Penumbra,
brightness, clouds, daylight contrast and terrain are not modelled. Sunlit
does not mean visible to the naked eye.

## Files and verification

- StarlinkTracker.ino: display, board/IMU controls and serial commands.
- SatelliteService.h: catalogue, full-field position cache, HTTPS and sweeps.
- CatalogSweep.h: all-entries-first scheduling and refresh pauses.
- CatalogCsv.h: bounded CSV parser with field-name lookup and validation.
- Orbit.c / Orbit.h: C interface to pinned SGP4, preserving modern numeric IDs.
- SatelliteGeometry.h: Earth rotation, local viewing direction and shadow.
- Pointing.h / TrackerConfig.h: corrected screen mapping and observer settings.

`test.ps1` compiles native tests with MinGW (default C:/msys64/mingw64/bin).
It checks all-entries-first scheduling for 20,000 objects and published Vallado SGP4 vectors at epoch and six hours later, CSV
quoting/invalid data, six-digit IDs, UTC parsing, modern-date sidereal rotation,
local coordinate directions, shadow and the calibrated screen basis. Optionally
validate a downloaded CSV with `test.ps1 -Catalog path\to\starlink.csv`.
The tests do not contact CelesTrak.

Dependencies downloaded by the build retain their source notices:

- [SGP4 port and verification data](https://github.com/aholinch/sgp4), commit 552cb1489a52c3023ae70cb6c7e239e84c5950fe (Unlicense).
- [Astronomy Engine](https://github.com/cosinekitty/astronomy), commit 865d3da7d8112bbc7911238052c6af4aaf877181 (MIT).
- [Waveshare display drivers](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.46), commit fda89ff2ff32eb1bce561901225c6a36fa684237.
- [CelesTrak CSV specification](https://celestrak.org/NORAD/documentation/gp-data-formats.php) and [usage policy](https://celestrak.org/usage-policy.php).

CelestrakCA.h contains the public USERTrust RSA root from the local Windows
trusted root store, matching CelesTrak's verified certificate chain at creation.
If the server changes trust chains, update that certificate; do not disable
certificate verification to bypass a TLS failure.




IMU sampling continues between groups of eight background rows, every 64
satellites, and during display DMA waits, with a 4 ms polling interval. Each
frame uses a fixed orientation snapshot so these updates do not distort it.
A scheduling gap over 250 ms now requests north alignment instead of reporting
a sensor failure; missing sensor readings for 250 ms still report a sensor
fault. Hold BOOT to recalibrate after a genuine read timeout.
