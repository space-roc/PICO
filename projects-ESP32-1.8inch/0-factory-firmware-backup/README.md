# 0 - Factory firmware backup

Full flash backups of the firmware Waveshare shipped on the
**ESP32-S3-Knob-Touch-LCD-1.8**, taken before any of my own code was flashed.

The board has **two chips**. The single USB-C port connects to one or the other
depending on which way round the plug is inserted. Flip the plug 180° to switch.

## Backups

| File | Chip | Flash | Firmware | Status |
|---|---|---|---|---|
| `esp32-u4wdh_factory_TAIJI_KNOB_32_4MB.bin` | ESP32-U4WDH (second chip, shows as **USB-SERIAL CH340**) | 4 MB | `TAIJI_KNOB_32`, ESP-IDF v5.4, built 18 Apr 2025 | Backed up 26 Dec 2026, verified against chip |
| `esp32-s3r8_factory_arduino_16MB.bin` | ESP32-S3R8 (main chip, drives the screen; shows as **USB Serial Device**, USB ID 303A:1001) | 16 MB | Arduino sketch (Arduino core built on ESP-IDF v5.1.4), built 22 Oct 2024 | Backed up 26 Dec 2026, verified against chip |

SHA-256:
- ESP32: `34F278A94B64303AD979F547D1B31831B991A7D53AE93C90D2EFD2624A64A697`
- ESP32-S3: `88309A85FFFB1E6E6F68A3C857A4828CD4F198091DEC817C379694A6DE60AF0A`

### What's on the ESP32-S3R8

ESP32-S3 (QFN56) rev v0.2, 8 MB embedded PSRAM, 16 MB flash. It uses the
standard Arduino 16 MB partition layout:

| Name | Offset | Size | Contents |
|---|---|---|---|
| nvs | 0x9000 | 20 KB | settings |
| otadata | 0xE000 | 8 KB | which app slot to boot |
| app0 | 0x10000 | 3 MB | the factory demo |
| app1 | 0x310000 | 3 MB | empty |
| spiffs | 0x610000 | ~9.9 MB | file storage |
| coredump | 0xFF0000 | 64 KB | crash dumps |

### What's on the ESP32-U4WDH

Partition table:

| Name | Offset | Size |
|---|---|---|
| nvs | 0x9000 | 24 KB |
| phy_init | 0xF000 | 4 KB |
| factory (app) | 0x10000 | 1600 KB |
| storage | 0x1A0000 | 1408 KB |

At boot it enables Bluetooth audio (A2DP with AVRC media controls) and BLE
advertising. This looks like the Bluetooth audio side of the factory demo.

## How to restore

Each file is a complete image of the flash starting at address 0, so restore it
by writing it back to address 0.

1. Plug in so the right chip appears. The ESP32 shows as `USB-SERIAL CH340 (COMx)`,
   and the ESP32-S3 as `USB Serial Device (COMx)`. Flip the plug to switch.
   Check with `Get-PnpDevice -PresentOnly -Class Ports` or `mpremote devs`.
2. Write the image back (change `COM8` to your port):

   ```powershell
   python -m esptool --port COM8 --baud 921600 write-flash 0 esp32-u4wdh_factory_TAIJI_KNOB_32_4MB.bin
   ```

   For the S3 (was COM9):

   ```powershell
   python -m esptool --port COM9 write-flash 0 esp32-s3r8_factory_arduino_16MB.bin
   ```

3. Optional: check that it matches:

   ```powershell
   python -m esptool --port COM8 verify-flash 0 esp32-u4wdh_factory_TAIJI_KNOB_32_4MB.bin
   python -m esptool --port COM9 verify-flash 0 esp32-s3r8_factory_arduino_16MB.bin
   ```

If the chip won't connect, hold **BOOT** while plugging in to force download mode.

## How these were made

```powershell
python -m esptool --port COM8 --baud 921600 read-flash 0 ALL <file>.bin
python -m esptool --port COM8 verify-flash 0 <file>.bin
```
