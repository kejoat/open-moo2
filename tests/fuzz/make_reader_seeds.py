# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the synthetic seed files of the fuzz targets links, lines, settings and png (#1045) into tests/fuzz/*-seeds (no
game data): the forms their readers know, each once, and a few broken ones. Run: py -3 -I tests/fuzz/make_reader_seeds.py"""
import struct
import zlib
from pathlib import Path

# Offsets in an original save (docs/re/formats/save.md).
COLONY, PLANET, STAR, PLAYER, SHIP = 0x25D, 0x162E9, 0x17AD3, 0x1AA0E, 0x21F58
COLONY_SIZE, PLANET_SIZE, STAR_SIZE, SHIP_SIZE = 0x169, 0x11, 0x71, 0x81


def patch(*changes):
    """Changed bytes of a save: (offset, value) pairs."""
    return b"".join(struct.pack("<IB", at, value) for at, value in changes)


# Star 3 has planet 7, planet 7 colony 2 of empire 1.
A_COLONY = [(STAR + 3 * STAR_SIZE + 0x4C, 7), (STAR + 3 * STAR_SIZE + 0x4D, 0), (PLANET + 7 * PLANET_SIZE, 2), (PLANET + 7 * PLANET_SIZE + 1, 0),
            (PLANET + 7 * PLANET_SIZE + 2, 3), (COLONY + 2 * COLONY_SIZE, 1), (COLONY + 2 * COLONY_SIZE + 2, 7), (COLONY + 2 * COLONY_SIZE + 3, 0)]
LINKS = {
    "nothing.seed": b"",
    "colony.seed": patch(*A_COLONY),
    "colonists.seed": patch(*A_COLONY, (COLONY + 2 * COLONY_SIZE + 0x0A, 43)),
    "ship.seed": patch((SHIP + 4 * SHIP_SIZE + 0x63, 1), (SHIP + 4 * SHIP_SIZE + 0x64, 0), (SHIP + 4 * SHIP_SIZE + 0x65, 3)),
    "wormhole.seed": patch((STAR + 0x29, 5), (STAR + 5 * STAR_SIZE + 0x29, 0)),
    "home.seed": patch((PLAYER + 0x29, 7), (PLAYER + 0x40, 3)),
    "name.seed": patch(*((STAR + 3 * STAR_SIZE + k, 0x78) for k in range(15))),  # a name without an end
}
TURN, WINDOWS, NOTES, LOG, ITEMS, SIDECAR, SMALL, RULES, NUMBERS, ORDERS, RECORDS, SEATS = range(12)


def lines(reader, *text):
    """The reader's number and its lines."""
    return bytes([reader]) + "".join(line + "\n" for line in text).encode("latin-1")


