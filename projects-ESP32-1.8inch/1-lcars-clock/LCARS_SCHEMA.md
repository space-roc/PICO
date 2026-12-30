# LCARS design schema for the 360 x 360 round display

This is the design system the clock face follows on the Waveshare
ESP32-S3-Knob-Touch-LCD-1.8. It is the project 18 schema (412 x 412) redrawn
for the smaller screen: the colours, fonts and rules are unchanged, and the
sizes and positions are new. The code version is in `LcarsStyle.h` (colours
and sizes) and `WatchFace.h` (shapes and layout). Later LCARS apps for this
board should reuse both files.

LCARS is the computer interface look created by Michael Okuda for *Star Trek:
The Next Generation*. This project is a personal, fan-made interface **in that
style**. It does not copy any studio artwork, logos or ship names.

## 1. Principles

1. **Black background.** Everything sits on pure black (`#000000`).
2. **Flat colour blocks.** No gradients, shadows or outlines. Colour alone
   groups and separates things.
3. **Elbows, bars and pills.** A frame is made of *elbows* (an L-shaped sweep
   with a large rounded outer corner and a small rounded inner corner), straight
   *bars*, and *pills* (bars with fully rounded ends).
4. **Black gaps.** Neighbouring blocks are separated by a 4 px black gap.
5. **Condensed uppercase text.** Labels are uppercase. Text *on* a colour block
   is black, right-aligned, placed near the block's corner.
6. **Numbers as decoration.** Blocks carry short codes. Here each code is real
   data (day of year, time zone, time source, ISO week, year).
7. **Colour means status.** The red family is kept for faults. Orange means
   working or in progress. Ice blue means healthy.

## 2. Palette

Values are commonly used fan approximations of the late-TNG on-screen colours.
`LcarsStyle.h` converts them to RGB565 for the display.

| Token | Hex | Role |
|---|---|---|
| `BLACK` | `#000000` | Background, gaps, text on blocks |
| `ORANGE` | `#FF9900` | Main frame (elbows), large time digits, title |
| `PEACH` | `#FF9966` | Accent blocks, seconds, current second on ring |
| `TAN` | `#FFCC99` | Small information text |
| `LILAC` | `#CC99CC` | Secondary blocks, date |
| `VIOLET` | `#9999FF` | Data blocks, pills |
| `ICE` | `#99CCFF` | Stardate, healthy link status |
| `RED` | `#CC6666` | Faults, stale time, missing time |
| `RING_DIM` | `#2A2A44` | Unlit ring segment |
| `RING_MARK` | `#55446A` | Unlit five-second ring mark |
| `OFFLINE` | `#5A5A6E` | Disabled block (no Wi-Fi configured) |

## 3. Geometry tokens (pixels)

| Token | Value | Use |
|---|---|---|
| `GAP` | 4 | Black space between blocks |
| `BAR` | 21 | Horizontal bar height (also the label text height) |
| `ARM` | 40 | Vertical side-bar width |
| `ELBOW_OUTER` | 40 | Outer corner radius of an elbow |
| `ELBOW_INNER` | 16 | Inner corner radius of an elbow |
| `PILL` | `BAR / 2` | End radius of a pill |
| `RING_IN` / `RING_OUT` | 162 / 175 | Seconds ring band (from the centre; the screen radius is 180) |
| `SAFE_RADIUS` | 156 | All frame and text must stay inside this circle |

Every shape is drawn from a signed-distance function, so curves and edges are
anti-aliased.

## 4. Typography

| Style | Source | Size | Use |
|---|---|---|---|
| Display digits | Stroke font (`strokeChar`) | unit 7, stroke 7 | Hours and minutes |
| Small digits | Stroke font | unit 4, stroke 4.5 | Seconds |
| Label | 5 x 7 pixel font, scale 2 x 3 | 12 px wide, 21 px tall | Title, date, stardate |
| Block code | 5 x 7 pixel font, scale 1 x 2 | 6 px wide, 14 px tall | Black codes on blocks, status line |

The 2 x 3 scale makes the pixel font tall and narrow, close to the condensed
LCARS lettering.

