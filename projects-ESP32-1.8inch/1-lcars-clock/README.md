# 1 - LCARS-style clock, stopwatch, timer, sky map, Starlink tracker and Star Trek facts

The Star Trek LCARS-style clock from
[projects/18-star-trek-lcars](../../projects/18-star-trek-lcars), ported to the
**Waveshare ESP32-S3-Knob-Touch-LCD-1.8** (360 × 360 round screen with a
rotary knob). It is a personal, fan-made design in the LCARS style, not
studio artwork.

It runs on the board's **ESP32-S3** chip. Plug the USB-C cable in the way up
that shows **USB Serial Device** (it was COM9). The other way up reaches the
second ESP32 chip instead (CH340, COM8). The factory firmware for both chips
is in [0-factory-firmware-backup](../0-factory-firmware-backup).

## Screens

- **Clock, digital:** large HH:MM, seconds, a 60-segment seconds ring, date,
  stardate, and black codes on the colour blocks (day of year, time zone,
  time source, ISO week, year). The same face as project 18.
- **Clock, analogue:** LCARS pill-shaped hands with a sweeping second hand,
  curved LCARS bars, a minute track, date, stardate and status pills.
- **Rotary menu:** six apps as coloured discs round a central hub (clockwise
  from the top: clock, stopwatch, timer, sky, Starlink, facts), with the time
  in the middle. The app you came from has a peach outline.
- **Stopwatch:** MM:SS large with hundredths, the current lap and the last
  completed lap, and START/STOP and LAP/RESET buttons. The blocks show the
  hours, the state (`RDY`, `RUN`, `HLD`), the number of laps and the time of
  day. The outer ring fills with the seconds. It keeps running while you look
  at other screens.
- **Timer:** a countdown, HH:MM:SS, set with the knob. The blocks show the
  state (SET, RUN, PSE, END), the field being set and the time of day;
  the outer ring empties as the time runs out. When it reaches zero the
  board jumps to this screen from any other, the ring flashes red and the
  haptic motor buzzes every 2 seconds (for up to a minute) until you tap the
  screen. It keeps counting while you look at other screens.
- **Sky:** where the Sun, Moon and planets are, in a round window on the sky:
  sky above the horizon, ground below, an orange horizon, a faint 15-degree
  grid (altitude circles, and azimuth lines that fade out near the zenith),
  and compass points. Each body is drawn as a small picture with its name;
  the Moon shows its phase, and bodies below the horizon are faded. With
  STARS on it also shows 921 stars down to magnitude 4.5, coloured by
  temperature and sized by brightness, the lines and names of the 46
  main constellations, and 137 deep-sky objects: the 110 Messier nebulae,
  clusters and galaxies, the brightest southern ones (Omega Centauri, the
  Carina Nebula, the Magellanic Clouds and others) and seven black holes
  (Sgr A* at the centre of the Milky Way, M87*, Cygnus X-1 and others).
  Zooming in brings out fainter objects and names: star names start with
  the brightest at about 90° and reach all 378 named stars by about 20°.
  The top pill shows where the view points (azimuth and
  altitude), the bottom ones the field of view and the STARS and MENU
  buttons. The outer ring is a zoom gauge. It starts on the whole sky,
  looking straight up with north at the top (east is on the left, as when
  you lie on your back with your head to the north). Positions are
  recomputed every 5 seconds once the clock has the time.
