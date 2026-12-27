"""Pictures of the Sun, Moon and planets for the sky screen.

  python sky_sprites.py draw     Draw the nine 32 x 32 PNGs into images/sky/
                                 (overwrites them).
  python sky_sprites.py header   Convert images/sky/*.png into SkySprites.h.

To use your own pictures, replace any PNG in images/sky/ (any size: it is
scaled to 32 x 32; transparency is kept) and run the header step, then
rebuild. Needs Pillow and numpy (pip install pillow numpy).
"""
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
IMAGE_DIR = HERE / "images" / "sky"
HEADER = HERE / "SkySprites.h"
SIZE = 32
SS = 8  # Supersampling factor for drawing.
NAMES = ["sun", "moon", "mercury", "venus", "mars", "jupiter", "saturn", "uranus", "neptune"]


N = SIZE * SS  # Drawing size before scaling down.


# ---- Rendering ---------------------------------------------------------------
# Each body is a sphere drawn N x N pixels and scaled down to 32 x 32. For
# every pixel on the disc the script finds the point on the sphere, its
# latitude and longitude, asks the body's texture for a colour there, and
# lights it (limb darkening and a soft light from the upper left). Textures
# come from smooth 3-D noise on the sphere, so there is no seam. All of it is
# original artwork made in code, loosely after how each body looks in a
# telescope or spacecraft photo.

def noise3(x, y, z, seed):
    """Smooth value noise in 3-D, about 0..1, one feature per unit."""
    rng = np.random.default_rng(seed)
    table = rng.random(256)
    perm = rng.permutation(256)
    xi, yi, zi = np.floor(x).astype(int), np.floor(y).astype(int), np.floor(z).astype(int)
    fx, fy, fz = x - xi, y - yi, z - zi
    fx, fy, fz = [f * f * (3 - 2 * f) for f in (fx, fy, fz)]

    def h(i, j, k):
        return table[perm[(perm[(perm[i & 255] + j) & 255] + k) & 255]]

    def lerp(a, b, t):
        return a + (b - a) * t

    x0 = lerp(h(xi, yi, zi), h(xi + 1, yi, zi), fx)
    x1 = lerp(h(xi, yi + 1, zi), h(xi + 1, yi + 1, zi), fx)
    x2 = lerp(h(xi, yi, zi + 1), h(xi + 1, yi, zi + 1), fx)
    x3 = lerp(h(xi, yi + 1, zi + 1), h(xi + 1, yi + 1, zi + 1), fx)
    return lerp(lerp(x0, x1, fy), lerp(x2, x3, fy), fz)


def fbm(p, freq, seed, octaves=5, gain=0.5, stretch=(1, 1, 1)):
    """Fractal noise at point p (three arrays), about 0..1."""
    x, y, z = (p[i] * stretch[i] for i in range(3))
    total, amp, norm = 0.0, 1.0, 0.0
    for o in range(octaves):
        f = freq * 2 ** o
        total = total + amp * noise3(x * f + 17.3 * o, y * f + 5.1 * o, z * f + 9.7 * o, seed + o)
        norm += amp
        amp *= gain
    return total / norm


