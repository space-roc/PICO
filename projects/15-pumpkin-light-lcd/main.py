# Project 15: Pumpkin light on the Waveshare Pico-LCD-1.8
#
# The LCD sits inside a pumpkin and fills the whole screen with moving coloured
# light: a flickering candle, fire, colour fades and more. Choose the scheme from
# a web page on your phone (the Pico's address is shown at start-up).
#
#   LCD (fits straight onto the Pico, or wire it to the same pins):
#         DIN GP11, CLK GP10, CS GP9, DC GP8, RST GP12, BL GP13, VCC VSYS, GND GND
#
# Upload main.py, web_control.py and wifi_config.py to the Pico.

import random
from math import sin, pi
from framebuf import FrameBuffer, RGB565
from machine import PWM, Pin, SPI
from time import sleep_ms, ticks_diff, ticks_ms

import network
import web_control
import wifi_config

BRIGHTNESS = 100 # Starting brightness, percent
START_SCHEME = "candle"
AUTO_CYCLE = False # True: rotate through the schemes
AUTO_CYCLE_S = 20 # Seconds on each scheme when cycling
FRAME_MS = 20
WIFI_TIMEOUT_MS = 15000
WIFI_RETRY_S = 30 # If Wi-Fi is down, try again this often
IP_SHOW_MS = 6000
WEB_PORT = 80
BRIGHTNESS_STEPS = (5, 10, 25, 50, 75, 100)

WIDTH = 161
HEIGHT = 130


class PicoLCD18(FrameBuffer):
    def __init__(self):
        self.spi = SPI(1, baudrate=40_000_000, polarity=0, phase=0, sck=Pin(10), mosi=Pin(11))
        self.cs = Pin(9, Pin.OUT, value=1)
        self.dc = Pin(8, Pin.OUT, value=1)
        self.reset = Pin(12, Pin.OUT, value=1)
        self.backlight = PWM(Pin(13), freq=1000, duty_u16=0)
        self.buffer = bytearray(WIDTH * HEIGHT * 2)
        super().__init__(self.buffer, WIDTH, HEIGHT, RGB565)
        self._initialize()

    def set_brightness(self, percent):
        self.backlight.duty_u16(int(max(0, min(100, percent)) * 65535 / 100))

    def _command(self, command, data=None):
        self.cs(0)
        self.dc(0)
        self.spi.write(bytes((command,)))
        if data:
            self.dc(1)
            self.spi.write(data)
        self.cs(1)

    def _initialize(self):
        self.reset(1)
        sleep_ms(10)
        self.reset(0)
        sleep_ms(20)
        self.reset(1)
        sleep_ms(120)
        # ST7735S setup values for Waveshare's Pico-LCD-1.8.
        setup = (
            (0x36, b"\x70"),
            (0x3A, b"\x05"),
            (0xB1, b"\x01\x2C\x2D"),
            (0xB2, b"\x01\x2C\x2D"),
            (0xB3, b"\x01\x2C\x2D\x01\x2C\x2D"),
            (0xB4, b"\x07"),
            (0xC0, b"\xA2\x02\x84"),
            (0xC1, b"\xC5"),
            (0xC2, b"\x0A\x00"),
            (0xC3, b"\x8A\x2A"),
            (0xC4, b"\x8A\xEE"),
            (0xC5, b"\x0E"),
            (0xE0, b"\x0F\x1A\x0F\x18\x2F\x28\x20\x22\x1F\x1B\x23\x37\x00\x07\x02\x10"),
            (0xE1, b"\x0F\x1B\x0F\x17\x33\x2C\x29\x2E\x30\x30\x39\x3F\x00\x07\x03\x10"),
            (0xF0, b"\x01"),
            (0xF6, b"\x00"),
        )
        for command, data in setup:
            self._command(command, data)
        self._command(0x11)
        sleep_ms(120)
        self._command(0x29)

    def show(self):
        self._command(0x2A, b"\x00\x01\x00\xF1")
        self._command(0x2B, b"\x00\x01\x00\xF1")
        self._command(0x2C)
        self.cs(0)
        self.dc(1)
        self.spi.write(self.buffer)
        self.cs(1)