LINES = {
    "turn.seed": lines(TURN, "options 8191", "council-winner 2", "answer 1 0 1", "drop", "battle", "step 12", "order move 30 34", "order scroll 1 0 x5",
                       "camera 960 4 1 2 3 5 6 7 8 540 30 11 12 13 25", "boxes 2", "given-up", "told", "check " + "0123456789abcdef" * 4),
    "turn-bad.seed": lines(TURN, "boxes 1"),
    "windows.seed": lines(WINDOWS, "empire 0", "invaders 1 3", "news 7 One %7C two|100 %25 of%0Ait", "report good", "summary", "fallen 3", "empire 1", "summary"),
    "windows-bad.seed": lines(WINDOWS, "news 999 a|b", "report %zz", "empire 200", "fallen 99"),
    "notes.seed": lines(NOTES, "3 attack M\u00c3\u00bcller", "70 own", "3 settle again", "9999 attack x"),
    "log.seed": lines(LOG, "35001 colony star 3 a text", "35002 research none 0 more", "35003 what none 0 x"),
    "items.seed": lines(ITEMS, "0 7 5 9 trade", "1 7 6", "0 7 6 housing", "0 12 4000000000", "0 13 5"),
    "sidecar.seed": lines(SIDECAR, "openmoo2-sidecar 3", "remake 0.1.0", "mode modern", "ruleset classic-1.31", "overlay own", "option fix.economy.one",
                          "rules-hash " + "c" * 64, "save-sha256 " + "a" * 64, "command 0 research 0 41 96"),
    "numbers.seed": lines(NUMBERS, "1 planets 0 7 3 90", "1 planets 3 4", "1 colony 0 7 1 0", "1 colony 1 3 0 35001", "1 ship 0 12 0 1 1 35000 " + "0f" * 8,
                          "1 ship 1 65535 35002 2 2 35000 0", "0 planets 0 1", "1 ship 9 1 0 0 0 0 0"),
    "orders.seed": lines(ORDERS, "0 people 1 9 0 1 2", "0 colony 2 3 5", "0 turns 0 1 9 1", "0 turns 0 1 5 0", "0 turns 0 1 9 1", "0 turns 2 0 4 0",
                         "0 ship 1 " + "00" * 0x81, "1 turns 0 1 9 1", "0 turns 9 0 1 0"),
    "records.seed": lines(RECORDS, "@0", "since 3", "3 -5 40 30 -1 12 6 8", "4 6 41 30 0 12 6 8", "colonies 2 1 1", "ships 5 3", "war 1 2 3 0 5 6",
                          "war 100 1 0 1 0 0", "planets 4 9 11", "@12", "since 0", "0 1 1 1 1 1 1 1", "7 1 1", "@13", "planets 70000"),
    "seats.seed": lines(SEATS, "0 elsewhere", "1 elsewhere", "2 elsewhere", "0 news 0 8 " + "00" * 40, "1 news 0 8 0", "1 news 1 8 00", "0 else"),
    "race.seed": lines(SMALL, "openmoo2-last-race 1", "picture 3", "picks" + " 0" * 31, "name Mine"),
    "hall.seed": bytes([SMALL, 0x82]) + bytes(451),
    "display.seed": lines(SMALL, "state = window", "maximized = false", "monitor = One", "monitor_place = 0 0 1920 1080", "window = 10 10 800 600", "resolution = auto"),
    "rules.seed": lines(RULES, "openmoo2-rules 1", "ruleset own", "value a.b -3", "table a.c 2 2", "  1 2", "  3 4"),
    "rules-large.seed": lines(RULES, "openmoo2-rules 1", "ruleset own", "table a.c 4096 4096", "  1"),
}
SETTINGS_TEXT = """# mine
[sound]
music_volume = 7
[gameplay]
skip_intro = true
save_dir = D:/Games/M\u00fcller
build_list = every | 5 9 trade | First
build_list = none | | Second
[somewhere]
unknown = 3
; end
"""
SETTINGS = {
    "utf-8.seed": SETTINGS_TEXT.encode(),
    "windows-1252.seed": SETTINGS_TEXT.encode("cp1252"),
    "mixed.seed": b"# \xc3\xa4\nsave_dir = M\xfcller\n",
    "utf-16.seed": b"\xff\xfe" + SETTINGS_TEXT.encode("utf-16-le"),
    "utf-16-big.seed": b"\xfe\xff" + SETTINGS_TEXT.encode("utf-16-be"),
    "half-pair.seed": b"\xff\xfe" + b"a\x00\x00\xd8b\x00",
    "old-mac.seed": SETTINGS_TEXT.replace("\n", "\r").encode(),
    "old-form.seed": b"music_volume = 30\nskip_intro = true\nodd line\nmusic_volume = 40\n",
    "no-text.seed": bytes(16),
}


def piece(kind, body):
    """One piece of a PNG file."""
    return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))


def png(width, height, colour, rows, palette=b""):
    """A whole PNG file."""
    out = b"\x89PNG\r\n\x1a\n" + piece(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, colour, 0, 0, 0))
    return out + (piece(b"PLTE", palette) if palette else b"") + piece(b"IDAT", zlib.compress(rows, 9)) + piece(b"IEND", b"")


STREAM, REPAIRED = 0, 1
PNG = {
    "stream-fixed.seed": bytes([STREAM]) + zlib.compress(b"abc" * 5, 9),
    "stream-own-codes.seed": bytes([STREAM]) + zlib.compress(bytes((i * i) % 23 for i in range(600)), 9),
    "stream-stored.seed": bytes([STREAM]) + zlib.compress(bytes(range(40)), 0),
    "grey.seed": bytes([REPAIRED]) + png(4, 2, 0, b"\x00\x01\x02\x03\x04\x01\x01\x01\x01\x01"),
    "rgb.seed": bytes([REPAIRED]) + png(2, 3, 2, b"\x02" + bytes(6) + b"\x03" + bytes(6) + b"\x04" + bytes(6)),
    "palette.seed": bytes([REPAIRED]) + png(3, 1, 3, b"\x00\x00\x01\x02", bytes(range(9))),
    "rgba.seed": bytes([REPAIRED]) + png(1, 1, 6, b"\x00\x10\x20\x30\x40"),
    "huge.seed": bytes([REPAIRED]) + png(8192, 8192, 2, bytes(100)),
}


def main():
    """Writes the seed files."""
    for folder, seeds in (("links", LINKS), ("lines", LINES), ("settings", SETTINGS), ("png", PNG)):
        out = Path(__file__).resolve().parent / f"{folder}-seeds"
        out.mkdir(exist_ok=True)
        for name, data in seeds.items():
            (out / name).write_bytes(data)
        print(f"{folder}: {len(seeds)} seeds, {sum(map(len, seeds.values()))} bytes")


if __name__ == "__main__":
    main()