- **Starlink:** the same sky window (STARS starts off here), with every
  Starlink satellite above the horizon as a dot: pale yellow in sunlight, dim
  blue in the Earth's shadow. Sunlit ones are the ones you might see by eye,
  in the hours after sunset and before dawn. The bottom line counts how many
  are up and how many of those are sunlit. Tap a satellite to track it: the
  view follows it across the sky, its name shows in the top pill and its
  elevation, range and lighting under that. See
  [Starlink satellites](#starlink-satellites).
- **Facts:** a random Star Trek fact from a library of 68 kept on the board
  (`Facts.h`), word-wrapped to fit the round screen in the largest lettering
  that fits. Each time you open it you get a different one; NEXT picks
  another.

The layouts are drawn for the 360 × 360 screen. The sizes and positions are
in [LCARS_SCHEMA.md](LCARS_SCHEMA.md).

## Controls

| Where | Control | Action |
|---|---|---|
| Clock, stopwatch or timer | Swipe up | Open the menu (it slides up from the bottom) |
| Menu | Tap an app | Open it |
| Menu | Swipe down | Go back to the app you came from |
| Clock | Swipe left or right | Slide to the other face |
| Stopwatch | Tap START / STOP | Start or stop (timed from when your finger touches) |
| Stopwatch | Tap LAP / RESET | Record a lap while running; reset to zero while stopped |
| Timer | Tap HRS, MIN or SEC | Choose which part the knob sets (while stopped) |
| Timer | Turn the knob | Set that part: hours 0-99, minutes and seconds 0-59, wrapping round |
| Timer | Tap START / PAUSE / RESUME | Start, pause or carry on |
| Timer | Tap RESET | Back to the time you set |
| Timer, time up | Tap anywhere (or DISMISS) | Stop the alarm |
| Sky | Drag | Move the sky with your finger |
| Sky | Turn the knob | Zoom: from the whole sky (180°) down to 5°, 1.25 times per click |
| Sky | Tap a body | Centre the view on it |
| Sky | Tap a named star or deep-sky object (within about 14 pixels) | Centre the view on it |
| Sky | Tap anywhere else | Centre the view on that point |
| Sky | Tap the AZ/ALT pill | Back to the whole sky |
| Sky | Tap STARS | Stars, constellations and deep-sky objects on or off (lit blue when on) |
| Sky | Tap MENU | Open the menu. Swipes drag the sky there, so swipe up can't |
| Starlink | All the sky controls | As on the sky screen (its own view and STARS setting) |
| Starlink | Tap a satellite (within about 14 pixels) | Track it: the view follows it |
| Starlink | Drag, tap elsewhere or tap the AZ/ALT pill | Stop tracking |
| Facts | Tap NEXT | Another random fact |
| Facts | Tap MENU, or swipe up | Open the menu |
| Anywhere | BOOT: short press | Switch the clock between local time and UTC |
| Anywhere | BOOT: hold 1.2 seconds, release | Sync with NTP now |

The **knob doesn't change screens**. On the sky and Starlink screens it zooms and on the
timer it sets the time; on the other screens its clicks reach
`onKnobTurn()` in `LcarsClock.ino` and are not used yet.

**There is no gyro or compass on this board.** The schematic shows only the
touch chip and the haptic driver on its I2C bus, so the sky view can't follow
the way you point the board. You aim it by hand: drag it, tap to centre and
turn the knob to zoom. To match the real sky, hold the screen up with its top
towards the compass point shown at the top. Following the board's direction
would need an external motion sensor (an IMU with a compass).

The sky screen needs your location, set in `WatchConfig.h`:
`OBSERVER_LATITUDE` (54.0), `OBSERVER_LONGITUDE` (-1.2, west is negative) and
`OBSERVER_HEIGHT_METRES`; the same values as project 17. A rough location is
fine.

The clock remembers which face you chose, even after a power-off. The
stopwatch and timer reset when the board restarts.

Over serial (115200 baud, one command per line): `T <Unix seconds>` sets UTC,
`S` syncs now, `U` switches between local time and UTC, `F`, `R`, `M` and `B`
act as a swipe left, right, up and down, `P x y` acts as a tap at x, y (for
example `P 88 180` taps the sky in the menu), `K n` acts as n knob clicks
(negative for the other way), `G dx dy` acts as a drag on the sky, `L`
downloads the Starlink orbits now (see below), and
`D` turns on debug reports (frame and slide times, sky drawing times, taps,
knob clicks and touch strokes).

If swipes go the wrong way or taps miss the buttons, set `TOUCH_FLIP_X`,
`TOUCH_FLIP_Y` or `TOUCH_SWAP_XY` in `WatchConfig.h`. The `D` reports show
the coordinates of each touch.

## Build and upload

You need Arduino CLI and Espressif's ESP32 core (tested with 3.1.1, as for
project 18). Run these from PowerShell in this folder:

```powershell
# Compile only
.\build.ps1

# Upload, then set the time from your PC (replace COM9 if needed)
.\build.ps1 -Port COM9 -Upload
```

