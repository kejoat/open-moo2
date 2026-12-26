# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the synthetic seed files of the Remake save fuzz target into tests/fuzz/remake_save-seeds (no game data):
small Remake saves (docs/design/remake-save.md) with tiny tables, kept below the fuzz smoke's 64 KB input limit, and a
few broken variants. Run: py -3 -I tests/fuzz/make_remake_save_seeds.py"""
import hashlib
import struct
from pathlib import Path

MAGIC = b"OPENMOO2-SAVE\r\n\x1a"
RECORD = {"colony": 0x169, "planet": 0x11, "star": 0x71, "leader": 0x3B, "player": 0xEA9, "ship": 0x81, "event": 9}
WIDE = {"colony": 0x187, "star": 0xAA, "player": 0x1090, "ship": 0x81}  # record layout 2, for 13 empires


def section(tag, payload):
    """One section: tag, length, payload."""
    return tag.encode("ascii") + struct.pack("<I", len(payload)) + payload


def table(name, slots, count, fill=0x11, layout=1):
    """A record table section filled with a byte pattern."""
    size = WIDE[name] if layout == 2 else RECORD[name]
    head = bytes([len(name)]) + name.encode("ascii") + struct.pack("<HIII", layout, size, slots, count)
    body = bytes((fill + i) & 0xFF for i in range(size * slots))
    return section("TABL", head + body)


def blob(name, data):
    """A named block of bytes."""
    return section("BLOB", bytes([len(name)]) + name.encode("ascii") + data)


def finish(body, major=1, minor=0):
    """Header, body and the checksum section."""
    data = MAGIC + struct.pack("<HH", major, minor) + body
    return data + section("SUMS", hashlib.sha256(data).digest())


META = (b"remake 0.1.0\nruleset classic-1.31\noverlay extra\noption fix.popup.colony_ship_count\n"
        b"mod sample 1.0.0 " + b"a" * 64 + b"\nrules-hash " + b"b" * 64 + b"\norigin new-game\nfuture-key x\n")
GAME = b"stardate 35012\nsave-slot 2\ndescription Caf\xc3\xa9 game\n"
RAND = b"generator lcg-1.31\nstate 12345\n"
BASE = section("META", META) + section("GAME", GAME) + section("RAND", RAND)

SEEDS = {
    "minimal.seed": finish(section("META", b"remake 0.1.0\nruleset classic-1.31\norigin new-game\n")
                           + section("GAME", b"stardate 35000\n") + section("RAND", RAND)),
    "tables.seed": finish(BASE + table("colony", 1, 1) + table("planet", 3, 2) + table("star", 2, 2)
                          + table("leader", 1, 1) + table("player", 2, 2) + table("ship", 4, 1) + table("event", 2, 2)
                          + blob("original-header", bytes(range(64))) + blob("original-tail", bytes(32))
                          + section("jrnl", b"35000 buy 0 2\n35001 research 0 3 1\n") + section("xtra", b"kept")),
    "wide.seed": finish(BASE + table("colony", 1, 1, layout=2) + table("star", 2, 2, layout=2)
                        + table("player", 13, 13, layout=2) + table("ship", 4, 1, layout=2)
                        + section("EMPS", bytes(i & 0xFF for i in range(1765)))),
    "newer-layout.seed": finish(BASE + table("ship", 1, 1, layout=2).replace(b"ship\x02", b"ship\x03")),
    "newer-minor.seed": finish(BASE + section("note", b"ancillary"), minor=3),
    "newer-major.seed": finish(BASE, major=2),
    "bad-sum.seed": finish(BASE)[:-1] + b"\x00",
    "critical-unknown.seed": finish(BASE + section("Xtra", b"must refuse")),
    # patch lists on the target's own whole games, see remake_save_fuzz.cpp
    "patch-original.seed": b"patch\x00",
    "patch-wide.seed": b"patch\x01" + struct.pack("<IB", 5000, 1),
    "patch-large.seed": b"patch\x02" + struct.pack("<IB", 100000, 200) + struct.pack("<IB", 5000, 3),
    "empty.seed": b"",
}


def main():
    """Writes the seed files."""
    out = Path(__file__).resolve().parent / "remake_save-seeds"
    out.mkdir(exist_ok=True)
    for name, data in SEEDS.items():
        (out / name).write_bytes(data)
        print(f"{name}: {len(data)} bytes")


if __name__ == "__main__":
    main()
