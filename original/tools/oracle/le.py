# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Own reader of the LE program inside the DOS/4G-bound MOO2 EXE: objects at their linear addresses, fixups applied.

Pure Python (no Unicorn). Same header layout as original/tools/exediff.py; the game bytes only live in memory.
Only fixups to internal objects are supported (the game has none to imports); source types 32-bit offset (7),
16-bit offset (5), 16-bit selector (2, left unchanged: flat model) and self-relative 32-bit (8) are applied.
"""
from __future__ import annotations

import logging
import re
import struct
from dataclasses import dataclass, field

log = logging.getLogger("oracle.le")

BW_DATA_BASE = 0x26654  # start of the BW kernel part in the DOS/4G bound EXE (docs/re/ghidra.md)
LE_PATTERN = re.compile(rb"LE\x00\x00\x00\x00\x00\x00[\x02\x03]\x00\x01\x00")


class LEError(RuntimeError):
    """The file is not a readable LE program."""
    pass


@dataclass
class LEObject:
    """One object of the program with its linear address and bytes."""
    number: int          # 1-based, as in fixups and debug info
    base: int            # linear address
    vsize: int
    flags: int
    image: bytearray = field(repr=False)   # vsize bytes, fixups applied (bss zero filled)

    @property
    def executable(self) -> bool:
        return bool(self.flags & 0x4)


@dataclass
class LEImage:
    """The loaded program: objects, entry point and fixup counts."""
    objects: list[LEObject]
    entry: int
    fixup_count: int
    skipped_fixups: int


def load_le(data: bytes, bw_base: int = BW_DATA_BASE) -> LEImage:
    """Parse the first LE header in `data` (bw_base: file offset the header's data-page offset counts from)."""
    m = LE_PATTERN.search(data)
    if not m:
        raise LEError("no LE header found")
    off = m.start()

    def u32(o: int) -> int:
        return struct.unpack_from("<I", data, off + o)[0]

    npages, eip_obj, eip, ps, lastbytes = u32(0x14), u32(0x18), u32(0x1C), u32(0x28), u32(0x2C)
    objtab, nobj, fixpagetab, fixrec, datapages = u32(0x40), u32(0x44), u32(0x68), u32(0x6C), u32(0x80)
    raw_objs = [struct.unpack_from("<6I", data, off + objtab + 24 * i) for i in range(nobj)]
    pbase = bw_base + datapages
    if pbase + (npages - 1) * ps + lastbytes > len(data):
        raise LEError(f"LE data pages run past the file ({pbase:#x}+{npages} pages, file {len(data):#x} bytes)")
    raw = b"".join(data[pbase + i * ps: pbase + (i + 1) * ps] if i < npages - 1
                   else data[pbase + i * ps: pbase + i * ps + lastbytes] for i in range(npages))
    raw = bytearray(raw)
    # page-stream offset of every object (object page index is 1-based, pages are contiguous per object)
    starts = [(pgi - 1) * ps for (_vs, _base, _fl, pgi, _np, _r) in raw_objs]
    objs = []
    for i, (vs, base, flags, pgi, np_, _r) in enumerate(raw_objs):
        img = bytearray(vs)
        chunk = raw[starts[i]: starts[i] + min(np_ * ps, vs)]
        img[:len(chunk)] = chunk
        objs.append(LEObject(i + 1, base, vs, flags, img))

    def locate(lin: int) -> tuple[LEObject, int] | None:
        """Object and offset of a linear address, or None."""
        for i, ob in enumerate(objs):
            if starts[i] <= lin < starts[i] + raw_objs[i][4] * ps:
                return ob, lin - starts[i]
        return None

    fpt = [u32(fixpagetab + 4 * i) for i in range(npages + 1)]
    count = skipped = 0
    for p in range(npages):
        o, e = off + fixrec + fpt[p], off + fixrec + fpt[p + 1]
        while o < e:
            stype, flags = data[o], data[o + 1]
            so = struct.unpack_from("<h", data, o + 2)[0]
            o += 4
            if flags & 3 or stype & 0x20 or stype & 0x10:
                raise LEError(f"unsupported fixup (source {stype:#x}, flags {flags:#x}) on page {p}")
            tobj = struct.unpack_from("<H", data, o)[0] if flags & 0x40 else data[o]
            o += 2 if flags & 0x40 else 1
            if stype & 0xF == 2:                      # selector: nothing to write in a flat model
                skipped += 1
                continue
            toff = struct.unpack_from("<I", data, o)[0] if flags & 0x10 else struct.unpack_from("<H", data, o)[0]
            o += 4 if flags & 0x10 else 2
            if not 1 <= tobj <= len(objs):
                raise LEError(f"fixup on page {p} targets object {tobj}, only {len(objs)} exist")
            target = objs[tobj - 1].base + toff
            loc = locate(p * ps + so)
            if loc is None:
                skipped += 1
                continue
            ob, lo = loc
            kind = stype & 0xF
            if kind == 7:
                struct.pack_into("<I", ob.image, lo, target & 0xFFFFFFFF)
            elif kind == 5:
                struct.pack_into("<H", ob.image, lo, target & 0xFFFF)
            elif kind == 8:
                struct.pack_into("<I", ob.image, lo, (target - (ob.base + lo + 4)) & 0xFFFFFFFF)
            else:
                raise LEError(f"unsupported fixup source type {kind} on page {p}")
            count += 1
    log.debug("LE at %#x: %d objects, %d fixups applied, %d skipped", off, len(objs), count, skipped)
    return LEImage(objs, objs[eip_obj - 1].base + eip, count, skipped)


def load_exe(path: str) -> LEImage:
    """Reads and loads the EXE."""
    with open(path, "rb") as f:
        return load_le(f.read())
