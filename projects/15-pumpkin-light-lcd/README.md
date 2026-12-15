# Project 15: Pumpkin Light on the Pico-LCD-1.8

The Waveshare Pico-LCD-1.8 sits inside a carved pumpkin and fills its whole screen with coloured light. Pick the light from a web page on your phone.

## Hardware

- Raspberry Pi Pico 2 W (or Pico W)
- Waveshare Pico-LCD-1.8, fitted straight onto the Pico (pins: DIN GP11, CLK GP10, CS GP9, DC GP8, RST GP12, BL GP13)

## Upload

Copy `wifi_config_example.py` to `wifi_config.py` and enter your 2.4 GHz Wi-Fi name and password (git ignores it). Then:

```powershell
python -m mpremote connect auto fs cp projects\15-pumpkin-light-lcd\web_control.py :web_control.py
python -m mpremote connect auto fs cp projects\15-pumpkin-light-lcd\wifi_config.py :wifi_config.py
python -m mpremote connect auto fs cp projects\15-pumpkin-light-lcd\main.py :main.py + reset
```

The Pico needs the Pico 2 W MicroPython firmware.

## Using it

The screen starts orange, joins Wi-Fi, and shows its web address for six seconds (it is also printed in the REPL). Open `http://<that address>/` on a device on the same network. There is no password, so anyone on your network can use the page.

| Light | What it does |
|-------|--------------|
| Candle | Slowly drifts between red, orange, yellow and warm white while flickering |
| Fire | Faster, fiercer red/orange/yellow flames |
| Orange, Red, Yellow, Green, Blue, Purple, White | Steady colour |
| Orange pulse, Green pulse | Slowly breathes brighter and dimmer |
| Spooky | Fades between purple and green |
| Rainbow | Slow colour cycle |
| Storm | Dim purple with occasional lightning |
| Auto cycle | Rotates through all of them |

Brightness (5-100%) changes the backlight. If the Pico can't join Wi-Fi it carries on with the default light and retries every 30 seconds.

## Settings

At the top of `main.py`: `START_SCHEME`, `BRIGHTNESS`, `AUTO_CYCLE`, `AUTO_CYCLE_S`, `FRAME_MS`. Add your own light by writing a function that takes the time in ms and returns `(r, g, b)`, then adding it to `SCHEMES`.