The first build (or test run) downloads [Astronomy Engine](https://github.com/cosinekitty/astronomy)
(MIT licence) and [SGP4](https://github.com/aholinch/sgp4) (Unlicense) into
`.deps/`, each pinned to one revision and checked by SHA-256; later builds use
that copy. The display driver is included in this folder.
Close any serial monitor before you upload. Add `-KeepElf` to keep a copy of
the compiled program in `.test-build\LcarsClock.elf`, for decoding a crash
backtrace.

## Pictures of the Sun, Moon and planets

The pictures are 32 × 32 PNGs in [images/sky](images/sky), drawn by
`sky_sprites.py` (original artwork made in code). Each body is rendered as a
lit sphere with a texture made from 3-D noise, roughly matching the real
surface:
- **Sun:** granulation, a reddened limb and sunspots.
- **Moon:** its seas in their real places, with bright Tycho and Copernicus.
- **Mercury:** cratered.
- **Venus:** cloud bands.
- **Mars:** dark regions and a north polar cap.
- **Jupiter:** belts, zones and the Great Red Spot.
- **Saturn:** banded and flattened, with the C, B and A rings, the Cassini
  division and the rings' shadow.
- **Uranus:** pale and lying on its side.
- **Neptune:** a dark spot and white clouds.

Saturn's ball is 7 pixels in radius, so its rings fit in the square at
their true proportions. The firmware uses them
from `SkySprites.h`, which is made from the PNGs. To use your own pictures,
replace any of the PNGs (any size: they are scaled to 32 × 32, and
transparency is kept), then run:

```powershell
python sky_sprites.py header   # images/sky/*.png -> SkySprites.h
.\build.ps1 -Port COM9 -Upload
```

`python sky_sprites.py draw` redraws the original pictures (it overwrites the
PNGs). Both need Pillow, and `draw` also needs numpy (`pip install pillow numpy`). If you replace a picture,
keep the body about the same size within the square: `SPRITE_DISC` in
`WatchFace.h` gives each body's radius as a fraction of the picture's
half-width, and is used for the Moon's phase and the true size of the Sun and
Moon.

## Stars, constellations and deep-sky objects

`SkyStars.h` holds the stars to magnitude 4.5 with their proper names, the
lines of the 46 main constellations (ranks 1 and 2 of the 88) and the
deep-sky objects, as unit vectors. Deep-sky markers use the usual chart
shapes: an ellipse for a galaxy (`LILAC`; drawn level, as the data has no
tilt), a dotted circle for an open cluster, a crossed circle for a globular
cluster, a square for a nebula, a ringed circle for a planetary nebula, and a
black disc with an orange ring and accretion disc for a black hole. Large
objects grow to their true size as you zoom in. The black holes aren't
visible to the eye or in a telescope; their positions come from the
Wikipedia pages for each and were added to the script by hand. Names are
shortened where the catalogue's are long (`RENAME` in the script). It is made by
`sky_catalogue.py` from [celestial_data](https://github.com/dieghernan/celestial_data)
by Olaf Frohn and Diego Hernangómez (BSD 3-Clause licence; from d3-celestial,
stars from XHIP). The header is kept in this folder, so builds don't need the
script. To change the magnitude limit or which constellations are included,
edit `STAR_MAG_LIMIT` or `MAX_RANK` in the script, then run:

```powershell
python sky_catalogue.py   # downloads the pinned data into .deps/celestial, writes SkyStars.h
.\build.ps1 -Port COM9 -Upload
```

## Starlink satellites

The positions are worked out on the board from **orbital elements** published
by [CelesTrak](https://celestrak.org/NORAD/elements/gp.php?GROUP=starlink&FORMAT=csv)
(about 10,000 Starlinks). They are predictions, not live sightings.

- **Download:** over Wi-Fi, when the clock has the time and the saved set is
  over 12 hours old (`SAT_REFRESH_HOURS` in `WatchConfig.h`). The clock turns
  Wi-Fi on for it and off again afterwards, as it does for the time. The
  data comes over HTTPS, checked against CelesTrak's certificate authority
  (`CelestrakCA.h`). It is about 2 MB and takes under a minute.
- **Kept in flash** (the board's 9 MB FAT partition, `starlink.bin`, about
  0.7 MB), so the satellites show straight after a restart, even without
  Wi-Fi. The first start with this version formats that partition: it held
  nothing this clock used, and the factory firmware backup has its contents.
- **Limits:** CelesTrak updates the data about every 2 hours and blocks
  addresses that download more often, so the clock never tries more often
  than every 2 hours, and waits a day after a refusal (HTTP 403). A 403
  that only says there is no new data since the last download is not a
  refusal: it tries again 2 hours later. Serial `L` downloads at once
  whatever the timers say: use it sparingly.
- **Download speed:** the CSV (about 2 MB) is read from the TLS connection
  in 4 KB blocks. The TLS buffers need about 50 KB of internal RAM, so the
  sky task's stack and the glyph cache live in PSRAM; the start-up report
  `Internal RAM: N bytes free` shows what is left.
- **Without Wi-Fi** there is no way to load the data yet; the screen says
  `NEEDS WIFI FOR DATA`.
- **Old data:** orbits whose elements are over 7 days old are hidden (the
  screen says `ORBITS OUT OF DATE` if all are).

How it is worked out: SGP4 (the standard model for these elements) runs in
double precision, which this chip does in software, so a background task on
the second core runs it for each satellite in turn, about every 30 seconds.
For each one it stores the position, the plane and rate of its orbit and how
fast its height is changing; every frame (5 a second) the screen moves each
satellite along its orbit to the current time in fast single precision. The
PC tests check this against SGP4: within 0.1 km after a minute, 0.6 km after
5 minutes. A satellite whose last SGP4 position is over 10 minutes old is
hidden. Sunlight uses a cylindrical Earth shadow (no penumbra). Satellites
that have just been launched or are manoeuvring can be further off than this.

## Wi-Fi time

`wifi_secrets.h` was copied from project 18, so it uses the same network. To
change it, edit `wifi_secrets.h` (or copy `wifi_secrets.example.h` to start
again), then rebuild and upload. `wifi_secrets.h` is ignored by Git.

At startup the clock turns Wi-Fi on, gets the time from NTP (and Starlink
orbits when due) and turns Wi-Fi off again. It repeats this every 6 hours, and retries after 15 minutes if an
attempt fails. These values, the time zone (UK GMT/BST) and the screen
brightness are in `WatchConfig.h`.

Without Wi-Fi, set the time over USB:

```powershell
.\set-time.ps1 -Port COM9
```

USB time is lost after a reset or power-off.

## What the link block colour means

| Colour | Meaning |
|---|---|
| Ice blue | Synced with NTP in the last 24 hours |
| Orange, blinking | Syncing now |
| Red | Last sync failed, or the last sync was more than 24 hours ago |
| Grey | No Wi-Fi configured |

## Files

| File | What it is |
|---|---|
| `LcarsClock.ino` | Main sketch: time sync, input, screen navigation, display pipeline |
| `InputEvent.h` | The swipe, tap and knob events passed to the main loop |
| `Stopwatch.h` | Stopwatch timing and lap formatting (plain C++, also built on the PC) |
| `Countdown.h` | Countdown timer: setting, start, pause, reset, time up (plain C++, also built on the PC) |
| `KnobBoard.h`, `KnobBoard.cpp` | This board's hardware: display, backlight, touch, knob, haptic motor, pins |
| `KnobPanelInit.c` | Panel start-up commands, from Waveshare's demo |
| `esp_lcd_sh8601.c`, `.h` | Espressif's panel driver (Apache-2.0), from Waveshare's demo |
| `WatchFace.h`, `LcarsStyle.h` | All the screens, their tap areas, and the LCARS design tokens (plain C++, also built on the PC) |
| `SatTrack.h` | Starlink positions: compact elements, the per-satellite records, moving them to the current time, and the view from your location (plain C++) |
| `SatService.h` | The Starlink background task: download, flash cache, SGP4 passes |
| `Orbit.c`, `Orbit.h`, `CatalogCsv.h`, `CelestrakCA.h` | SGP4 wrapper, CelesTrak CSV parser and CelesTrak's root certificate, from projects/17b-starlink-tracker |
| `Facts.h` | The Star Trek facts |
| `SkyView.h` | Sky view geometry: projection, zoom and dragging (plain C++) |
| `SkyPositions.h` | Sun, Moon and planet positions via Astronomy Engine, from project 17, plus the star rotation |
| `SkyStars.h`, `sky_catalogue.py` | The stars, constellation figures and deep-sky objects, and the script that makes the header from the star data (see below) |
| `SkySprites.h`, `images/sky/`, `sky_sprites.py` | The body pictures: the PNGs, the script that draws and converts them, and the generated header |
| `fetch-deps.ps1` | Downloads the pinned Astronomy Engine and SGP4 into `.deps/` (used by the build and the tests) |
| `Chrono.h`, `TinyFont.h` | Calendar maths and the small pixel font, unchanged from project 18 |
| `tests.cpp`, `test.ps1` | PC tests and preview images |

## Differences from project 18

| | Project 18 (1.46B board) | This board |
|---|---|---|
| Screen | 412 × 412, SPD2010 | 360 × 360, SH8601-compatible over QSPI |
| Touch | SPD2010 | CST816 (I2C 0x15, SDA 11, SCL 12) |
| Extra input | — | Knob: GPIO 8 and 7, one short pulse per click (zooms the sky, sets the timer; never changes screens) |
| Screens | Two clock faces | Two clock faces, rotary menu, stopwatch, timer, sky map, Starlink, facts |
| Haptics | — | DRV2605 motor driver (I2C 0x5A): buzzes when the timer ends |
| Power button | PWR held for battery on and off | None (GPIO 7 is the knob here) |
| Sending a frame | Whole frame in one transfer | 15 strips of 24 rows, through a small internal-RAM buffer |

On the board this measures about 22 ms to draw a digital frame, 20 ms for
the menu, 33 ms for an analogue or running stopwatch frame, and 16 ms to send
one. Every screen's background is drawn once at startup, so a slide starts
within about 50 ms and runs at about 60 frames per second. The sky background
is redrawn whenever the view moves. With stars on, a frame takes about 100 ms
for the whole sky while you drag or zoom (about 10 frames per second) and
about 80 ms zoomed in, and 20 ms otherwise. Computing the positions takes
about 50 ms every 5 seconds, on the other processor core.

The display is set up from processor core 0, where the task that sends
frames runs, so the SPI interrupt is on the same core as that task. Set up
from the other core, the SPI driver hung now and then after a few thousand
frames. If the main loop ever stalls for 5 seconds anyway, the watchdog
restarts the board.

## Tests and preview

`test.ps1` compiles `tests.cpp` on the PC with MinGW (default
`C:/msys64/mingw64/bin`). It checks the calendar and stopwatch maths, the sky
projection, zoom and dragging, the Sun's position on a known date, that
taps land on the menu items, buttons and planets drawn there, that the cached drawing
matches the full drawing pixel for pixel on every screen, and that nothing but
the ring is drawn near the edge of the round screen. It also checks the star
positions against Astronomy Engine, the countdown timer, the Starlink
positions against SGP4 (and the CSV parser, the view from the ground and the
Earth's shadow), and that every fact can be drawn and fits the screen. To also save preview
images:

```powershell
.\test.ps1 -PreviewDirectory .test-build
```

This writes `preview-synced.bmp`, `preview-analogue.bmp`,
`preview-waiting.bmp`, `preview-menu.bmp`, `preview-stopwatch.bmp`,
`preview-stopwatch-ready.bmp`, three timer screens (`preview-timer-set.bmp`,
`preview-timer-running.bmp`, `preview-timer-up.bmp`) and seven sky views with
real positions for 26 December 2026 at 21:00 UTC: `preview-sky.bmp` (whole
sky), `preview-sky-zoom.bmp` (60° looking south-south-east: Orion and Taurus),
`preview-sky-nostars.bmp` (the same with STARS off), `preview-sky-moon.bmp`
(5° on the Moon), and zoomed on deep-sky objects with their names:
`preview-sky-orion.bmp` (the Orion Nebula), `preview-sky-andromeda.bmp` (the
Andromeda Galaxy at its true size) and `preview-sky-cygnus.bmp` (Cygnus X-1).
Three Starlink screens use made-up satellites in Starlink-like orbits (not
real data) at 17:00 UTC: `preview-sats.bmp`, `preview-sats-track.bmp`
(tracking one, zoomed to 30°) and `preview-sats-nodata.bmp`. Three facts
screens: `preview-facts.bmp`, `preview-facts-short.bmp` and
`preview-facts-long.bmp`.

## Sources

- [Waveshare ESP32-S3-Knob-Touch-LCD-1.8 wiki](https://www.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8)
  and its demo zip (pins, panel start-up commands, panel driver, knob behaviour).
- [Astronomy Engine](https://github.com/cosinekitty/astronomy) by Don Cross
  (MIT licence), via projects/17-sky-tracker.
- [celestial_data](https://github.com/dieghernan/celestial_data), Copyright (c)
  2023 Olaf Frohn & Diego Hernangómez (BSD 3-Clause licence): the stars, star
  names, constellation lines and deep-sky objects.
- [CelesTrak](https://celestrak.org/) (Dr T.S. Kelso): Starlink orbital
  elements, downloaded by the board; see their
  [usage policy](https://celestrak.org/usage-policy.php).
- [SGP4 C port](https://github.com/aholinch/sgp4) by Aaron Holinch
  (Unlicense), of David Vallado's SGP4, via projects/17b-starlink-tracker.
- Wikipedia articles on each black hole (Sagittarius A*, Messier 87, Cygnus
  X-1, V404 Cygni, Gaia BH1, Gaia BH3, A0620-00): their positions.
- [LCARS (Wikipedia)](https://en.wikipedia.org/wiki/LCARS): background on Michael Okuda's interface design.
