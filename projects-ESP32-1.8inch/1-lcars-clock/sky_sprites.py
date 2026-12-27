"""Pictures of the Sun, Moon and planets for the sky screen.

  python sky_sprites.py draw     Draw the nine 32 x 32 PNGs into images/sky/
                                 (overwrites them).
  python sky_sprites.py header   Convert images/sky/*.png into SkySprites.h.

To use your own pictures, replace any PNG in images/sky/ (any size: it is
scaled to 32 x 32; transparency is kept) and run the header step, then
rebuild. Needs Pillow (pip install pillow).
"""
import math
import random
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

HERE = Path(__file__).resolve().parent
IMAGE_DIR = HERE / "images" / "sky"
HEADER = HERE / "SkySprites.h"
SIZE = 32
SS = 8  # Supersampling factor for drawing.
NAMES = ["sun", "moon", "mercury", "venus", "mars", "jupiter", "saturn", "uranus", "neptune"]


def canvas():
    return Image.new("RGBA", (SIZE * SS, SIZE * SS), (0, 0, 0, 0))


def sphere(colour, radius, centre=(16, 16), limb=0.55, light=(-0.35, -0.35)):
    """A shaded ball: limb darkening plus a soft light from the upper left."""
    img = canvas()
    px = img.load()
    cx, cy = centre[0] * SS, centre[1] * SS
    r = radius * SS
    for y in range(int(cy - r) - 1, int(cy + r) + 2):
        for x in range(int(cx - r) - 1, int(cx + r) + 2):
            dx, dy = (x + 0.5 - cx) / r, (y + 0.5 - cy) / r
            d2 = dx * dx + dy * dy
            if d2 > 1 or not (0 <= x < img.width and 0 <= y < img.height):
                continue
            z = math.sqrt(1 - d2)
            shade = (1 - limb) + limb * z
            shade *= 0.85 + 0.3 * max(0.0, -(dx * light[0] + dy * light[1]) * -1 + 0.2 * z)
            px[x, y] = tuple(min(255, int(c * shade)) for c in colour) + (255,)
    return img


def clip_to(img, mask_img):
    """Keep img only where mask_img is opaque."""
    alpha = Image.composite(img.getchannel("A"), Image.new("L", img.size, 0), mask_img.getchannel("A"))
    out = img.copy()
    out.putalpha(alpha)
    return out


def overlay(base, layer, clip=None):
    if clip is not None:
        layer = clip_to(layer, clip)
    return Image.alpha_composite(base, layer)


def ell(draw, cx, cy, rx, ry, fill):
    draw.ellipse([(cx - rx) * SS, (cy - ry) * SS, (cx + rx) * SS, (cy + ry) * SS], fill=fill)


def finish(img):
    return img.resize((SIZE, SIZE), Image.LANCZOS)


def draw_sun():
    img = canvas()
    glow = canvas()
    d = ImageDraw.Draw(glow)
    for i in range(10, 0, -1):
        ell(d, 16, 16, 11 + i * 0.5, 11 + i * 0.5, (255, 170, 40, int(16 + (10 - i) * 4)))
    glow = glow.filter(ImageFilter.GaussianBlur(SS * 1.5))
    img = overlay(img, glow)
    ball = sphere((255, 205, 70), 12, limb=0.45)
    img = overlay(img, ball)
    spots = canvas()
    d = ImageDraw.Draw(spots)
    ell(d, 12, 18, 1.4, 1.0, (150, 80, 20, 200))
    ell(d, 20, 13, 1.0, 0.8, (150, 80, 20, 180))
    return finish(overlay(img, spots, ball))


def cratered(colour, radius, seed, maria=(), craters=12, dark=0.7):
    rng = random.Random(seed)
    ball = sphere(colour, radius)
    marks = canvas()
    d = ImageDraw.Draw(marks)
    darker = tuple(int(c * dark) for c in colour)
    for (x, y, rx, ry) in maria:
        ell(d, x, y, rx, ry, darker + (170,))
    for _ in range(craters):
        a, rr = rng.uniform(0, 2 * math.pi), radius * math.sqrt(rng.uniform(0, 0.85))
        x, y, cr = 16 + rr * math.cos(a), 16 + rr * math.sin(a), rng.uniform(0.6, 1.6)
        ell(d, x + 0.3, y + 0.3, cr, cr, darker + (150,))
        ell(d, x - 0.25, y - 0.25, cr * 0.7, cr * 0.7, tuple(min(255, int(c * 1.12)) for c in colour) + (120,))
    marks = marks.filter(ImageFilter.GaussianBlur(SS * 0.25))
    return overlay(ball, marks, ball)


