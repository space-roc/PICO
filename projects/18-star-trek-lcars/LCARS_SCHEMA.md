# LCARS design schema for the 412 x 412 round display

This is the design system the watch face follows. The code version is in
`LcarsStyle.h` (colours and sizes) and `WatchFace.h` (shapes and layout).
Later LCARS apps for this board should reuse both files.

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
| `ARM` | 44 | Vertical side-bar width |
| `ELBOW_OUTER` | 44 | Outer corner radius of an elbow |
| `ELBOW_INNER` | 18 | Inner corner radius of an elbow |
| `PILL` | `BAR / 2` | End radius of a pill |
| `RING_IN` / `RING_OUT` | 186 / 200 | Seconds ring band (from the centre) |
| `SAFE_RADIUS` | 180 | All frame and text must stay inside this circle |

Every shape is drawn from a signed-distance function, so curves and edges are
anti-aliased.

## 4. Typography

| Style | Source | Size | Use |
|---|---|---|---|
| Display digits | Stroke font (`strokeChar`) | unit 8, stroke 8 | Hours and minutes |
| Small digits | Stroke font | unit 4, stroke 4.5 | Seconds |
| Label | 5 x 7 pixel font, scale 2 x 3 | 12 px wide, 21 px tall | Title, date, stardate |
| Block code | 5 x 7 pixel font, scale 1 x 2 | 6 px wide, 14 px tall | Black codes on blocks, status line |

The 2 x 3 scale makes the pixel font tall and narrow, close to the condensed
LCARS lettering.

## 5. Round-screen layout

```
                 LOCAL TIME                        y 78  (TAN, small)
      ╭───────────────────╮ ▮▮  CHRONOMETER        y 100-121  top row
      │ 349               ╰─────────────           elbow arm to y 150
      ├─────┤                 HH:MM ss             y 132-204  digits
      │ BST │                                      block A  y 154-204
      ├─────┤             TUE 15 DEC               y 220  (LILAC)
      │ NTP │             STARDATE 26954.7         block B  y 208-258
      │ W51 ╭─────────────                         y 250  (ICE)
      ╰───────────────────╯ ▮▮ (    2026 )         y 291-312  bottom row
             NTP SYNC 14:02                        y 322  status line
   (outer ring: 60 second segments, r 186-200)
```

- **Top elbow:** x 56-176, y 100-150, `ORANGE`. Code: day of year.
- **Top row:** `LILAC` block x 180-204, then title text `CHRONOMETER` in `ORANGE`.
- **Block A:** x 56-100, y 154-204, `VIOLET`. Code: time zone (`GMT`, `BST`, `UTC`).
- **Block B:** x 56-100, y 208-258. Code: time source (`NTP`, `USB`, `OFF`).
  Its colour shows the link state (see section 6).
- **Bottom elbow:** x 56-176, y 262-312, `ORANGE`. Code: ISO week.
- **Bottom row:** `PEACH` block x 180-214, `VIOLET` pill x 218-300 with the year.
- **Seconds ring:** 60 segments of 6 degrees, 1.6 degree gaps, starting at the
  top and running clockwise. Passed seconds are `ORANGE`, the current second is
  `PEACH`, unlit segments are `RING_DIM` (every fifth one is `RING_MARK`).

## 5b. Analogue face (swipe to switch)

```
                     ( GMT )                       zone pill, y 86-107
            ╭───            12           ───╮      arc band r 156-172
                    TUE 15 DEC                     y 122 (LILAC)
          9              ●                3        hub at the centre
                  STARDATE 26954.7                 y 270 (ICE)
            ╰───     ( NTP )             ───╯      link pill, y 305-326
                          6
   (outer ring: fixed minute track, r 186-200)
```

- **Arc band:** eight curved bars between radius 156 and 172, in pairs per
  quadrant (for example `ORANGE` then `PEACH`), with a 3 degree black gap inside
  each pair. The outer end of each pair is a rounded pill end. The gaps at 12,
  3, 6 and 9 hold the numerals (stroke font, unit 3) in `ORANGE`.
- **Minute track:** the outer ring stays still. Quarter-hour segments are
  `ORANGE`, other hour segments `LILAC`, minutes `RING_DIM`.
- **Hands:** pill-shaped bars, each with a 3 px black edge so crossing hands
  stay apart. Hour: `ORANGE`, 14 px wide, 92 px long. Minute: `LILAC`, 10 px,
  142 px. Second: `RED`, 4 px, 150 px with a 28 px tail, sweeping smoothly.
- **Hub:** `ORANGE` disc of radius 10 with a black edge and a black centre.
- **Pills:** time zone code on `VIOLET` at the top; time source code at the
  bottom, coloured by link state as block B is on the digital face.
- **Messages:** notices, and orange or red status text, replace the stardate
  line while they are showing.

## 5c. Switching faces

A swipe slides the current face out and the other face in, both moving the way
the finger moved (left, right, up or down). The slide lasts 320 ms with an
ease-out curve (fast start, gentle stop) and has no fades, matching LCARS's
flat style. The time shown stays still during the slide.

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
