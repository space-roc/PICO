# Project 11b: GPS position, speed and bearing on two OLEDs

A variant of [project 11](../11-gps-map/README.md). The Pico reads the
Pico-GPS-L76B module and shows the **position and satellite counts on one OLED
and the speed, bearing and HDOP on the other**, using the same two SSD1306
displays as
[project 5](../05-cat-faces/README.md). It still prints the same lines over USB,
so the live map from project 11 works with it too.

## Hardware

- A Raspberry Pi Pico with the Pico-GPS-L76B plugged on
- Two SSD1306 I2C OLED displays, 128x64 (the same ones as project 5)

### Breadboard setup

With the Pico unplugged from USB, plug the GPS module onto the Pico, matching
the USB logos. Place the Pico across the breadboard's centre trench so its pins
are accessible, then place the two OLEDs in separate rows. Use jumper wires to
connect each OLED to the Pico using the table below. Both displays share power
and ground; connect them to the Pico's 3.3 V output and GND, either directly or
through the breadboard power rails. Check whether the rails are split before
using them, and bridge the halves if needed.

| Part | Pin on the part | Connects to |
|------|-----------------|-------------|
| Both OLEDs | VCC | 3.3 V (physical pin 36) |
| Both OLEDs | GND | GND (for example physical pin 13 or 18) |
| OLED 1 (position) | SDA | **GP8** (physical pin 11) |
| OLED 1 (position) | SCL | **GP9** (physical pin 12) |
| OLED 2 (motion) | SDA | **GP12** (physical pin 16) |
| OLED 2 (motion) | SCL | **GP13** (physical pin 17) |

These are the same pins as project 5. The GPS module itself uses **GP0 and GP1**
(UART0) by default, so GP8/GP9 and GP12/GP13 don't clash with it.

Pins to avoid:

- **GP0, GP1:** the GPS module's serial connection.
- **GP4, GP5:** the GPS module's alternative serial port, if you ever re-solder
  its H1/H2 pads.
- **GP14:** the GPS module's power control, if you ever move its R3 resistor.

OLED 1 uses hardware I2C0 and OLED 2 uses software I2C, because GP8/GP9 and
GP12/GP13 are both I2C0 pin pairs. The displays may share the I2C address
(usually `0x3C`) since they're on separate buses.

## Upload and run

From the repository root in PowerShell:

```powershell
python -m mpremote connect auto fs cp projects\11b-gps-oled\ssd1306.py :ssd1306.py
python -m mpremote connect auto fs cp projects\11b-gps-oled\main.py :main.py
python -m mpremote connect auto reset
```

The program starts after the reset and again at power-up.

For the live map, run project 11's server on the PC, with nothing else using the
Pico's serial port:

```powershell
python projects\11-gps-map\map_server.py
```

## What the displays show

**OLED 1 (position)** shows:

- `Lat` and `Lon` with six decimals and their hemisphere (N/S, E/W)
- `View` and `Lock` on one line: satellites the module can see, and satellites in use
- A status line at the bottom: `Starting...`, `Waiting...`, `Searching...`,
  `Sats seen: 0` (is the antenna facing the sky?), `Fix OK`, or `No GPS data`
  if the module isn't sending anything

**OLED 2 (motion)** shows:

- `SPEED` in large text, in km/h
- `Bearing`: the direction of travel in degrees from true north, with a compass
  point (for example `125 SE`)
- `HDOP`: the position accuracy (lower is better)

The bearing shows `---` when you're moving slower than about 1 km/h, because the
GPS can't tell which way you're heading while stationary. Until there's a fix
the displays say `No fix yet`. The first fix can take 30 seconds or more, and
needs the antenna outdoors or by a window.

## Troubleshooting

- **`No I2C device found on ...`:** check that display's SDA/SCL pins, 3.3 V and
  GND.
- **`ImportError: no module named ssd1306`:** upload `ssd1306.py` using the
  first command above.
- **Both displays work but say `No GPS data`:** check the GPS module is plugged
  on the right way round (USB logos matching).