## 5. Round-screen layout

```
                 LOCAL TIME                        y 62  (TAN, small)
      ╭───────────────────╮ ▮▮  CHRONOMETER        y 84-105  top row
      │ 349               ╰─────────────           elbow arm to y 126
      ├─────┤                 HH:MM ss             y 117-173  digits
      │ BST │                                      block A  y 130-174
      ├─────┤             TUE 15 DEC               y 184  (LILAC)
      │ NTP │             STARDATE 26954.7         block B  y 178-222
      │ W51 ╭─────────────                         y 211  (ICE)
      ╰───────────────────╯ ▮▮ (    2026 )         y 247-268  bottom row
             NTP SYNC 14:02                        y 276  status line
   (outer ring: 60 second segments, r 162-175)
```

- **Top elbow:** x 50-150, y 84-126, `ORANGE`. Code: day of year.
- **Top row:** `LILAC` block x 154-166, then title text `CHRONOMETER` in `ORANGE` from x 172.
- **Block A:** x 50-90, y 130-174, `VIOLET`. Code: time zone (`GMT`, `BST`, `UTC`).
- **Block B:** x 50-90, y 178-222. Code: time source (`NTP`, `USB`, `OFF`).
  Its colour shows the link state (see section 6).
- **Bottom elbow:** x 50-150, y 226-268, `ORANGE`. Code: ISO week.
- **Bottom row:** `PEACH` block x 154-184, `VIOLET` pill x 188-262 with the year.
- **Digits:** HH:MM from x 104, 40 px apart with a 16 px gap for the colon;
  seconds at x 282, sharing the HH:MM baseline.
- **Seconds ring:** 60 segments of 6 degrees, 1.6 degree gaps, starting at the
  top and running clockwise. Passed seconds are `ORANGE`, the current second is
  `PEACH`, unlit segments are `RING_DIM` (every fifth one is `RING_MARK`).

## 5b. Analogue face (swipe left or right to switch)

```
                     ( GMT )                       zone pill, y 74-95
            ╭───            12           ───╮      arc band r 134-148
                    TUE 15 DEC                     y 104 (LILAC)
          9              ●                3        hub at the centre
                  STARDATE 26954.7                 y 238 (ICE)
            ╰───     ( NTP )             ───╯      link pill, y 262-283
                          6
   (outer ring: fixed minute track, r 162-175)
```

- **Arc band:** eight curved bars between radius 134 and 148, in pairs per
  quadrant (for example `ORANGE` then `PEACH`), with a 3 degree black gap inside
  each pair. The outer end of each pair is a rounded pill end. The gaps at 12,
  3, 6 and 9 hold the numerals (stroke font, unit 3, centred at radius 141)
  in `ORANGE`.
- **Minute track:** the outer ring stays still. Quarter-hour segments are
  `ORANGE`, other hour segments `LILAC`, minutes `RING_DIM`.
- **Hands:** pill-shaped bars, each with a 3 px black edge so crossing hands
  stay apart. Hour: `ORANGE`, 13 px wide, 78 px long. Minute: `LILAC`, 9 px,
  122 px. Second: `RED`, 4 px, 128 px with a 24 px tail, sweeping smoothly.
- **Hub:** `ORANGE` disc of radius 9 with a black edge and a black centre.
- **Pills:** time zone code on `VIOLET` at the top; time source code at the
  bottom, coloured by link state as block B is on the digital face.
- **Messages:** notices, and orange or red status text, replace the stardate
  line while they are showing.

## 5c. Rotary menu (swipe up from any app)

```
                       CLOCK                       label outside its disc (TAN)
                        ⦿⦿                         app discs r 32, 96 px from the centre
                 ╭──── ⦿⦿⦿⦿ ────╮                  orbit track r 90-94 (RING_MARK)
                 │  ( MAIN MENU ) │                 title pill, y 138-159
                 │      14:27     │                 time y 166 (ORANGE, 2 x 3)
                 │  TAP TO SELECT │                 y 196 (TAN)
             FACTS ⦿⦿        ⦿⦿ STOPWATCH
                 ⦿⦿             ⦿⦿
              STARLINK        TIMER
                        ⦿⦿
                        SKY                        label below (centre y below 170)
   (outer ring: fixed minute track, r 162-175)
```

