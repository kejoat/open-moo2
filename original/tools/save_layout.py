# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Where the original's globals lie in a 1.31 save file (docs/re/formats/save.md): the one place for these offsets (#1026).

    save_offset(0x191CB0)      -> 0x102, the difficulty
    save_offset(0x1920E0)      -> KeyError: the winner of the council is in no save

The file is the header with the settings block, the tables (each after its u16 count) and then a list of globals in the
order of the load routine. There is no fixed distance between an address and its place in the file: the settings have one,
every table another, and in the list behind the ships each global stands where the ones before it end. Standard library
only, so the case writers can use it without the emulator.
"""
from __future__ import annotations

# name: (file offset of the first record, record size, records, pointer global, count global, file offset of count)
TABLES = {
    "colony": (0x25D, 0x169, 250, 0x18AB18, 0x191996, 0x25B),
    "planet": (0x162E9, 0x11, 360, 0x18B0D4, 0x1919A2, 0x162E7),
    "star": (0x17AD3, 0x71, 72, 0x18B06C, 0x19199A, 0x17AD1),
    "leader": (0x19A9B, 0x3B, 67, 0x18B0DC, None, None),
    "player": (0x1AA0E, 0xEA9, 8, 0x18FF98, 0x191998, 0x1AA0C),
    "ship": (0x21F58, 0x81, 500, 0x18FF9C, 0x191994, 0x21F56),
}
# globals read after the ship table, in file order: (linear address or "nebula", size)
TAIL = [(0x18AFDC, 0x8C), (0x1912E8, 10), (0x19199C, 2), (0x1919A0, 2), (0x19197C, 2), (0x191F0A, 1),
        (0x191A0C, 2), (0x191A0A, 2), (0x1919F0, 2), ("nebula", 0x14), (0x191F0D, 1), (0x175634, 0xC),
        (0x1A3502, 2), (0x1A314C, 0x3B6), (0x1A350D, 1), (0x1A3124, 8), (0x1A3504, 9), (0x192BA4, 9 * 0x24),
        (0x1A2414, 0x12 * 100), (0x1A240C, 8), (0x1A2B24, 8), (0x1A2B1C, 8), (0x1A350F, 1), (0x1A350E, 1),
        (0x1920E2, 2), (0x1920E4, 2), (0x19194A, 2), (0x1919B6, 2), (0x1919E4, 2), (0x192CE8, 4), (0x192CEC, 2),
        (0x191174, 0x42), (0x191992, 2), (0x19198C, 2), (0x191990, 2)]
TAIL_START = 0x31B4C
SETTINGS_FILE, SETTINGS_LIVE, SETTINGS_SIZE = 0x2E, 0x191BDC, 0x229
HEADER = {0x18AFD8: (0x29, 4), 0x191F3A: (0x2D, 1), 0x1B1E34: (0x257, 4)}   # stardate x 10, game mode, generator state

TAIL_OFF: dict = {}                             # file offset of every entry of TAIL
_off = TAIL_START
for _dest, _size in TAIL:
    TAIL_OFF[_dest] = _off
    _off += _size


def save_offset(address: int) -> int:
    """The place of a global (or of a byte inside one) in the save file; KeyError when a save does not hold it."""
    if SETTINGS_LIVE <= address < SETTINGS_LIVE + SETTINGS_SIZE:
        return SETTINGS_FILE + address - SETTINGS_LIVE
    for start, (off, size) in HEADER.items():
        if start <= address < start + size:
            return off + address - start
    for _off, _size, _n, _ptr, count, count_off in TABLES.values():
        if count is not None and count <= address < count + 2:
            return count_off + address - count
    for dest, size in TAIL:
        if dest != "nebula" and dest <= address < dest + size:
            return TAIL_OFF[dest] + address - dest
    raise KeyError(f"the global {address:#x} is in no save")


# what the case writers read
SEED_OFFSET, STARDATE_OFFSET, MODE_OFFSET = (save_offset(a) for a in (0x1B1E34, 0x18AFD8, 0x191F3A))
STAR_COUNT_OFFSET, EVENTS_OFFSET = save_offset(0x19199A), save_offset(0x192BA4)
OPT_EVENTS, OPT_INVADERS, OPT_DIFFICULTY, OPT_GALAXY, OPT_TACTICAL_OFF, OPT_CIV = (
    save_offset(a) for a in (0x191BDE, 0x191CAF, 0x191CB0, 0x191CB2, 0x191CB4, 0x191CB5))
COUNCIL_SESSION, COUNCIL_NEXT_TURN = save_offset(0x1920E2), save_offset(0x1920E4)