def smooth(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    """Blend colours a and b (RGB tuples 0..255 or arrays) by t (array)."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    t = np.asarray(t, float)[..., None]
    return a * (1 - t) + b * t


def sphere_points(radius, flatten=1.0, tilt=0.0, spin=0.0, incline=0.0, centre=16.0):
    """Disc mask and, for each pixel, the point on the sphere.

    Returns inside, (dx, dy, dz) screen normal (x right, y up, z out of the
    screen), body coordinates p = (px, py, pz) with pz along the north pole,
    and latitude and longitude in degrees (longitude 0 facing us, east to
    the right). tilt turns the pole clockwise on screen and incline tips it
    towards us, in degrees; flatten
    squashes the poles (Jupiter and Saturn are visibly oblate).
    """
    c = (np.arange(N) + 0.5) / SS
    X, Y = np.meshgrid(c, c)
    sx, sy = (X - centre) / radius, (centre - Y) / radius  # y up.
    t = math.radians(tilt)
    u = sx * math.cos(t) - sy * math.sin(t)                 # Across, in the body's frame.
    v = (sx * math.sin(t) + sy * math.cos(t)) / flatten     # Along the pole.
    d2 = u * u + v * v
    inside = d2 < 1
    w = np.sqrt(np.clip(1 - d2, 0, 1))                      # Towards us.
    i = math.radians(incline)
    up = v * math.cos(i) + w * math.sin(i)                  # Along the pole, tipped towards us.
    out = -v * math.sin(i) + w * math.cos(i)
    lon = np.arctan2(u, out) + math.radians(spin)
    lat = np.arcsin(np.clip(up, -1, 1))
    p = (np.cos(lat) * np.sin(lon), np.cos(lat) * np.cos(lon), np.sin(lat))
    normal = (sx, sy, w)
    return inside, normal, p, np.degrees(lat), np.degrees(lon)


def shade(colour, normal, limb=0.5, light=(-0.22, 0.22, 0.95), ambient=0.3, contrast=1.0):
    """Limb darkening plus a soft light from the upper left."""
    lx, ly, lz = light
    n = math.sqrt(lx * lx + ly * ly + lz * lz)
    d = np.clip((normal[0] * lx + normal[1] * ly + normal[2] * lz) / n, 0, 1)
    lit = ambient + (1 - ambient) * d ** contrast
    dark = (1 - limb) + limb * normal[2] ** 0.6
    return colour * (lit * dark)[..., None]


def image(colour, alpha):
    """N x N float colour (0..255) and alpha (0..1) to a 32 x 32 RGBA picture."""
    rgba = np.dstack([np.clip(colour, 0, 255), np.clip(alpha, 0, 1)[..., None] * 255]).astype(np.uint8)
    return Image.fromarray(rgba, "RGBA").resize((SIZE, SIZE), Image.LANCZOS)


def layered(*layers):
    """Paint (colour, alpha) layers bottom to top; returns colour and alpha."""
    premult = np.zeros((N, N, 3))
    total = np.zeros((N, N))
    for colour, alpha in layers:
        premult = colour * alpha[..., None] + premult * (1 - alpha[..., None])
        total = alpha + total * (1 - alpha)
    return premult / np.maximum(total, 1e-6)[..., None], total

def spot(lat, lon, lat0, lon0, rlat, rlon):
    """0..1 soft elliptical spot centred at (lat0, lon0), sizes in degrees."""
    dlon = (lon - lon0 + 180) % 360 - 180
    d = np.sqrt(((lat - lat0) / rlat) ** 2 + (dlon / rlon) ** 2)
    return 1 - smooth(0.7, 1.0, d)


def cap_angle(p, lat0, lon0):
    """Angle in degrees from every point p to the direction (lat0, lon0)."""
    a, b = math.radians(lat0), math.radians(lon0)
    c = (math.cos(a) * math.sin(b), math.cos(a) * math.cos(b), math.sin(a))
    return np.degrees(np.arccos(np.clip(p[0] * c[0] + p[1] * c[1] + p[2] * c[2], -1, 1)))


def craters(p, base, seed, count, rmin, rmax, depth=0.25, rim=0.18, rays=()):
    """Darken crater floors and brighten rims, at random places on the sphere."""
    rng = np.random.default_rng(seed)
    out = base.copy()
    for _ in range(count):
        lat0 = math.degrees(math.asin(rng.uniform(-1, 1)))
        lon0 = rng.uniform(-95, 95)
        r = rng.uniform(rmin, rmax)
        ang = cap_angle(p, lat0, lon0)
        floor = 1 - smooth(0.6 * r, 0.9 * r, ang)
        edge = np.exp(-((ang - r) / (0.18 * r)) ** 2)
        out = out * (1 - depth * floor)[..., None] + (rim * 255 * edge)[..., None]
    for lat0, lon0, r, strength in rays:  # Young craters with bright rays.
        ang = cap_angle(p, lat0, lon0)
        bright = np.exp(-(ang / r) ** 2)
        rng2 = np.random.default_rng(abs(int(lat0 * 7 + lon0 * 13)))
        rays_mask = np.zeros_like(ang)
        # Rays: narrow bright streaks out from the crater.
        a, b = math.radians(lat0), math.radians(lon0)
        c = np.array([math.cos(a) * math.sin(b), math.cos(a) * math.cos(b), math.sin(a)])
        e1 = np.cross(c, [0, 0, 1.0]); e1 /= np.linalg.norm(e1)
        e2 = np.cross(c, e1)
        bearing = np.arctan2(p[0] * e2[0] + p[1] * e2[1] + p[2] * e2[2], p[0] * e1[0] + p[1] * e1[1] + p[2] * e1[2])
        for _ in range(9):
            b0 = rng2.uniform(-math.pi, math.pi)
            db = np.abs((bearing - b0 + math.pi) % (2 * math.pi) - math.pi)
            rays_mask = np.maximum(rays_mask, np.exp(-(db / 0.06) ** 2) * np.exp(-ang / (r * 6)))
        out = out + (strength * 255 * np.clip(bright + 0.6 * rays_mask, 0, 1))[..., None]
    return out


# ---- The bodies ----------------------------------------------------------------

def draw_sun():
    radius = 12
    inside, normal, p, lat, lon = sphere_points(radius)
    mu = normal[2]
    # Granulation and faculae, then strong limb darkening that reddens the edge.
    gran = fbm(p, 9, 11, octaves=3)
    centre_col = mix((255, 222, 130), (255, 240, 175), gran)
    edge_col = np.array((232, 108, 22), float)
    colour = mix(edge_col, centre_col, mu ** 0.45)
    colour = colour * (0.55 + 0.45 * mu ** 0.5)[..., None]
    # Sunspot groups in the sunspot belts: dark umbra in a lighter penumbra.
    for lat0, lon0, r in ((-14, -22, 3.2), (-12, -14, 1.8), (17, 26, 2.4), (15, 33, 1.4)):
        pen = spot(lat, lon, lat0, lon0, r * 1.7, r * 1.9)
        umb = spot(lat, lon, lat0, lon0, r * 0.8, r * 0.9)
        colour = colour * (1 - 0.45 * pen)[..., None]
        colour = colour * (1 - 0.6 * umb)[..., None]
    disc = (colour, inside.astype(float))
    # Corona glow outside the disc.
    c = (np.arange(N) + 0.5) / SS
    X, Y = np.meshgrid(c, c)
    r = np.hypot(X - 16, Y - 16) / radius
    glow_a = np.clip(0.7 * np.exp(-(r - 1) * 3.5), 0, 0.7) * (r >= 0.98) * (1 - smooth(1.12, 1.3, r))  # Gone before the picture's edge.
    glow = (np.broadcast_to(np.array((255, 170, 60), float), (N, N, 3)), glow_a)
    return image(*layered(glow, disc))


# Lunar seas (maria) on the near side: (lat, lon, size lat, size lon) in
# degrees, east to the right as seen from the northern hemisphere.
MARIA = [
    (33, -16, 14, 18),   # Imbrium.
    (28, 17, 9, 10),     # Serenitatis.
    (8, 30, 10, 12),     # Tranquillitatis.
    (17, 59, 7, 6),      # Crisium.
    (-7, 52, 9, 6),      # Fecunditatis.
    (-15, 35, 5, 5),     # Nectaris.
    (-21, -17, 8, 10),   # Nubium.
    (-24, -39, 5, 5),    # Humorum.
    (15, -55, 22, 16),   # Oceanus Procellarum.
    (-2, -40, 14, 12),   # Procellarum, south.
    (56, 0, 4, 38),      # Frigoris.
    (13, 4, 4, 5),       # Vaporum.
    (7, -30, 7, 9),      # Insularum.
    (-10, -22, 5, 6),    # Cognitum.
]


def draw_moon():
    # Full Moon: the firmware shades the phase, so the picture is fully lit.
    inside, normal, p, lat, lon = sphere_points(15)
    rough = fbm(p, 4, 21)
    highland = mix((190, 188, 182), (222, 220, 214), rough)
    sea = np.zeros_like(lat)
    edge = fbm(p, 6, 23, octaves=3) * 0.6
    wlat = lat + (fbm(p, 3, 27, octaves=3) - 0.5) * 10  # Warped, so the seas are not plain ovals.
    wlon = lon + (fbm(p, 3, 29, octaves=3) - 0.5) * 10
    for lat0, lon0, rl, ro in MARIA:
        dlon = (wlon - lon0 + 180) % 360 - 180
        d = np.sqrt(((wlat - lat0) / rl) ** 2 + (dlon / ro) ** 2) + edge - 0.3
        sea = np.maximum(sea, 1 - smooth(0.75, 1.05, d))
    mare = mix((105, 105, 108), (135, 133, 132), fbm(p, 8, 25, octaves=3))
    colour = mix(highland, mare, sea * 0.9)
    colour = craters(p, colour, 5, 22, 1.5, 4, depth=0.12, rim=0.05,
                     rays=((-43, -11, 2.0, 0.28), (10, -20, 1.6, 0.18), (24, -47, 1.0, 0.25), (8, -38, 1.0, 0.12)))
    colour = colour * (0.82 + 0.18 * normal[2] ** 0.25)[..., None]  # The full Moon is nearly flat.
    return image(colour, inside.astype(float))


def draw_mercury():
    inside, normal, p, lat, lon = sphere_points(14, spin=40)
    base = mix((120, 112, 104), (175, 165, 152), fbm(p, 4, 31))
    colour = craters(p, base, 33, 40, 2, 7, depth=0.18, rim=0.08,
                     rays=((-20, 30, 2.0, 0.25), (35, -40, 1.5, 0.18)))
    return image(shade(colour, normal, limb=0.45), inside.astype(float))


def draw_venus():
    inside, normal, p, lat, lon = sphere_points(14, tilt=-8)
    # Cloud tops: soft bands drawn out along the latitudes, with a faint
    # sideways Y shape near the equator.
    bands = fbm(p, 2.2, 41, octaves=4, stretch=(1.0, 1.0, 4.0))
    swirl = fbm(p, 5, 43, octaves=3, stretch=(0.6, 0.6, 2.5))
    colour = mix((236, 214, 160), (255, 246, 222), bands * 0.8 + swirl * 0.2)
    y = np.exp(-((lat - 8 * np.cos(np.radians(lon) * 1.5)) / 10) ** 2) * (np.abs(lon) < 70)
    colour = colour * (1 - 0.08 * y)[..., None]
    colour = shade(colour, normal, limb=0.35, ambient=0.3, contrast=0.8)
    return image(colour, inside.astype(float))


def draw_mars():
    inside, normal, p, lat, lon = sphere_points(14, tilt=10, spin=-70, incline=22)
    tone = fbm(p, 3, 51)
    colour = mix((176, 82, 44), (222, 128, 78), tone)
    # Dark regions (like Syrtis Major and Mare Erythraeum) and lighter deserts.
    dark = smooth(0.44, 0.58, fbm(p, 1.6, 53, octaves=5))
    dark = dark * (1 - smooth(25, 50, np.abs(lat))) + dark * 0.3 * smooth(25, 50, np.abs(lat))
    colour = mix(colour, (112, 58, 38), dark * 0.85)
    # North polar ice cap with a ragged edge, and a thin hood at the south pole.
    edge = fbm(p, 6, 55, octaves=3) * 8
    colour = mix(colour, (250, 246, 240), smooth(64, 69, lat + edge))
    colour = mix(colour, (235, 225, 220), 0.6 * smooth(78, 83, -lat + edge))
    colour = shade(colour, normal, limb=0.4)
    # A faint pale haze at the edge, from the thin atmosphere.
    haze = (1 - normal[2]) ** 4
    colour = mix(colour, (235, 190, 170), haze * 0.35)
    return image(colour, inside.astype(float))


# Jupiter's belts and zones, south to north: (top latitude, colour).
JUPITER_BANDS = [
    (-52, (140, 128, 110)),  # South polar region.
    (-39, (196, 172, 140)),
    (-29, (170, 128, 96)),   # South temperate belt.
    (-19, (236, 222, 196)),  # South tropical zone.
    (-7, (176, 118, 78)),    # South equatorial belt.
    (7, (242, 226, 196)),    # Equatorial zone.
    (18, (164, 106, 70)),    # North equatorial belt.
    (26, (232, 214, 186)),   # North tropical zone.
    (33, (178, 132, 98)),    # North temperate belt.
    (50, (204, 180, 148)),
    (90, (146, 134, 116)),   # North polar region.
]


def banded_colour(lat, bands, softness=1.5):
    colour = np.broadcast_to(np.array(bands[0][1], float), lat.shape + (3,)).copy()
    for (top, _), (_, nxt) in zip(bands, bands[1:]):
        colour = mix(colour, nxt, smooth(top - softness, top + softness, lat))
    return colour


def draw_jupiter():
    inside, normal, p, lat, lon = sphere_points(15, flatten=0.935, tilt=-4, incline=3)
    # Turbulent edges: the latitude is nudged by noise before banding.
    wobble = (fbm(p, 3, 61, octaves=4, stretch=(1, 1, 3)) - 0.5) * 7
    eddies = (fbm(p, 9, 63, octaves=3) - 0.5) * 3
    colour = banded_colour(lat + wobble + eddies, JUPITER_BANDS)
    colour = colour * (0.92 + 0.16 * fbm(p, 6, 65, octaves=3, stretch=(1, 1, 3)))[..., None]
    # Great Red Spot on the south edge of the south equatorial belt, with its
    # pale hollow around it.
    hollow = spot(lat, lon, -22, 28, 8.5, 15)
    colour = mix(colour, (238, 222, 198), hollow * 0.8)
    grs = spot(lat, lon, -22, 28, 6, 11)
    colour = mix(colour, (205, 92, 58), grs)
    colour = shade(colour, normal, limb=0.55)
    return image(colour, inside.astype(float))


SATURN_R = 7.0  # Planet radius in the picture, so the rings fit in 32 pixels.


def draw_saturn():
    tilt, opening = -18, 21  # Ring tilt on screen, and how far open (degrees).
    inside, normal, p, lat, lon = sphere_points(SATURN_R, flatten=0.9, tilt=tilt, incline=opening)
    wobble = (fbm(p, 3, 71, octaves=3, stretch=(1, 1, 3)) - 0.5) * 4
    colour = banded_colour(lat + wobble, [
        (-60, (160, 150, 120)), (-35, (205, 180, 130)), (-20, (222, 198, 148)), (-8, (200, 170, 118)),
        (8, (238, 216, 168)), (20, (206, 176, 124)), (35, (226, 202, 152)), (60, (200, 180, 136)),
        (90, (150, 160, 150))], softness=3)
    planet_c = shade(colour, normal)
    # Rings: for each pixel, where the line of sight meets the ring plane.
    c = (np.arange(N) + 0.5) / SS
    X, Y = np.meshgrid(c, c)
    sx, sy = (X - 16) / SATURN_R, (16 - Y) / SATURN_R
    t = math.radians(tilt)
    u = sx * math.cos(t) - sy * math.sin(t)
    v = sx * math.sin(t) + sy * math.cos(t)
    sb = math.sin(math.radians(opening))
    rr = np.sqrt(u * u + (v / sb) ** 2)   # Distance from the centre in the ring plane, in planet radii.
    front = v < 0                         # The near half of the ring is below the planet's centre.
    # Radial profile: C ring, B ring, Cassini division, A ring, Encke gap.
    alpha = np.zeros_like(rr)
    weight = np.zeros_like(rr)
    ring_c = np.zeros((N, N, 3))
    for r0, r1, a, col in ((1.24, 1.53, 0.25, (150, 136, 112)), (1.53, 1.95, 0.92, (226, 208, 168)),
                           (1.95, 2.03, 0.08, (120, 110, 90)), (2.03, 2.27, 0.75, (200, 186, 152))):
        band = smooth(r0 - 0.02, r0 + 0.02, rr) * (1 - smooth(r1 - 0.02, r1 + 0.02, rr))
        alpha = alpha + band * a
        weight = weight + band
        ring_c = ring_c + band[..., None] * np.array(col, float)
    ring_c = ring_c / np.maximum(weight, 1e-6)[..., None]
    alpha = alpha * (1 - 0.6 * smooth(2.19, 2.20, rr) * (1 - smooth(2.22, 2.23, rr)))  # Encke gap.
    # Fine ringlets.
    ring_c = ring_c * (0.9 + 0.1 * np.sin(rr * 90))[..., None]
    # The rings' shadow on the planet: a thin dark band just above the near ring.
    ring_shadow = np.exp(-((v + 0.38) / 0.06) ** 2) * inside
    planet_c = planet_c * (1 - 0.45 * ring_shadow)[..., None]
    back = (ring_c, np.where(front, 0, alpha))
    fore = (ring_c, np.where(front, alpha, 0))
    planet = (planet_c, inside.astype(float))
    return image(*layered(back, planet, fore))


def draw_uranus():
    inside, normal, p, lat, lon = sphere_points(14, tilt=75)  # Lies on its side.
    colour = mix((150, 212, 222), (190, 236, 240), fbm(p, 2, 81, octaves=3, stretch=(1, 1, 3)) * 0.5)
    colour = mix(colour, (205, 240, 242), 0.5 * smooth(40, 75, lat))  # Brighter polar hood.
    colour = shade(colour, normal)
    return image(colour, inside.astype(float))


def draw_neptune():
    inside, normal, p, lat, lon = sphere_points(14, tilt=-20)
    bands = fbm(p, 2.5, 91, octaves=4, stretch=(1, 1, 4))
    colour = mix((40, 72, 182), (80, 122, 226), bands)
    colour = mix(colour, (30, 52, 150), 0.6 * smooth(55, 75, np.abs(lat)))
    # Great Dark Spot with bright companion clouds, and white streaks.
    colour = mix(colour, (28, 44, 130), spot(lat, lon, -22, -18, 6, 11) * 0.8)
    clouds = spot(lat, lon, -15, -14, 2, 9) + spot(lat, lon, 28, 25, 1.6, 16) + spot(lat, lon, -42, 20, 1.5, 12)
    colour = mix(colour, (225, 235, 255), np.clip(clouds, 0, 1) * 0.85)
    colour = shade(colour, normal)
    return image(colour, inside.astype(float))


def draw_all():
    IMAGE_DIR.mkdir(parents=True, exist_ok=True)
    for name in NAMES:
        globals()["draw_" + name]().save(IMAGE_DIR / f"{name}.png")
        print("drew", IMAGE_DIR / f"{name}.png")


def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def write_header():
    lines = [
        "#pragma once",
        "#include <stdint.h>",
        "",
        "// Generated by sky_sprites.py from images/sky/*.png: do not edit by hand.",
        f"// {len(NAMES)} pictures of {SIZE} x {SIZE} pixels in SkyPositions order. Each pixel",
        "// is RGB565 colour plus coverage 0..32 (0 = transparent).",
        "namespace sky_sprites {",
        f"constexpr int SIZE = {SIZE};",
        "",
    ]
    for name in NAMES:
        img = Image.open(IMAGE_DIR / f"{name}.png").convert("RGBA")
        if img.size != (SIZE, SIZE):
            img = img.resize((SIZE, SIZE), Image.LANCZOS)
        colours, alphas = [], []
        data = img.tobytes()
        for k in range(0, len(data), 4):
            r, g, b, a = data[k], data[k + 1], data[k + 2], data[k + 3]
            colours.append(rgb565(r, g, b) if a else 0)
            alphas.append((a * 32 + 127) // 255)
        lines.append(f"static const uint16_t {name.upper()}_RGB[SIZE * SIZE] = {{")
        for i in range(0, len(colours), 16):
            lines.append("  " + ", ".join(f"0x{c:04X}" for c in colours[i:i + 16]) + ",")
        lines.append("};")
        lines.append(f"static const uint8_t {name.upper()}_A[SIZE * SIZE] = {{")
        for i in range(0, len(alphas), 32):
            lines.append("  " + ", ".join(str(a) for a in alphas[i:i + 32]) + ",")
        lines.append("};")
        lines.append("")
    lines.append("static const uint16_t* const RGB[] = {" + ", ".join(n.upper() + "_RGB" for n in NAMES) + "};")
    lines.append("static const uint8_t* const ALPHA[] = {" + ", ".join(n.upper() + "_A" for n in NAMES) + "};")
    lines.append("}  // namespace sky_sprites")
    lines.append("")
    HEADER.write_text("\n".join(lines), encoding="ascii")
    print("wrote", HEADER)


if __name__ == "__main__":
    command = sys.argv[1] if len(sys.argv) > 1 else ""
    if command == "draw":
        draw_all()
    elif command == "header":
        write_header()
    else:
        print(__doc__)
        sys.exit(1)
