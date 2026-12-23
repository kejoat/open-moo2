# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Put a 1.31 save into the oracle's memory the way the original's load routine does (#68).

    o = Oracle.from_exe(exe)
    st = SaveState(o, save_bytes)      # tables on a heap, pointer and count globals set, tail globals filled
    st.colony_addr(5), st.read_table("colony")

The read order of the load routine is the file layout: header, then the tables (each after a u16 count, except the
leaders), then a list of globals after the ship table. Only the settings bytes the load routine copies into the live
settings are copied (difficulty and its neighbours). The load fix-ups that touch the economy are applied too (old
research field moved, per-player bytes +0x897.. set to 0xFF). Nothing of the save leaves the process.
"""
from __future__ import annotations

import struct

from .emu import Oracle

HEAP_BASE = 0x4000000
# name: (file offset of the first record, record size, records, pointer global, count global, file offset of count)
TABLES = {
    "colony": (0x25D, 0x169, 250, 0x18AB18, 0x191996, 0x25B),
    "planet": (0x162E9, 0x11, 360, 0x18B0D4, 0x1919A2, 0x162E7),
    "star": (0x17AD3, 0x71, 72, 0x18B06C, 0x19199A, 0x17AD1),
    "leader": (0x19A9B, 0x3B, 67, 0x18B0DC, None, None),
    "player": (0x1AA0E, 0xEA9, 8, 0x18FF98, 0x191998, 0x1AA0C),
    "ship": (0x21F58, 0x81, 500, 0x18FF9C, 0x191994, 0x21F56),
}
NEBULA_PTR = 0x18B068
# globals read after the ship table, in file order: (linear address or "nebula", size)
TAIL = [(0x18AFDC, 0x8C), (0x1912E8, 10), (0x19199C, 2), (0x1919A0, 2), (0x19197C, 2), (0x191F0A, 1),
        (0x191A0C, 2), (0x191A0A, 2), (0x1919F0, 2), ("nebula", 0x14), (0x191F0D, 1), (0x175634, 0xC),
        (0x1A3502, 2), (0x1A314C, 0x3B6), (0x1A350D, 1), (0x1A3124, 8), (0x1A3504, 9), (0x192BA4, 9 * 0x24),
        (0x1A2414, 0x12 * 100), (0x1A240C, 8), (0x1A2B24, 8), (0x1A2B1C, 8), (0x1A350F, 1), (0x1A350E, 1),
        (0x1920E2, 2), (0x1920E4, 2), (0x19194A, 2), (0x1919B6, 2), (0x1919E4, 2), (0x192CE8, 4), (0x192CEC, 2),
        (0x191174, 0x42), (0x191992, 2), (0x19198C, 2), (0x191990, 2)]
TAIL_START = 0x31B4C
SETTINGS_FILE, SETTINGS_LIVE = 0x2E, 0x191BDC
SETTINGS_COPIED = [0x191BDE] + list(range(0x191CAF, 0x191CB7))   # bytes the load routine copies


class SaveState:
    """Loads the tables of a save into the oracle and points the original's globals at them."""
    def __init__(self, o: Oracle, save: bytes):
        self.o = o
        self.base: dict[str, int] = {}
        addr = HEAP_BASE
        for name, (fo, size, n, ptr, cnt, cnt_off) in TABLES.items():
            span = (size * n + 0xFFF) // 0x1000 * 0x1000
            o.map(addr, b"", span)
            o.w32(ptr, addr)
            self.base[name] = addr
            addr += span + 0x1000          # a gap page catches reads before or after a table
        self.nebula = addr
        o.map(self.nebula, b"", 0x1000)
        o.w32(NEBULA_PTR, self.nebula)
        self.load(save)

    def load(self, save: bytes) -> None:
        """(Re)load all save data into the mapped tables and globals."""
        o = self.o
        self.save = save
        for name, (fo, size, n, ptr, cnt, cnt_off) in TABLES.items():
            o.write(self.base[name], save[fo:fo + size * n])
            if cnt:
                o.w16(cnt, struct.unpack_from("<H", save, cnt_off)[0])
        off = TAIL_START
        for dest, size in TAIL:
            o.write(self.nebula if dest == "nebula" else dest, save[off:off + size])
            off += size
        o.w32(0x18AFD8, struct.unpack_from("<I", save, 0x29)[0])
        o.write(0x191F3A, save[0x2D:0x2E])
        for a in SETTINGS_COPIED:
            o.write(a, save[SETTINGS_FILE + a - SETTINGS_LIVE:SETTINGS_FILE + a - SETTINGS_LIVE + 1])
        self._load_fixups()

    def _load_fixups(self) -> None:
        """Converts the fields of the player records that the original's load routine changes."""
        o, p = self.o, self.base["player"]
        for i in range(8):
            rec = p + i * 0xEA9
            old = o.r16(rec + 0x2E)
            if old:
                o.w16(rec + 0x2E, 0)
                o.w32(rec + 0x1EB, old)
        n = o.r16(0x191998)
        for i in range(n):
            for k in range(n):
                o.write(p + i * 0xEA9 + 0x897 + k, b"\xff")

    def addr(self, table: str, index: int) -> int:
        """Address of record "index" of a table."""
        return self.base[table] + index * TABLES[table][1]

    def read_table(self, table: str) -> bytes:
        """All bytes of a table from the emulated memory."""
        _, size, n, *_ = TABLES[table]
        return self.o.read(self.base[table], size * n)

    def write_table(self, table: str, data: bytes) -> None:
        """Writes a table back into the emulated memory."""
        self.o.write(self.base[table], data)