- **Apps:** six discs of radius 32 spaced evenly round a circle of radius 96,
  starting at the top and going clockwise: clock (`ORANGE`), stopwatch
  (`LILAC`), timer (`PEACH`), sky (`ICE`), Starlink (`VIOLET`), facts (`TAN`). A black gap 4 px wide separates
  each disc from the orbit track. Labels sit on the outer side of their disc:
  above it for discs in the top half, otherwise below.
- **Icons** (black, drawn for radius 44 and scaled to the disc): a clock face
  with hands at 10:10; a stopwatch (body, crown, side button, hand); an
  hourglass with sand in the lower bulb; a crescent moon, a ringed planet and
  two stars; a satellite (body and antenna between two solar panels); an open
  book.
- **Current app:** a `PEACH` outline (radius 35-39) round the app you came
  from. Swiping down returns to it.
- **Tap areas:** radius 42 round each disc centre.
## 5d. Stopwatch

```
                   TIMING                          y 62 (TAN): TIMING, HOLD or READY
      ╭───────────────────╮ ▮▮  STOPWATCH          same frame as the digital face
      │ H00               ╰─────────────           code: hours
      ├─────┤                 MM:SS cc             digits as the clock's HH:MM ss
      │ RUN │                                      block A: state (colour shows it)
      ├─────┤             LAP 03 00:23.33          current lap (LILAC), y 184
      │ L02 │             LAP 02 00:30.12          last lap (ICE), y 211
      │1427 ╭─────────────                         code: time of day
      ╰───────────────────╯ ▮▮ (    LAPS )
            ( STOP )   (  LAP  )                   buttons, y 278-304
   (outer ring: fills with the stopwatch's seconds)
```

- **Block A** shows the state: `RDY` on `VIOLET` (zero), `RUN` on `ICE`
  (running), `HLD` blinking `ORANGE`/`PEACH` (stopped but not reset).
- **Block B** (`LILAC`) shows the number of completed laps.
- **Buttons:** pills 80 × 26 at x 96-176 and 184-264. Left: `START` on `ICE`,
  or `STOP` on `RED` while running. Right: `LAP` on `VIOLET` while running,
  `RESET` on `PEACH` when stopped with a time, or on `OFFLINE` when already
  at zero. The tap areas are larger: everything from y 270 to 330, split at
  x 180.
- **Laps** over an hour show as `LAP 03 1:02:03`.

## 5d-2. Timer

```
                 SET TIMER                         y 62: SET TIMER, COUNTING DOWN, PAUSED (TAN)
      ╭───────────────────╮ ▮▮  TIMER                or TIME UP (RED)
      │ CDT               ╰─────────────           code: countdown
      ├─────┤         00 : 05 : 00                 MID digits (5 / 5.5), top y 122, ORANGE
      │ SET │         HRS   MIN   SEC              field names y 170 (TAN; selected one on an ICE pill)
      ├─────┤      TAP A FIELD THEN TURN KNOB      y 203 (TAN); once started: SET hh:mm:ss (LILAC 2 x 3)
      │ MIN │                                      code: field the knob sets
      │1427 ╭─────────────  ▮▮ ( KNOB )            code: time of day
      ╰───────────────────╯
            ( START )  ( RESET )                   buttons as the stopwatch's
   (outer ring: empties with the time left; flashes RED when the time is up)
```

- **Digits:** pairs at x 104/134, 178/208, 252/282; colons `PEACH` dots at
  x 166 and 240. `ORANGE` normally, `PEACH` when paused, blinking
  `RED`/`ORANGE` when the time is up.
- **Fields:** tap areas x 90-166, 166-240, 240-320, y 108-196 (only while
  stopped). The knob sets the chosen field: hours 0-99, minutes and seconds
  0-59, wrapping round.
- **Block A** shows the state: `SET` on `VIOLET`, `RUN` on `ICE`, `PSE`
  blinking `PEACH`/`ORANGE`, `END` blinking `RED`/`ORANGE`.
