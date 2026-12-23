# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the synthetic seed files of the text/sound fuzz target into tests/fuzz/text-seeds (no game data): first
byte = reader (0 table and layouts, 1 string table, 2 diplomacy entry, 3 WAV entry, 4 sound name list), then the entry.
Run: py -3 -I tests/fuzz/make_text_seeds.py"""
import struct
from pathlib import Path


def table(count, size, payload=b""):
    """A text table: record count, size and records."""
    return struct.pack("<HH", count, size) + payload.ljust(count * size, b"\0")


def diplomacy(slots):
    """A diplomacy entry with these slots."""
    body = bytes((1, len(slots))) + b"".join(s.ljust(200, b"\0") for s in slots)
    return table(1, 5202, body)


def wav(channels, rate, data, extra=b""):
    """A RIFF WAVE entry."""
    fmt = struct.pack("<HHIIHH", 1, channels, rate, rate * channels, channels, 8)
    body = b"WAVE" + b"fmt " + struct.pack("<I", 16) + fmt + b"data" + struct.pack("<I", len(data)) + data
    body += b"\0" * (len(data) & 1) + extra
    return b"RIFF" + struct.pack("<I", len(body)) + body


def main():
    """Writes the seed files."""
    out = Path(__file__).resolve().parent / "text-seeds"
    out.mkdir(exist_ok=True)
    msgs = b"alpha\0be\x80ta\0\0gamma\n\0"
    seeds = {
        "table-records.seed": b"\0" + table(3, 8, b"ab\0cdefg" + b"x"),
        "table-packed.seed": b"\0" + table(1, 40, msgs),
        "table-named.seed": b"\0" + table(2, 1063, b"NAME\0" + b"\0" * 58 + b"text"),
        "string-table.seed": b"\1" + table(1, 64, msgs),
        "diplomacy.seed": b"\2" + diplomacy([b"one wording", b"two \x83 words", b"three"]),
        "wav.seed": b"\3" + wav(2, 22050, bytes(range(40)), b"LIST" + struct.pack("<I", 4) + b"abcd"),
        "wav-odd.seed": b"\3" + wav(1, 11025, b"\x80" * 11),
        "names.seed": b"\4" + b"CLICK".ljust(20, b"\0") + b"BOOM".ljust(20, b"\0") + b"\0" * 20 + b"stale".ljust(20, b"\0"),
    }
    for name, data in seeds.items():
        (out / name).write_bytes(data)


if __name__ == "__main__":
    main()