def colour(red, green, blue):
    # RGB565, with the bytes swapped for the LCD (FrameBuffer is little-endian).
    value = (int(red) & 0xF8) << 8 | (int(green) & 0xFC) << 3 | int(blue) >> 3
    return ((value & 0xFF) << 8) | (value >> 8)


def blend(stops, position):
    # Colour at position 0..1 along a list of (r, g, b) stops.
    position = max(0.0, min(1.0, position)) * (len(stops) - 1)
    index = min(int(position), len(stops) - 2)
    f = position - index
    a, b = stops[index], stops[index + 1]
    return (a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f, a[2] + (b[2] - a[2]) * f)


def hue(h):
    # Fully saturated colour for h in 0..1.
    h = (h % 1.0) * 6
    x = h % 1.0
    return ((255, 255 * x, 0), (255 * (1 - x), 255, 0), (0, 255, 255 * x),
            (0, 255 * (1 - x), 255), (255 * x, 0, 255), (255, 0, 255 * (1 - x)))[int(h)]


class Flicker:
    # A brightness that jumps to random levels and eases towards them, like a flame.
    def __init__(self, low, high, min_ms, max_ms, dip_chance=0.0):
        self.low, self.high = low, high
        self.min_ms, self.max_ms = min_ms, max_ms
        self.dip_chance = dip_chance
        self.level = self.target = high
        self.next = 0

    def step(self, now):
        if ticks_diff(now, self.next) >= 0:
            self.target = random.uniform(self.low, self.high)
            if random.random() < self.dip_chance:
                self.target = self.low * 0.5
            self.next = now + random.randint(self.min_ms, self.max_ms)
        self.level += (self.target - self.level) * 0.35
        return self.level


CANDLE = ((190, 15, 0), (255, 80, 0), (255, 150, 10), (255, 215, 120))
FIRE = ((120, 0, 0), (230, 30, 0), (255, 100, 0), (255, 190, 20))
SPOOKY = ((120, 0, 200), (40, 0, 120), (20, 220, 40), (0, 120, 20))

candle_flame = Flicker(0.55, 1.0, 40, 130, 0.04)
fire_flame = Flicker(0.35, 1.0, 25, 90, 0.08)
lightning = {"next": 0, "end": 0}


def candle(t):
    # Slowly drifts between red, orange, yellow and white while it flickers.
    drift = 0.5 + 0.28 * sin(t / 7000) + 0.17 * sin(t / 2900)
    level = candle_flame.step(t)
    r, g, b = blend(CANDLE, drift + (level - 0.8) * 0.25)
    return r * level, g * level, b * level


def fire(t):
    drift = 0.45 + 0.3 * sin(t / 3100) + 0.2 * sin(t / 1300)
    level = fire_flame.step(t)
    r, g, b = blend(FIRE, drift + (level - 0.7) * 0.4)
    return r * level, g * level, b * level


def breathe(base):
    def light(t):
        level = 0.15 + 0.85 * (0.5 - 0.5 * sin(t / 1100 * pi / 2))
        return base[0] * level, base[1] * level, base[2] * level
    return light


def solid(base):
    return lambda t: base


def rainbow(t):
    return hue(t / 20000)


def spooky(t):
    # Fades between purple and green.
    return blend(SPOOKY, 0.5 + 0.5 * sin(t / 3500))


