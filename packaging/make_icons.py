# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Draws the program icon of OpenMOO2 (an own design: a ringed planet with a moon in front of a star field) and writes
packaging/icon/openmoo2-<size>.png and openmoo2.ico. Standard library only; the pictures are committed, run this script
only to change the design:  py -3 -I packaging/make_icons.py"""
import math
import struct
import zlib
from pathlib import Path

OUT = Path(__file__).resolve().parent / "icon"
SIZES = (16, 24, 32, 48, 64, 128, 256, 512)


def mix(a, b, t):
    """Linear blend of two colours, t from 0 to 1."""
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def pixel(u, v):
    """Colour (r, g, b, a) at u, v in -1..1 (y down)."""
    # Rounded square background, dark blue with a lighter glow in the upper left.
    d = max(abs(u), abs(v))
    corner = (abs(u) ** 8 + abs(v) ** 8) ** (1 / 8)
    if corner > 0.97:
        return (0, 0, 0, 0)
    glow = max(0.0, 1.0 - math.hypot(u + 0.5, v + 0.6) / 1.6)
    colour = mix((10, 14, 38), (40, 60, 120), glow)
    alpha = 255
    # A few stars.
    for sx, sy, br in ((-0.7, -0.55, 0.9), (0.62, -0.7, 0.7), (0.78, 0.35, 0.6), (-0.75, 0.5, 0.5), (0.1, -0.85, 0.5)):
        if math.hypot(u - sx, v - sy) < 0.035:
            colour = mix(colour, (255, 255, 240), br)
    # The ring behind the planet (the far half), then the planet, then the near half of the ring.
    ring_in, ring_out = 0.78, 1.0
    ru, rv = u, v
    # Tilt the ring: an ellipse, rotated by 20 degrees.
    ang = math.radians(-20)
    ex = ru * math.cos(ang) - rv * math.sin(ang)
    ey = ru * math.sin(ang) + rv * math.cos(ang)
    r = math.hypot(ex, ey / 0.33)
    in_ring = ring_in < r < ring_out
    near = ey > 0
    planet_r = math.hypot(u, v)
    on_planet = planet_r < 0.55
    if in_ring and not near:
        colour = mix(colour, (214, 190, 140), 0.85)
    if on_planet:
        light = max(0.0, min(1.0, 0.5 + (-u * 0.5 - v * 0.6) / 0.55 * 0.5))
        base = mix((40, 90, 170), (120, 200, 255), light)
        band = 0.5 + 0.5 * math.sin(v * 9 + u * 2)
        colour = mix(base, (30, 70, 140), 0.25 * band)
        shade = max(0.0, (u * 0.5 + v * 0.6) / 0.55)
        colour = mix(colour, (6, 10, 30), min(0.7, shade * 0.6))
    if in_ring and near:
        colour = mix(colour, (232, 208, 156), 0.95)
    # The moon.
    if math.hypot(u - 0.52, v - 0.55) < 0.14:
        m = max(0.0, 1.0 - math.hypot(u - 0.48, v - 0.5) / 0.2)
        colour = mix((90, 90, 100), (215, 215, 220), m)
    return (int(colour[0]), int(colour[1]), int(colour[2]), alpha)


def png(size, samples=3):
    """PNG of the icon at this size, smoothed with samples x samples per pixel."""
    rows = []
    for y in range(size):
        row = bytearray([0])
        for x in range(size):
            acc = [0, 0, 0, 0]
            for sy in range(samples):
                for sx in range(samples):
                    u = ((x + (sx + 0.5) / samples) / size) * 2 - 1
                    v = ((y + (sy + 0.5) / samples) / size) * 2 - 1
                    p = pixel(u, v)
                    a = p[3]
                    acc[0] += p[0] * a
                    acc[1] += p[1] * a
                    acc[2] += p[2] * a
                    acc[3] += a
            n = samples * samples
            if acc[3] == 0:
                row += bytes((0, 0, 0, 0))
            else:
                row += bytes((acc[0] // acc[3], acc[1] // acc[3], acc[2] // acc[3], acc[3] // n))
        rows.append(bytes(row))
    raw = b"".join(rows)

    def chunk(tag, data):
        body = tag + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def ico(images):
    """Windows .ico holding the given PNG pictures."""
    head = struct.pack("<HHH", 0, 1, len(images))
    entries = b""
    data = b""
    offset = 6 + 16 * len(images)
    for size, blob in images:
        entries += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(blob), offset)
        data += blob
        offset += len(blob)
    return head + entries + data


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    made = {}
    for size in SIZES:
        made[size] = png(size)
        (OUT / f"openmoo2-{size}.png").write_bytes(made[size])
    (OUT / "openmoo2.ico").write_bytes(ico([(s, made[s]) for s in (16, 24, 32, 48, 64, 128, 256)]))
    print("wrote", len(SIZES), "pngs and openmoo2.ico to", OUT)


if __name__ == "__main__":
    main()
