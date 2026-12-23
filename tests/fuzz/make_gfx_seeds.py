# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the synthetic seed files of the graphics fuzz target into tests/fuzz/gfx-seeds (no game data): first byte =
reader (0 picture, 1 palette entry, 2 font), then the entry. Run: py -3 -I tests/fuzz/make_gfx_seeds.py"""
import struct
from pathlib import Path


def rle(first_row, records):
    """records: ('run', skip, pixels) or ('down', rows)."""
    b = struct.pack("<HH", 1, first_row)
    for r in records:
        if r[0] == "run":
            b += struct.pack("<HH", len(r[2]), r[1]) + bytes(r[2]) + (b"\0" if len(r[2]) & 1 else b"")
        else:
            b += struct.pack("<HH", 0, r[1])
    return b + struct.pack("<HH", 0, 1000)


def picture(w, h, frames, flags=0, loop=0, key=0, part=None):
    """A picture entry: header, optional palette part and frames."""
    pb = b""
    if part:
        flags |= 0x10
        pb = struct.pack("<hh", part[0], len(part[1])) + b"".join(bytes((0,) + c) for c in part[1])
    pos = 12 + 4 * (len(frames) + 1) + len(pb)
    offs = []
    for f in frames:
        offs.append(pos)
        pos += len(f)
    offs.append(pos)
    head = struct.pack("<HHHHBBBB", w, h, 0, len(frames), loop, key, 0, flags)
    return head + struct.pack(f"<{len(offs)}I", *offs) + pb + b"".join(frames)


def palette_entry():
    """A made-up palette entry."""
    cols = b"".join(bytes((1, c % 64, (2 * c) % 64, (3 * c) % 64)) for c in range(256))
    cur = b"".join(bytes([k + 1]) + bytes(575) for k in range(20))
    return cols + cur


def font_entry():
    """A made-up font entry."""
    e = bytearray(0x239C)
    for i in range(16):
        e[4 * i:4 * i + 4] = bytes((10 * i, i, 2 * i, 3 * i))
    base = 64
    struct.pack_into("<h", e, base + 1324, 2)
    struct.pack_into("<h", e, base + 1340, 1)
    struct.pack_into("<h", e, base + 1356, 1)
    e[base + 1372 + 65] = 3
    e[base + 1372 + 66] = 2
    struct.pack_into("<I", e, base + 2908 + 4 * 66, 7)
    return bytes(e) + bytes([1, 0x81, 2, 0x80, 0x82, 1, 0x80, 3, 0x80, 0x83, 1, 0x80])


def main():
    """Writes the seed files."""
    out = Path(__file__).resolve().parent / "gfx-seeds"
    out.mkdir(exist_ok=True)
    seeds = {
        "picture-rle.seed": b"\0" + picture(4, 3, [rle(0, [("run", 1, [5, 6, 7]), ("down", 2), ("run", 0, [9])]),
                                                    rle(1, [("run", 2, [4, 4])])], key=2),
        "picture-palette.seed": b"\0" + picture(2, 1, [rle(0, [("run", 0, [200, 201])])], flags=0x08,
                                                part=(200, [(1, 2, 3), (63, 0, 9)])),
        "picture-raw.seed": b"\0" + picture(2, 2, [bytes([0, 3, 4, 0])], flags=0x01),
        "picture-complete.seed": b"\0" + picture(3, 1, [rle(0, [("run", 0, [1, 2, 3])]), rle(0, [("run", 1, [7])])],
                                                 flags=0x04),
        "palette.seed": b"\1" + palette_entry(),
        "font.seed": b"\2" + font_entry(),
    }
    for name, data in seeds.items():
        (out / name).write_bytes(data)


if __name__ == "__main__":
    main()
