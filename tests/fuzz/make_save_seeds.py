# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the synthetic seed files of the save fuzz target into tests/fuzz/save-seeds (no game data): patch lists
(5-byte records: u32 LE offset, u8 value) on an all-zero 208,000-byte save, or on the target's own whole game when
bytes are left over, see save_fuzz.cpp.
Run: py -3 -I tests/fuzz/make_save_seeds.py"""
from pathlib import Path


def patches(items):
    """The patch list of a seed as bytes."""
    out = bytearray()
    for off, value in items:
        out += off.to_bytes(4, "little") + bytes([value])
    return bytes(out)


def text(off, s):
    """Patches that write a string at an offset."""
    return [(off + i, b) for i, b in enumerate(s.encode("latin-1"))]


SEEDS = {
    # counts of a 36-star, 5-empire game, one colony, one ship
    "counts.seed": patches([(0x162E7, 90), (0x17AD1, 36), (0x1AA0C, 5), (0x21F56, 1)]),
    # names, a colony owner and a ship mode, a negative growth value
    "records.seed": patches(
        [(0x162E7, 90), (0x17AD1, 36), (0x1AA0C, 5), (0x21F56, 1)]
        + text(0x04, "Leader, Race, 1 colony") + text(0x17AD3, "Star") + text(0x1AA0F, "Leader")
        + text(0x1AA0E + 0x15, "Race") + text(0x21F58, "Design 01")
        + [(0x25D, 1), (0x25D + 0xC8, 0x85), (0x25D + 0xC9, 0xFF), (0x21F58 + 0x64, 6), (0x257, 0x11)]),
    # one byte more than the largest valid count: must be rejected, not crash
    "bad-count.seed": patches([(0x1AA0C, 9)]),
    # a tiny game that can be loaded: one star, planet, colony and empire in a galaxy of 506 x 400
    "loadable.seed": patches([(0x162E7, 1), (0x17AD1, 1), (0x1AA0C, 1), (0x25B, 1), (0x31BE4, 10), (0x31BE9, 0xFA),
                              (0x31BEA, 1), (0x31BEB, 0x90), (0x31BEC, 1)]),
    # the target's own whole game (one byte left over), as it is; then with a colony, a ship, and links to nowhere
    "game.seed": b"\x00",
    "game-colony.seed": patches([(0x25D, 0), (0x25D + 2, 0), (0x25D + 3, 0), (0x25D + 0x0A, 1),
                                 (0x21F58 + 0x63, 0), (0x21F58 + 0x64, 0), (0x21F58 + 0x65, 3), (0x21F58 + 0x66, 0)])
                        + b"\x00",
    "game-bad-links.seed": patches([(0x17AD3 + 0x4A, 200), (0x17AD3 + 0x4B, 0), (0x162E9 + 2, 77)]) + b"\x00",
    "empty.seed": b"",
}


def main():
    """Writes the seed files."""
    out = Path(__file__).resolve().parent / "save-seeds"
    out.mkdir(exist_ok=True)
    for name, data in SEEDS.items():
        (out / name).write_bytes(data)
        print(f"{name}: {len(data)} bytes")


if __name__ == "__main__":
    main()