def storm(t):
    # Dim purple glow with occasional lightning flashes.
    if ticks_diff(t, lightning["next"]) >= 0:
        lightning["end"] = t + random.choice((60, 90, 140))
        lightning["next"] = t + random.randint(1500, 7000)
    if ticks_diff(t, lightning["end"]) < 0 and (t // 40) % 3 != 2:
        return 255, 255, 255
    return 40, 0, 70


# (name, function(ms) -> (r, g, b), colour for the web button)
SCHEMES = (
    ("Candle", candle, "#f90"),
    ("Fire", fire, "#f40"),
    ("Orange", solid((255, 80, 0)), "#f50"),
    ("Red", solid((255, 0, 0)), "#f00"),
    ("Yellow", solid((255, 190, 0)), "#fb0"),
    ("Green", solid((0, 255, 0)), "#0f0"),
    ("Blue", solid((0, 40, 255)), "#04f"),
    ("Purple", solid((160, 0, 255)), "#a0f"),
    ("White", solid((255, 255, 255)), "#fff"),
    ("Orange pulse", breathe((255, 80, 0)), "#f50"),
    ("Green pulse", breathe((0, 255, 20)), "#0f2"),
    ("Spooky", spooky, "#a0f"),
    ("Rainbow", rainbow, "#f0f"),
    ("Storm", storm, "#ccf"),
)


def connect():
    wlan = network.WLAN(network.STA_IF)
    wlan.active(True)
    try:
        wlan.config(pm=network.WLAN.PM_NONE) # Power saving makes the web page slow
    except (AttributeError, ValueError, OSError):
        pass
    if not wlan.isconnected():
        wlan.connect(wifi_config.SSID, wifi_config.PASSWORD)
        start = ticks_ms()
        while not wlan.isconnected() and ticks_diff(ticks_ms(), start) < WIFI_TIMEOUT_MS:
            sleep_ms(200)
    return wlan.ifconfig()[0] if wlan.isconnected() else None


def show_address(lcd, address):
    lcd.fill(colour(0, 0, 0))
    lcd.text("Web control at:", 8, 40, colour(255, 255, 255))
    lcd.text(address, 8, 60, colour(255, 160, 0))
    lcd.show()
    sleep_ms(IP_SHOW_MS)


def sections(state):
    auto = state["auto"]
    return (
        ("Light", [(name, "/set?scheme={}".format(i), not auto and i == state["scheme"], swatch)
                   for i, (name, _, swatch) in enumerate(SCHEMES)]
         + [("Auto cycle", "/set?auto=1", auto, "#888")]),
        ("Brightness", [("{}%".format(p), "/set?brightness={}".format(p),
                         p == state["brightness"], "#444") for p in BRIGHTNESS_STEPS]),
    )


def handle(params, state, lcd):
    try:
        if "scheme" in params:
            index = int(params["scheme"])
            if 0 <= index < len(SCHEMES):
                state["scheme"] = index
                state["auto"] = False
        if "auto" in params:
            state["auto"] = True
        if "brightness" in params:
            state["brightness"] = max(0, min(100, int(params["brightness"])))
            lcd.set_brightness(state["brightness"])
    except ValueError:
        pass


def main():
    Pin("LED", Pin.OUT).on()
    lcd = PicoLCD18()
    lcd.fill(colour(255, 80, 0))
    lcd.show()
    lcd.set_brightness(BRIGHTNESS)

    names = [scheme[0].lower() for scheme in SCHEMES]
    state = {"scheme": names.index(START_SCHEME) if START_SCHEME in names else 0,
             "auto": AUTO_CYCLE, "brightness": BRIGHTNESS}
    server = None
    next_retry = ticks_ms()
    next_cycle = ticks_ms() + AUTO_CYCLE_S * 1000

    while True:
        now = ticks_ms()
        if server is None and ticks_diff(now, next_retry) >= 0:
            address = connect()
            if address:
                try:
                    server = web_control.start(WEB_PORT)
                    print("Web control at http://{}/".format(address))
                    show_address(lcd, address)
                except OSError as error:
                    print("Web server error:", error)
            else:
                print("Wi-Fi: could not connect")
            if server is None:
                next_retry = ticks_ms() + WIFI_RETRY_S * 1000
            now = ticks_ms()
            next_cycle = now + AUTO_CYCLE_S * 1000
        if server is not None:
            web_control.poll(server, lambda params: handle(params, state, lcd),
                             lambda: sections(state))
        if state["auto"] and ticks_diff(now, next_cycle) >= 0:
            state["scheme"] = (state["scheme"] + 1) % len(SCHEMES)
            next_cycle = now + AUTO_CYCLE_S * 1000

        red, green, blue = SCHEMES[state["scheme"]][1](now)
        lcd.fill(colour(red, green, blue))
        lcd.show()
        sleep_ms(FRAME_MS)


if __name__ == "__main__":
    main()
