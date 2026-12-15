# Project 14b: Pumpkin Eyes That Jiggle When Shaken

[Project 14](../14-pumpkin-eyes-lcd/README.md) (expressions, blinking, sleeping and the Wi-Fi clock) plus an accelerometer. Shake the pumpkin hard enough and the eyes jiggle around, each one independently. When the shaking stops they calm down over a second or so and carry on as normal. Shaking also wakes a sleeping pumpkin.

## Hardware

- Everything from project 14 (Pico 2 W, Waveshare 0.71" Dual Eye LCD)
- [DFRobot Gravity expansion board for Raspberry Pi Pico](https://thepihut.com/products/gravity-expansion-board-for-raspberry-pi-pico)
- [DFRobot Gravity I2C accelerometer](https://wiki.dfrobot.com/sen0412/) (SEN0412). The one I tested reports chip ID `0x44`, a LIS2DW12, so `accel.py` is written for that chip. If yours reports `0x32` it is an H3LIS200DL and needs a different driver.

## Wiring

The Gravity board's I2C1 connector uses GP26/GP27, so the LCD uses the free pins GP2, GP3 and GP12 to GP22 (a layout chosen to keep clear of the board's other connectors):

| LCD pin | Pico pin |
|---------|----------|
| VCC | 3V3 |
| GND | GND |
| DIN | GP3 |
| CLK | GP2 |
| DC | GP12 |
| CS1 | GP13 |
| CS2 | GP14 |
| RST1 | GP15 |
| RST2 | GP20 |
| BL1 | GP21 |
| BL2 | GP22 |

Plug the accelerometer into the board's **I2C1** connector. Nothing else is needed.

## Upload

Set up `wifi_config.py` as in project 14 (copy `wifi_config_example.py`), then:

```powershell
python -m mpremote connect auto fs cp projects\14b-pumpkin-eyes-shake\gc9d01.py :gc9d01.py
python -m mpremote connect auto fs cp projects\14b-pumpkin-eyes-shake\accel.py :accel.py
python -m mpremote connect auto fs cp projects\14b-pumpkin-eyes-shake\wifi_time.py :wifi_time.py
python -m mpremote connect auto fs cp projects\14b-pumpkin-eyes-shake\wifi_config.py :wifi_config.py
python -m mpremote connect auto fs cp projects\14b-pumpkin-eyes-shake\main.py :main.py + reset
```

## Settings

The display and clock settings are the same as project 14. New ones at the top of `main.py`:

| Setting | Meaning |
|---------|---------|
| `SHAKE_THRESHOLD_G` | How hard you must shake, in g. Still is about 0, a gentle wave 0.3 to 0.5, a real shake 1 or more. Default `0.8` |
| `SHAKE_HOLD_MS` | Keep jiggling this long after the last strong shake |
| `RECOVER_MS` | How long the jiggle takes to fade away afterwards |
| `JIGGLE` | Overall jiggle strength (try `0.5` to `1.5`) |
| `JIGGLE_AMOUNTS` | How far each setting (look direction, cross-eye, pupil, lid, brow) swings |
| `ACCEL_ADDRESS` | `0x19` by default, or `0x18` if you flip the sensor's address switch |
| `SDA_PIN`, `SCL_PIN` | Gravity I2C1: SDA GP26, SCL GP27 (read with software I2C, as the hardware I2C gave I/O errors with this sensor) |

## How it works

- `accel.py` reads the LIS2DW12 at 100 Hz with a range of +/-8 g.
- Each frame the program compares the reading with a slowly-following estimate of gravity. The difference is the shake strength, so slowly tilting the pumpkin doesn't count.
- A shake above the threshold sets the shake level to 1. After `SHAKE_HOLD_MS` of calm it falls to 0 over `RECOVER_MS`.
- Each eye gives every setting its own random wobble, scaled by the shake level.

## Troubleshooting

- **"Accelerometer not found":** the eyes carry on without shaking. Run `python -m mpremote run projects\14b-pumpkin-eyes-shake\main.py` to see the message. Check the cable and try `ACCEL_ADDRESS = 0x18`. `python -m mpremote exec "import machine; print(machine.SoftI2C(sda=machine.Pin(26), scl=machine.Pin(27)).scan())"` lists the addresses it can see (expect `[25]` or `[24]`).
- **Jiggles too easily or not enough:** change `SHAKE_THRESHOLD_G`.
- **Recovers too quickly or slowly:** change `RECOVER_MS`.
- For display and Wi-Fi problems see project 14.