def draw_moon():
    maria = [(12, 12, 4.5, 3.5), (18, 10, 3.5, 3), (19, 16, 4, 3.5), (11, 19, 3, 2.5), (15, 21, 2.5, 2)]
    return finish(cratered((222, 222, 228), 15, 3, maria=maria, craters=14, dark=0.62))


def draw_mercury():
    return finish(cratered((170, 160, 150), 14, 7, craters=18, dark=0.65))


def banded(colour, radius, bands, seed, blur=0.6):
    ball = sphere(colour, radius)
    layer = canvas()
    d = ImageDraw.Draw(layer)
    for (y, h, c) in bands:
        d.rectangle([0, (y - h / 2) * SS, SIZE * SS, (y + h / 2) * SS], fill=c)
    layer = layer.filter(ImageFilter.GaussianBlur(SS * blur))
    return ball, overlay(ball, layer, ball)


def draw_venus():
    _, img = banded((250, 232, 180), 14, [(10, 3, (255, 245, 215, 120)), (15, 2, (225, 195, 130, 90)),
                                          (20, 3, (255, 245, 215, 100)), (24, 2, (220, 190, 120, 80))], 1, 1.2)
    return finish(img)


def draw_mars():
    ball = sphere((215, 95, 55), 14)
    marks = canvas()
    d = ImageDraw.Draw(marks)
    for (x, y, rx, ry) in [(12, 15, 4, 2.5), (19, 18, 5, 2), (15, 21, 3, 1.5), (21, 12, 2.5, 1.5)]:
        ell(d, x, y, rx, ry, (130, 50, 30, 170))
    ell(d, 16, 3.2, 5, 2.2, (250, 245, 240, 230))  # Polar cap.
    marks = marks.filter(ImageFilter.GaussianBlur(SS * 0.4))
    return finish(overlay(ball, marks, ball))


def draw_jupiter():
    bands = [(6, 2.5, (200, 170, 130, 150)), (10, 2.5, (170, 120, 80, 200)), (14, 2, (240, 220, 190, 160)),
             (18, 3, (160, 110, 75, 200)), (22, 2, (235, 215, 185, 150)), (25.5, 2.5, (185, 145, 105, 170))]
    ball, img = banded((225, 200, 165), 15, bands, 2)
    spot = canvas()
    d = ImageDraw.Draw(spot)
    ell(d, 20, 19.5, 2.6, 1.6, (200, 90, 60, 230))
    spot = spot.filter(ImageFilter.GaussianBlur(SS * 0.3))
    return finish(overlay(img, spot, ball))


def draw_saturn():
    tilt = -18
    ring_back = canvas()
    d = ImageDraw.Draw(ring_back)
    for (rx, ry, c, w) in [(15.5, 5.2, (215, 195, 150, 255), 2.2), (12.6, 4.2, (180, 160, 120, 255), 1.6)]:
        d.ellipse([(16 - rx) * SS, (16 - ry) * SS, (16 + rx) * SS, (16 + ry) * SS], outline=c, width=int(w * SS))
    ring_back = ring_back.rotate(tilt, resample=Image.BICUBIC, center=(16 * SS, 16 * SS))
    # Front half of the ring: the lower half of the ellipse, before rotating.
    front_mask = canvas()
    ImageDraw.Draw(front_mask).rectangle([0, 16 * SS, SIZE * SS, SIZE * SS], fill=(0, 0, 0, 255))
    front_mask = front_mask.rotate(tilt, resample=Image.BICUBIC, center=(16 * SS, 16 * SS))
    ring_front = clip_to(ring_back, front_mask)
    _, planet = banded((235, 215, 160), 9, [(13, 2, (200, 175, 120, 150)), (17, 2.5, (250, 235, 195, 130)),
                                            (20, 1.5, (195, 170, 115, 140))], 4, 0.5)
    img = overlay(canvas(), ring_back)
    img = overlay(img, planet)
    img = overlay(img, ring_front)
    return finish(img)


def draw_uranus():
    _, img = banded((165, 225, 230), 14, [(11, 3, (190, 240, 245, 80)), (20, 3, (140, 205, 215, 70))], 5, 1.5)
    return finish(img)


def draw_neptune():
    bands = [(10, 2, (90, 130, 230, 120)), (19, 2.5, (40, 70, 180, 120))]
    ball, img = banded((70, 105, 215), 14, bands, 6, 1.0)
    spot = canvas()
    d = ImageDraw.Draw(spot)
    ell(d, 12, 15, 2.4, 1.4, (25, 40, 120, 220))
    ell(d, 19, 11, 1.6, 0.6, (220, 230, 255, 200))
    spot = spot.filter(ImageFilter.GaussianBlur(SS * 0.3))
    return finish(overlay(img, spot, ball))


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
