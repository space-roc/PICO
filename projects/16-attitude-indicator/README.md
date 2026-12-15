# Project 16: ESP32-S3 attitude indicator

An Arduino C++ sketch for the **Waveshare ESP32-S3-Touch-LCD-1.46B**,
using its built-in QMI8658 accelerometer/gyroscope and 412 x 412 SPD2010
round display. No additional wiring, Wi-Fi, or external libraries are required.
The build downloads the official display sources. This is not a MicroPython script.

The display has blue sky, brown ground, a white horizon, a yellow fixed aircraft,
pitch ladder marks every 10 degrees (up to +/-30), and bank ticks at
0, +/-10, +/-20, +/-30, +/-45 and +/-60 degrees. It targets 25 display frames
per second; actual speed depends on rendering and transfer time.

## Build and upload

Use Arduino CLI with Espressif's `esp32:esp32` core **3.1.1**, as in project 13.
If needed, install the core with:

```powershell
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32@3.1.1 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
```

From this project's folder:

```powershell
# Compile only
.\build.ps1

# Compile and upload; replace COM5 with this board's actual port
.\build.ps1 -Port COM5 -Upload
```

The upload helper uses Arduino's bundled esptool, which verifies the ESP32-S3
chip during upload; a separate Python/esptool installation is not needed.
Close other serial monitors before uploading. The helper selects 16 MB flash,
octal PSRAM and USB CDC. Uploading replaces the program currently on the board.
The sketch and header are staged with the vendor files in a temporary sketch
directory; use the helper rather than opening the `.ino` alone in Arduino IDE.

## Use

1. Support the screen upright, facing you, in the position you want to call level.
2. Power on and keep it still. A yellow X indicates calibration. About two
   seconds of stable samples are required; movement restarts the sample window.
3. The horizon appears after calibration. Tilt gently to check pitch and roll.
4. Press and release **BOOT** while stationary to set the current position as
   level. Do not hold BOOT during reset, which enters the bootloader.
5. To recalibrate gyro bias, send lowercase `c` in a serial monitor at 115200
   baud and keep still again. A red X means calibration or sensor failure;
   check the serial message. If the sensor is missing at boot, reset to retry.

Calibration is held in RAM and repeats after every restart. No flash writes
are needed. Touch input is not used.

### Battery power

The sketch asserts GPIO7 (battery power hold) immediately at startup, so
removing USB should leave it running from a charged battery connected to the
main battery socket. From off, hold PWR until the board starts, then release.
To turn off on battery, hold PWR for two seconds and release. The initial
startup press is ignored until PWR has first been released. Power-button
handling runs separately so it also works during calibration or sensor faults.

USB continues to power the board even after the battery hold is switched off.
Reset to re-enable the hold if you long-pressed PWR while USB was connected.
For a full battery-powered restart, turn off with PWR, release it, then press
again. Briefly pressing BOOT only resets the displayed level.

## Orientation and first hardware check

The level reference is established from gravity, with sensor +Z projected onto
the horizontal plane as the nominal forward direction. This suits an upright
display. If started face-up, the code uses sensor +X as a fallback. Physical
sensor orientation relative to the screen still needs verification on the board.
In `AttitudeFilter.h`, change `Vec3 normal{0,0,1}` to `{0,0,-1}` if both pitch
and bank directions are reversed. Keep the screen upright when setting level.

At level the horizon should cross the aircraft. Nose-up motion should move the
horizon down. Right bank should tilt the horizon up on the right. Check each
motion separately, then combine them. Return to level and check for drift.
The pitch scale is 3 pixels/degree; pitch is limited mathematically to +/-90
degrees and bank becomes ambiguous at vertical pitch. This is not an aerobatic
full-attitude solution.

## Implementation and limits

`AttitudeFilter.h` tracks a unit vertical vector using all three gyro axes and
slow accelerometer correction. This avoids independently integrating roll and
pitch. Accelerometer correction is ignored outside 0.85-1.15 g. That check cannot
distinguish gravity from all sustained accelerations, so this is an educational
desk/demo instrument, **not an instrument to use for actual flight**. No heading,
airspeed or altitude is measured.

Sensor setup uses I2C SDA GPIO11 / SCL GPIO10, address 0x6B (0x6A fallback),
+/-4 g and +/-512 degrees/second at 250 Hz. Reads check identity, data-ready
status, I2C errors and byte count. A gap over 200 ms blanks the attitude with
a red X instead of leaving a frozen horizon visible.

The build pins Waveshare sources to commit
`fda89ff2ff32eb1bce561901225c6a36fa684237`. It adds a display-transfer completion
callback and removes the vendor startup test so the framebuffer is not changed
while DMA is sending it. Each frame is fully repainted because the vendor
driver swaps the framebuffer's RGB565 byte order in place.

Hardware validation is still required: compilation does not verify display
orientation, sensor axis signs, calibration stability or achievable frame rate.

## References

- [Waveshare board specifications and pinout](https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.46)
- [Pinned official Arduino driver sources](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.46/tree/fda89ff2ff32eb1bce561901225c6a36fa684237/example/Arduino-3.1.1/examples/LVGL_Arduino)
- [Attitude indicator appearance and operation](https://en.wikipedia.org/wiki/Attitude_indicator)

This is project 16; project 15 remains the pumpkin light project.

## If the upload appears stuck

The helper prints each driver download, compiler commands and upload progress.
A full compile can take several minutes before any upload starts. Downloads
have timeouts and limited retries. The folder name does not affect compilation.

If it stops at `Connecting...`, close serial monitors, hold BOOT while resetting
or reconnecting the board, then release BOOT. Check the COM port again because
Windows may assign a different port in download mode. Run the upload command
with that port. If it still fails, retain the last error lines for diagnosis.
