"""Builds SkyStars.h: bright stars with their names, the main constellation
figures, and deep-sky objects (the Messier list, the brightest southern
clusters and nebulae, and a few black holes).

  python sky_catalogue.py

Downloads five GeoJSON files from dieghernan/celestial_data (BSD 3-Clause,
Copyright (c) 2023 Olaf Frohn & Diego Hernangomez; data from d3-celestial,
stars from XHIP) at one pinned commit into .deps/celestial/, checks them by
SHA-256, and writes SkyStars.h. The header is kept in the project, so builds
do not need this step; run it only to change what is included.
"""
import hashlib
import json
import math
import unicodedata
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
CACHE = HERE / ".deps" / "celestial"
HEADER = HERE / "SkyStars.h"
COMMIT = "5e28c0b39c20bf9bc2b8f1786164cf1872ff7f57"
FILES = {
    "data/constellations.lines.min.geojson": "687C50A1CDFF6F665B9236D508D9AA81E643E94BDCEC7E1949522D868BBDF2DB",
    "data/constellations.min.geojson": "161045734E6B4CAD9284530800B045E166BE77A5D1F7E1D939ADECAA3C277CA3",
    "data/stars.6.min.geojson": "E1DFE85C67EAB814E03C06036263F9451BB04B51C8544AA62DB343A22D8C38C6",
    "data/messier.min.geojson": "E5842C46BBE1E8E3230933B43FFF27599BF48D6E134095B2B704811316BA0A76",
    "data/dsos.bright.min.geojson": "AA2227BDDAE86F8B8C4C92E0115CCF2EFD02CDF62C5B38AA67D27B4CD3193249",
}
STAR_MAG_LIMIT = 4.5   # Faintest star drawn.
MAX_RANK = 2           # Constellations of rank 1 and 2 (46 of the 88).
SCALE = 32767          # Unit vectors are stored as int16.

# Deep-sky kinds (must match DeepKind in WatchFace.h).
GALAXY, OPEN_CLUSTER, GLOBULAR, NEBULA, PLANETARY, BLACK_HOLE = range(6)
KIND_OF_TYPE = {
    "s": GALAXY, "e": GALAXY, "i": GALAXY, "sd": GALAXY, "l": GALAXY,
    "oc": OPEN_CLUSTER, "pos": OPEN_CLUSTER, "ds": OPEN_CLUSTER,
    "gc": GLOBULAR,
    "sfr": NEBULA, "en": NEBULA, "rn": NEBULA, "bn": NEBULA, "snr": NEBULA,
    "pn": PLANETARY,
}
# Shorter or clearer names than the catalogue's (the panel is small and its
# font has capitals, digits and - . / * only). None: use the designation.
RENAME = {
    "M13": "HERCULES CLUSTER", "M24": "SGR STAR CLOUD", "M31": "ANDROMEDA GALAXY",
    "M33": "TRIANGULUM GALAXY", "M51": "WHIRLPOOL GALAXY", "M64": "BLACK EYE GALAXY",
    "M73": None, "M77": "CETUS A", "M94": "M94", "M101": "PINWHEEL GALAXY",
    "M102": None, "M104": "SOMBRERO GALAXY", "M7": "PTOLEMY CLUSTER",
    "M81": "BODES GALAXY", "M87": "VIRGO A",
    "Mel 20": "ALPHA PERSEI CLUSTER", "NGC 2362": "TAU CMA CLUSTER",
    "IC 2391": "OMICRON VEL CLUSTER", "h Per": "DOUBLE CLUSTER",
    "NGC 6231": "FALSE COMET CLUSTER", "47 Tuc": "47 TUCANAE", "Cr 140": "COLLINDER 140",
}
SKIP_BRIGHT = {"GalCtr", "\u03c7 Per"}  # Galactic centre: shown as Sgr A*. Chi Per: half of the Double Cluster.
GREEK_NAMES = {"\u03b7 Car": "CARINA NEBULA", "\u03c9 Cen": "OMEGA CENTAURI"}

# Black holes with well known positions (J2000 RA h m s, Dec d m s, from the
# Wikipedia infoboxes, which cite SIMBAD and the discovery papers). None of
# these is visible to the eye; Sgr A* marks the centre of the Milky Way and
# M87* sits in the galaxy M87.
BLACK_HOLES = [
    ("SGR A*", (17, 45, 40.04), (-29, 0, 28.1)),
    ("M87*", (12, 30, 49.42), (12, 23, 28.0)),
    ("CYGNUS X-1", (19, 58, 21.68), (35, 12, 5.8)),
    ("V404 CYGNI", (20, 24, 3.82), (33, 52, 2.0)),
    ("GAIA BH1", (17, 28, 41.10), (0, -34, 51.5)),   # Dec -00 34 51.5.
    ("GAIA BH3", (19, 39, 18.71), (14, 55, 54.0)),
    ("A0620-00", (6, 22, 44.54), (0, -20, 44.3)),    # Dec -00 20 44.3.
]