- **Buttons:** left `START` (`ICE`; `OFFLINE` at zero), `PAUSE` (`RED`),
  `RESUME` (`ICE`) or `DISMISS` (`RED`); right `RESET` (`PEACH`, or
  `OFFLINE` while setting). When the time is up any tap stops the alarm.

## 5e. Sky

```
                 ( AZ 180 ALT 90 )                 VIOLET pill 118-242 x 38-59
             NE          N          NW             compass: cardinals ORANGE 2 x 2,
                                                   others TAN 1 x 2, on a tick
         E          -  +  -          W             centre cross (PEACH)
                 ◍ JUPITER                         body pictures + names (1 x 2)
             SE          S          SW
          ( FOV 180 )( STARS )( MENU )             pills x 92-150, 154-206, 210-268, y 290-311
   (outer ring: zoom gauge, fills as you zoom in)
```

- **Window:** radius 150, azimuthal equidistant projection (distance from
  the centre is proportional to the angle from the view's centre). Sky
  `#0A0A30`, ground `#1A1208`, horizon `ORANGE` 2 px. Screen-up points to
  the zenith.
- **Grid:** every 15° in `#262652`, 1 px: altitude circles at 15-75°, and
  azimuth lines that stop at 80° up, fading over the last 6°. No grid below
  the horizon.
- **Stars** (STARS on): stars to magnitude 4.5, radius 0.7-2.6 px by
  brightness, coloured from blue-white to orange by B-V colour index.
  Constellation lines `#3A5A86`, 1.3 px, dimmed below the horizon; names in
  `#8070A8`, 1 x 2, for figures above the horizon, where they fit.
- **Star names** (STARS on): `#9FB4D8`, 1 x 2, beside the star, for named
  stars brighter than −2 + 10t magnitudes, where t is the zoom from 0 (whole
  sky) to 1 (5°): none at the whole sky, all by about 20°.
- **Deep-sky objects** (STARS on): drawn if brighter than 5 + 13t
  magnitudes, named if brighter than 1 + 14t; black holes from t = 0.15.
  Galaxy: `LILAC` ellipse, 2:1. Open cluster: `TAN` dotted circle. Globular
  cluster: `#FFB070` circle with a cross. Nebula: `#66CCAA` square.
  Planetary nebula: `#66CCAA` circle with four ticks. Black hole: black disc
  ringed in `ORANGE`, with a `PEACH` accretion disc 2.2 times as wide.
  Markers are at least 3.5-5.5 px in radius, or the object's true size, up
  to 80 px. Names are 80% of the marker colour, dimmed below the horizon.
- **Label order:** star names, then deep-sky names, then constellation
  names. Star and deep-sky names go right of the object, else left, above or
  below (then the same 12 px further out), clear of other labels, the pills,
  the centre cross, bright stars and small markers, with 3 px between
  neighbours. Constellation names only avoid other labels and the pills.
- **Bodies:** 32 × 32 pictures scaled to at least 9-16 px across (the Sun and
  Moon grow to their true half-degree size when zoomed in). Below the
  horizon they are faded halfway into the ground colour. The Moon's unlit
  side is darkened, with the terminator worked out from the Sun-Moon angle.
  Names go to the right of the body, else left, below or above, avoiding
  other names, bodies and the pills; a name with no room is left out.
- **Compass labels** are lifted further from the horizon if a pill or
  another label would cover them (but always drawn clear of the pills).
- **Top pill:** tap (x 110-250, y 26-66) to go back to the whole sky.
- **STARS button:** `ICE` when on, `OFFLINE` when off; tap area x 152-208,
  y 280-336.
- **MENU button:** `LILAC`; tap area x 208-284, y 280-336. Swipes drag the
  sky on this screen, so this is the way back to the menu.
- **Ring:** dark at 180°, filling clockwise from the top as you zoom in
  (logarithmic), `ORANGE` with every fifth segment `PEACH`.
- **Waiting:** "AWAITING" and "TIME SIGNAL" in `RED`, 2 x 3, until positions
  are known.

## 5e-2. Starlink

The sky screen's layout, with its own view and STARS setting (off at first).

- **Satellites:** above the horizon only, discs of radius 1.6 px: `#FFF0B0`
  in sunlight, `#4D6FA8` in the Earth's shadow. Drawn before the bodies, so
  the Sun, Moon and planets stay on top.
- **Count line:** y 252, `TAN` 1 x 2 on a sky-coloured backing:
  `612 UP  241 SUNLIT`. While there is no data (or a problem) it shows the
  catalogue state in `ORANGE` instead: `NO STARLINK DATA YET`,
  `WAITING FOR WIFI`, `DOWNLOADING ORBITS`, `DOWNLOAD FAILED: HTTP 403`,
  `NO NEW DATA - RETRY IN 2H`,
  `NEEDS WIFI FOR DATA`, `ORBITS OUT OF DATE`.
- **Tracking:** the top pill turns `PEACH` with the satellite's name in black
  (`SIGNAL LOST` if it drops out of the data); under it at y 66, `ICE` on a
  backing: `EL 49  715 KM  SUNLIT` (or `IN SHADOW`, `BELOW HORIZON`). A
  `PEACH` ring (radius 5-7) marks it. Body names keep clear of both captions.
- **Tap:** the nearest satellite within 14 px is tracked; otherwise as on the
  sky screen.
- **Ring:** the zoom gauge, as on the sky screen.

## 5e-3. Facts

```
                ( STAR TREK FACTS )                VIOLET pill x 104-256, y 42-63
                 RECORD 12 OF 68                   y 70 (TAN, 1 x 2)
           STAR TREK FIRST AIRED ON NBC            first line ORANGE, the rest PEACH,
          ON 8 SEPTEMBER 1966. THE FIRST           centred, word-wrapped to the circle
                      ...
            ( NEXT )   (  MENU  )                  ORANGE and LILAC pills, as the stopwatch's buttons
```

- **Text:** y 94-268, each line no wider than the circle of radius 150 allows
  at its height, less 8 px each side. The largest lettering that fits: 2 x 3
  (line spacing 27), else 1 x 3 (27), else 1 x 2 (19). Shown in capitals.
- **Buttons:** tap areas as the stopwatch's: NEXT x 80-180, MENU x 180-280,
  y 270-330.
- **Ring:** the seconds, as on the digital clock.
## 5f. Switching screens

A slide moves the current screen out and the next one in. Left and right
swipes switch clock faces, sliding the way the finger moved. Opening the menu
slides it up from the bottom; leaving it slides it away downwards. On the sky screen, zooming and dragging redraw the view in place without a slide. When the timer ends on another screen, the timer screen slides in from the top. The slide
lasts 320 ms with an ease-out curve (fast start, gentle stop) and has no
fades, matching LCARS's flat style. The time shown stays still during the
slide.

## 6. States

| State | Block B | Digits | Ring | Status line |
|---|---|---|---|---|
| No time yet, Wi-Fi trying | `ORANGE`, blinking | `--:--` in `RED` | Scanning sweep | `WIFI TIME SYNC` |
| No time, no Wi-Fi | `OFFLINE` | `--:--` in `RED` | Scanning sweep | `SET TIME VIA USB` |
| Synced in the last 24 hours | `ICE` | `ORANGE` | Seconds | `NTP SYNC HH:MM` |
| Sync failed or older than 24 hours | `RED` | `ORANGE` | Seconds | `NTP SYNC FAILED` (`RED`) |
| Time set over USB | `OFFLINE` or `RED` | `ORANGE` | Seconds | `USB TIME SET` |
| Short message (2.5 s) | unchanged | unchanged | unchanged | Message in `PEACH` |

## 7. Stardate

There is no official way to turn an Earth date into a stardate. This app uses a
simple fan formula in the style of *The Next Generation*, where 1000 units equal
one year:

```
stardate = (year - 2000) * 1000 + 1000 * (day_of_year - 1 + fraction_of_day) / days_in_year
```

So 15 December 2026 at noon is stardate 26954.7. The value is rounded down to
one decimal place.
