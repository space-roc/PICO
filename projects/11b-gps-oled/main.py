# Project 11b: GPS position, speed and bearing on two OLED displays
#
# GPS module (Pico-GPS-L76B): UART0, GP0/GP1, 9600 baud
# OLED 1 (position): SDA -> GP8,  SCL -> GP9   (hardware I2C0)
#   Shows latitude, longitude, satellites in view and locked on.
# OLED 2 (motion):   SDA -> GP12, SCL -> GP13  (software I2C)
#   Shows speed, bearing and HDOP.
#
# The same status lines are still printed over USB, so the live map from
# projects/11-gps-map/map_server.py works with this program too.
# Upload ssd1306.py to the Pico alongside this file.

from framebuf import FrameBuffer, MONO_HLSB
from machine import I2C, Pin, SoftI2C, UART
from time import sleep_ms, ticks_diff, ticks_ms

from ssd1306 import SSD1306_I2C

UART_ID = 0
TX_PIN = 0
RX_PIN = 1
BAUD_RATE = 9600
PRINT_EVERY_MS = 2000
NO_DATA_WARNING_MS = 5000

WIDTH = 128
HEIGHT = 64
BIG_SCALE = 2


def to_degrees(value, hemisphere):
    # NMEA gives ddmm.mmmm (latitude) or dddmm.mmmm (longitude).
    if not value or not hemisphere:
        return None
    dot = value.index(".")
    degrees = int(value[:dot - 2])
    minutes = float(value[dot - 2:])
    result = degrees + minutes / 60
    return -result if hemisphere in ("S", "W") else result


def checksum_ok(line):
    if not line.startswith("$") or "*" not in line:
        return False
    body, _, given = line[1:].partition("*")
    calculated = 0
    for character in body:
        calculated ^= ord(character)
    return given[:2].upper() == "{:02X}".format(calculated)


def parse_gga(line):
    # $GNGGA,time,lat,N/S,lon,E/W,quality,satellites,hdop,...
    fields = line.split(",")
    if len(fields) < 8 or not fields[6] or int(fields[6]) == 0:
        return None
    latitude = to_degrees(fields[2], fields[3])
    longitude = to_degrees(fields[4], fields[5])
    if latitude is None or longitude is None:
        return None
    hdop = float(fields[8]) if len(fields) > 8 and fields[8] else None
    return latitude, longitude, int(fields[7] or 0), hdop


def find_display(i2c, name):
    devices = i2c.scan()
    if not devices:
        raise RuntimeError("No I2C device found on " + name + ": check its wiring")
    address = 0x3C if 0x3C in devices else devices[0]
    print(name, "found I2C device at", hex(address))
    return SSD1306_I2C(WIDTH, HEIGHT, i2c, address)


_glyph = FrameBuffer(bytearray(8), 8, 8, MONO_HLSB)


def draw_big_text(oled, text, x, y, scale):
    # The built-in font is 8x8 pixels, so enlarge each character by drawing
    # every lit pixel as a scale x scale block.
    for index, character in enumerate(text):
        _glyph.fill(0)
        _glyph.text(character, 0, 0, 1)
        for py in range(8):
            for px in range(8):
                if _glyph.pixel(px, py):
                    oled.fill_rect(x + (index * 8 + px) * scale, y + py * scale,
                                   scale, scale, 1)


def parse_rmc(fields):
    # $GNRMC,time,status,lat,N/S,lon,E/W,speed(knots),course,date,...
    # Returns (speed km/h, course in degrees or None), or None without a fix.
    if len(fields) < 9 or fields[2] != "A" or not fields[7]:
        return None
    speed = float(fields[7]) * 1.852
    course = float(fields[8]) if fields[8] else None
    return speed, course


COMPASS = ("N", "NE", "E", "SE", "S", "SW", "W", "NW")
# Below this speed the GPS can't tell which way you're heading.
MIN_SPEED_FOR_BEARING = 1.0


def show_position(oled, position, view, locked, status):
    oled.fill(0)
    oled.text("POSITION", 0, 0)
    if position is None:
        oled.text("No fix yet", 0, 20)
    else:
        latitude, longitude = position[0], position[1]
        oled.text("Lat {:.6f}{}".format(abs(latitude), "N" if latitude >= 0 else "S"),
                  0, 20)
        oled.text("Lon {:.6f}{}".format(abs(longitude), "E" if longitude >= 0 else "W"),
                  0, 32)
    oled.text("View {} Lock {}".format("-" if view is None else view,
                                       "-" if locked is None else locked), 0, 44)
    oled.text(status, 0, 56)
    oled.show()