def fetch(path):
    CACHE.mkdir(parents=True, exist_ok=True)
    local = CACHE / Path(path).name
    if not local.exists():
        url = f"https://raw.githubusercontent.com/dieghernan/celestial_data/{COMMIT}/{path}"
        with urllib.request.urlopen(url, timeout=60) as r:
            local.write_bytes(r.read())
    digest = hashlib.sha256(local.read_bytes()).hexdigest().upper()
    if digest != FILES[path]:
        local.unlink()
        raise SystemExit(f"{path}: SHA-256 {digest} does not match the pinned commit; deleted, run again")
    return json.loads(local.read_text(encoding="utf-8"))


def unit(lon, lat):
    """J2000 equatorial unit vector (x to the equinox, z to the north pole)."""
    ra, dec = math.radians(lon % 360), math.radians(lat)
    return (math.cos(dec) * math.cos(ra), math.cos(dec) * math.sin(ra), math.sin(dec))


def packed(v):
    return tuple(int(round(c * SCALE)) for c in v)


def ascii_upper(name):
    return unicodedata.normalize("NFKD", name).encode("ascii", "ignore").decode().upper()


def panel_text(name):
    """Upper case, only characters the panel font has, single spaces."""
    s = "".join(c for c in ascii_upper(name) if c.isalnum() or c in " -./*")
    return " ".join(s.split())


def hms_dms(ra, dec):
    """RA (h, m, s) and Dec (d, m, s; the sign on the first non-zero part) to degrees."""
    sign = -1 if any(p < 0 for p in dec) else 1
    d = abs(dec[0]) + abs(dec[1]) / 60 + abs(dec[2]) / 3600
    return (ra[0] + ra[1] / 60 + ra[2] / 3600) * 15, sign * d


def size_arcmin(dim):
    """Largest dimension in arcminutes from a "60" or "189x61" string."""
    try:
        return max(float(p) for p in str(dim).split("x"))
    except ValueError:
        return 0


def deep_sky():
    """(mag, name, kind, size in arcmin, lon, lat) for the deep-sky objects."""
    rows = []
    for f in fetch("data/messier.min.geojson")["features"]:
        p = f["properties"]
        kind = KIND_OF_TYPE.get(p["type"])
        if kind is None:
            raise SystemExit("unknown deep-sky type %r for %s" % (p["type"], p["id"]))
        name = RENAME.get(p["id"], p["alt"] or p["id"]) or p["id"]
        rows.append((p["mag"], panel_text(name), kind, size_arcmin(p["dim"]), *f["geometry"]["coordinates"]))
    for f in fetch("data/dsos.bright.min.geojson")["features"]:
        p = f["properties"]
        if p["desig"].startswith("M ") or p["desig"] in SKIP_BRIGHT:
            continue  # Messier objects are in already.
        kind = KIND_OF_TYPE.get(p["type"])
        if kind is None:
            raise SystemExit("unknown deep-sky type %r for %s" % (p["type"], p["desig"]))
        name = GREEK_NAMES.get(p["desig"]) or RENAME.get(p["desig"]) or p["name"] or p["desig"]
        rows.append((p["mag"], panel_text(name), kind, size_arcmin(p["dim"]), *f["geometry"]["coordinates"]))
    for name, ra, dec in BLACK_HOLES:
        rows.append((6.0, name, BLACK_HOLE, 0, *hms_dms(ra, dec)))  # Label as if magnitude 6.
    bad = [r[1] for r in rows if any(not (c.isalnum() or c in " -./*") for c in r[1])]
    if bad:
        raise SystemExit("names the panel font cannot show: %r" % bad)
    rows.sort(key=lambda r: (r[0], r[1]))  # Brightest first.
    return rows


def main():
    lines = fetch("data/constellations.lines.min.geojson")
    labels = fetch("data/constellations.min.geojson")
    stars = fetch("data/stars.6.min.geojson")

    star_rows = []
    for f in stars["features"]:
        mag = f["properties"]["mag"]
        if mag is None or mag > STAR_MAG_LIMIT:
            continue
        bv = f["properties"].get("bv") or 0.6
        bv = 0.6 if isinstance(bv, str) else bv
        x, y, z = packed(unit(*f["geometry"]["coordinates"]))
        name = f["properties"].get("name")
        name = panel_text(name) if name else ""
        star_rows.append((mag, x, y, z, max(-127, min(127, round(bv * 50))), name))
    star_rows.sort()  # Brightest first.
    star_names = [(i, row[5]) for i, row in enumerate(star_rows) if row[5]]
    deep = deep_sky()

    label_pos = {f["properties"]["id"]: f["geometry"]["coordinates"] for f in labels["features"]}
    vertices, vertex_index, segments, figures = [], {}, [], []
    for f in sorted(lines["features"], key=lambda f: f["properties"]["name"]):
        p = f["properties"]
        if p["rank"] > MAX_RANK:
            continue
        first = len(segments)
        for line in f["geometry"]["coordinates"]:
            ids = []
            for lon, lat in line:
                key = (round(lon, 3), round(lat, 3))
                if key not in vertex_index:
                    vertex_index[key] = len(vertices)
                    vertices.append(packed(unit(lon, lat)))
                ids.append(vertex_index[key])
            segments += [(a, b) for a, b in zip(ids, ids[1:]) if a != b]
        lx, ly, lz = packed(unit(*label_pos[p["id"]]))
        figures.append((ascii_upper(p["name"]), lx, ly, lz, first, len(segments) - first))

    out = [
        "#pragma once",
        "#include <stdint.h>",
        "",
        "// Generated by sky_catalogue.py: do not edit by hand.",
        "//",
        "// Stars to magnitude %.1f and the figures of the %d main constellations" % (STAR_MAG_LIMIT, len(figures)),
        "// (rank 1 and 2), from dieghernan/celestial_data commit " + COMMIT[:12] + ".",
        "// Copyright (c) 2023, Olaf Frohn & Diego Hernangomez. BSD 3-Clause License:",
        "// redistribution and use in source and binary forms, with or without",
        "// modification, are permitted provided that the copyright notice, the",
        "// conditions and the disclaimer in the licence are retained. THE DATA IS",
        "// PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND. Full text:",
        "// https://github.com/dieghernan/celestial_data/blob/main/LICENSE",
        "// Star data: XHIP (Anderson & Francis 2012); figures after the IAU, modified",
        "// by Olaf Frohn (d3-celestial). Deep-sky objects: the Messier list and the",
        "// bright objects list from the same data. Black hole positions (added by",
        "// hand) from their Wikipedia infoboxes.",
        "//",
        "// Directions are J2000 equatorial unit vectors (x towards the March",
        "// equinox, z towards the north celestial pole) scaled by %d." % SCALE,
        "namespace sky_stars {",
        "",
        "constexpr float SCALE = %d.0f;" % SCALE,
        "",
        "struct Star { int16_t x, y, z; int8_t mag20, bv50; };  // Magnitude x 20, B-V colour x 50.",
        "struct Vertex { int16_t x, y, z; };",
        "struct Figure { const char* name; int16_t x, y, z; uint16_t first, count; };  // Label direction; segments.",
        "struct StarName { uint16_t star; const char* name; };  // Index into STARS.",
        "// Deep-sky object: magnitude x 10, kind (GALAXY, OPEN_CLUSTER, GLOBULAR,",
        "// NEBULA, PLANETARY, BLACK_HOLE = 0..5), largest size in arcminutes x 10.",
        "struct Deep { const char* name; int16_t x, y, z; int16_t mag10; uint8_t kind; uint16_t size10; };",
        "",
        "constexpr int STAR_COUNT = %d;" % len(star_rows),
        "static const Star STARS[STAR_COUNT] = {  // Brightest first.",
    ]
    for mag, x, y, z, bv, _ in star_rows:
        out.append("  {%d, %d, %d, %d, %d}," % (x, y, z, round(mag * 20), bv))
    out += ["};", "", "constexpr int STAR_NAME_COUNT = %d;" % len(star_names),
            "static const StarName STAR_NAMES[STAR_NAME_COUNT] = {  // Brightest first."]
    for i, name in star_names:
        out.append('  {%d, "%s"},' % (i, name))
    out += ["};", "", "constexpr int DEEP_COUNT = %d;" % len(deep),
            "static const Deep DEEP[DEEP_COUNT] = {  // Brightest first."]
    for mag, name, kind, size, lon, lat in deep:
        x, y, z = packed(unit(lon, lat))
        out.append('  {"%s", %d, %d, %d, %d, %d, %d},' % (name, x, y, z, round(mag * 10), kind,
                                                         min(65535, round(size * 10))))
    out += ["};", "", "constexpr int VERTEX_COUNT = %d;" % len(vertices), "static const Vertex VERTICES[VERTEX_COUNT] = {"]
    for i in range(0, len(vertices), 4):
        out.append("  " + " ".join("{%d, %d, %d}," % v for v in vertices[i:i + 4]))
    out += ["};", "", "constexpr int SEGMENT_COUNT = %d;" % len(segments),
            "static const uint16_t SEGMENTS[SEGMENT_COUNT][2] = {"]
    for i in range(0, len(segments), 8):
        out.append("  " + " ".join("{%d, %d}," % s for s in segments[i:i + 8]))
    out += ["};", "", "constexpr int FIGURE_COUNT = %d;" % len(figures), "static const Figure FIGURES[FIGURE_COUNT] = {"]
    for name, x, y, z, first, count in figures:
        out.append('  {"%s", %d, %d, %d, %d, %d},' % (name, x, y, z, first, count))
    out += ["};", "", "}  // namespace sky_stars", ""]
    HEADER.write_text("\n".join(out), encoding="ascii")
    print("wrote %s: %d stars (%d named), %d constellations, %d segments, %d deep-sky objects"
          % (HEADER, len(star_rows), len(star_names), len(figures), len(segments), len(deep)))


if __name__ == "__main__":
    main()