def show_motion(oled, motion, hdop):
    oled.fill(0)
    oled.text("SPEED", 0, 0)
    if motion is None:
        oled.text("No fix yet", 0, 20)
        oled.text("Bearing ---", 0, 40)
    else:
        speed, course = motion
        if speed < MIN_SPEED_FOR_BEARING:
            speed = 0.0
        draw_big_text(oled, "{:.1f}".format(speed), 0, 18, BIG_SCALE)
        oled.text("km/h", 88, 26)
        if course is None or speed == 0.0:
            oled.text("Bearing ---", 0, 40)
        else:
            oled.text("Bearing {:.0f} {}".format(
                course, COMPASS[int((course + 22.5) // 45) % 8]), 0, 40)
    oled.text("HDOP: {}".format("n/a" if hdop is None else "{:.1f}".format(hdop)),
              0, 54)
    oled.show()


def refresh(position, motion, view, locked, status):
    hdop = position[3] if position else None
    show_position(oled_pos, position, view, locked, status)
    show_motion(oled_motion, motion, hdop)


i2c1 = I2C(0, sda=Pin(8), scl=Pin(9), freq=400000)
i2c2 = SoftI2C(sda=Pin(12), scl=Pin(13), freq=400000)
oled_pos = find_display(i2c1, "position display (GP8/GP9)")
oled_motion = find_display(i2c2, "speed display (GP12/GP13)")

uart = UART(UART_ID, baudrate=BAUD_RATE, tx=Pin(TX_PIN), rx=Pin(RX_PIN))
print("Starting. Put the antenna by a window or outdoors.")
refresh(None, None, None, None, "Starting...")

buffer = b""
position = None
motion = None
satellites_used = None
in_view = {} # Satellites in view, per constellation (GPS, BeiDou, ...)
sentences_seen = 0
last_data = ticks_ms()
last_print = ticks_ms()

while True:
    chunk = uart.read()
    if chunk:
        last_data = ticks_ms()
        buffer += chunk
        # Keep only the unfinished last line in the buffer.
        *lines, buffer = buffer.split(b"\n")
        for raw in lines:
            try:
                line = raw.decode().strip()
            except UnicodeError:
                continue
            if not checksum_ok(line):
                continue
            sentences_seen += 1
            fields = line.partition("*")[0].split(",")
            if line[3:6] == "GGA":
                position = parse_gga(",".join(fields))
                if len(fields) > 7 and fields[7]:
                    satellites_used = int(fields[7])
            elif line[3:6] == "RMC":
                motion = parse_rmc(fields)
            elif line[3:6] == "GSV" and len(fields) > 3 and fields[3]:
                in_view[line[1:3]] = int(fields[3])
        if len(buffer) > 200:
            buffer = b""

    now = ticks_ms()
    if ticks_diff(now, last_print) >= PRINT_EVERY_MS:
        last_print = now
        if ticks_diff(now, last_data) > NO_DATA_WARNING_MS:
            message = "No data from the module. Check it is plugged on the right way round."
            footer = "No GPS data"
            print(message)
        elif position:
            latitude, longitude, used, hdop = position
            hdop_text = "n/a" if hdop is None else "{:.1f}".format(hdop)
            print("Position found! Latitude: {:.6f}  Longitude: {:.6f}  "
                  "(using {} satellites, HDOP {})".format(
                      latitude, longitude, used, hdop_text))
            footer = "Fix OK"
        elif sentences_seen == 0 or satellites_used is None:
            print("Module is talking, waiting for its first status report...")
            footer = "Waiting..."
        elif sum(in_view.values()) == 0:
            print("Searching for satellites... none seen yet. "
                  "Is the antenna facing the sky?")
            footer = "Sats seen: 0"
        else:
            print("Searching for a fix... {} satellites in view, "
                  "{} locked on (need at least 4)".format(
                      sum(in_view.values()), satellites_used))
            footer = "Searching..."
        refresh(position, motion, sum(in_view.values()) if in_view else None,
                satellites_used, footer)
    sleep_ms(50)
