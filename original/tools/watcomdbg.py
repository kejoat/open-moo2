#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Read the Watcom debugging information appended to a DOS/4G executable (own code, Python 3 stdlib only).

Usage (`py -3 -I original/tools/watcomdbg.py EXE [options]`):
    EXE --summary             counts per kind of information (default when no other output is chosen)
    EXE --json                the whole parse as JSON on stdout (with --summary: only the statistics)
    EXE --csv OUT             symbol list: one row per global symbol (and per local routine/static not in the
                              global list), with the linear address as Ghidra shows it
    EXE --lines-csv OUT       line number table: address, module, source file, line
    --end-offset N            the debug block ends at file offset N (more data follows it, as in the community
                              1.50 EXE: N = 2644842); default: the end of the file
    --verbose                 debug logging on stderr

Format: Watcom debugging information version 3 (master header signature 0x8386 in the last 14 bytes of the file),
as written by the Watcom/Open Watcom linker; described in own words in docs/re/watcom-debug-info.md. The symbol
names come from the game, so --csv/--lines-csv only write outside a git checkout or under its git-ignored local/.

Addresses: a global's (segment, offset) is unrelocated as in the linker map; for a flat LE program the segment is
the LE object number, so the linear address is the object's base from the EXE's own object table plus the offset.

Exit codes: 0 ok, 1 the file carries no Watcom debug information, 2 malformed input or usage/IO error.
"""
from __future__ import annotations

import argparse
import csv
import json
import logging
import re
import struct
import sys
from collections import Counter
from dataclasses import asdict, dataclass, field
from pathlib import Path

log = logging.getLogger("watcomdbg")

SIGNATURE = 0x8386
SUPPORTED_EXE_MAJOR = 3
MASTER = struct.Struct("<HBBBBHHI")  # signature, exe major/minor, obj major/minor, lang_size, segment_size, debug_size
SECTION = struct.Struct("<IIIIH")  # mod_offset, gbl_offset, addr_offset, section_size, section_id
DEMAND = struct.Struct("<IH")  # link table offset (from the section start), number of blocks
GLOBAL = struct.Struct("<IHHB")  # offset, segment, module index, kind (then a length-prefixed name)
SEG_INFO = struct.Struct("<IHH")  # segment start offset, segment, count (bit 15: non-section data)
ADDR_INFO = struct.Struct("<IH")  # size, module index
LINE_SEG = struct.Struct("<IH")  # offset of the addr_info entry in the address class, number of lines
LINE = struct.Struct("<HI")  # line number, code offset from the start of the module's address range

GBL_STATIC, GBL_DATA, GBL_CODE = 0x01, 0x02, 0x04
DEMAND_KINDS = ("locals", "types", "lines")

REGISTERS = ["AL", "AH", "BL", "BH", "CL", "CH", "DL", "DH", "AX", "BX", "CX", "DX", "SI", "DI", "BP", "SP",
             "CS", "SS", "DS", "ES"] + [f"ST{i}" for i in range(8)] + \
            ["EAX", "EBX", "ECX", "EDX", "ESI", "EDI", "EBP", "ESP", "FS", "GS"]

# local symbol record codes (class in the high nibble, subclass in the low nibble)
SYM_NAMES = {0x10: "module", 0x11: "local", 0x12: "module386", 0x13: "module_loc", 0x20: "block",
             0x21: "near_rtn", 0x22: "far_rtn", 0x23: "block386", 0x24: "near_rtn386", 0x25: "far_rtn386",
             0x26: "member_scope", 0x30: "add_prev_seg", 0x31: "set_base", 0x32: "set_base386"}
# type record codes; None = record without its own type index (constants, fields, continuations, table markers)
TYPE_NAMES = {0x10: "scalar", 0x11: "scope", 0x12: "name", 0x13: "cue_table", 0x14: "eof",
              0x20: "array_byte", 0x21: "array_word", 0x22: "array_long", 0x23: "array_type", 0x24: "array_desc",
              0x25: "array_desc386", 0x30: "range_byte", 0x31: "range_word", 0x32: "range_long",
              0x40: "ptr_near", 0x41: "ptr_far", 0x42: "ptr_huge", 0x43: "ptr_near_deref", 0x44: "ptr_far_deref",
              0x45: "ptr_huge_deref", 0x46: "ptr_near386", 0x47: "ptr_far386", 0x48: "ptr_near386_deref",
              0x49: "ptr_far386_deref", 0x50: "enum", 0x51: "enum_const_byte", 0x52: "enum_const_word",
              0x53: "enum_const_long", 0x60: "struct", 0x61: "field_byte", 0x62: "field_word", 0x63: "field_long",
              0x64: "bit_byte", 0x65: "bit_word", 0x66: "bit_long", 0x67: "field_class", 0x68: "bit_class",
              0x69: "inherit_class", 0x70: "proc_near", 0x71: "proc_far", 0x72: "proc_near386",
              0x73: "proc_far386", 0x74: "proc_ext_parms", 0x80: "char_byte", 0x81: "char_word", 0x82: "char_long",
              0x83: "char_ind", 0x84: "char_ind386", 0x85: "char_ind_loc"}
UNCOUNTED_TYPES = {0x13, 0x14, 0x51, 0x52, 0x53, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x74}
SCALAR_CLASSES = ("int", "unsigned", "float", "void", "complex")


class WatcomDbgError(Exception):
    """Malformed or unsupported input; the message names the file offset and the values involved."""


class NoDebugInfo(WatcomDbgError):
    """The file does not end in a Watcom debug master header."""


class _Reader:
    """Little-endian cursor over data[pos:end]; every overrun raises with the record context."""

    def __init__(self, data: bytes, pos: int, end: int, what: str):
        self.data, self.pos, self.end, self.what = data, pos, end, what

    def need(self, n: int) -> None:
        """WatcomDbgError when fewer than n bytes are left."""
        if self.pos + n > self.end:
            raise WatcomDbgError(f"{self.what}: needs {n} byte(s) at file offset {self.pos:#x}, "
                                 f"only {self.end - self.pos} left before {self.end:#x}")

    def unpack(self, fmt: str):
        """Reads one struct format and moves on."""
        size = struct.calcsize(fmt)
        self.need(size)
        v = struct.unpack_from(fmt, self.data, self.pos)
        self.pos += size
        return v if len(v) > 1 else v[0]

    def u8(self) -> int:
        return self.unpack("<B")

    def index(self) -> int:
        """Type index: one byte below 0x80, else two bytes, high byte first with bit 7 set."""
        b = self.u8()
        return ((b & 0x7F) << 8) | self.u8() if b & 0x80 else b

    def pstr(self) -> str:
        """String with a length byte in front."""
        n = self.u8()
        self.need(n)
        s = self.data[self.pos:self.pos + n].decode("latin-1")
        self.pos += n
        return s

    def rest_str(self) -> str:
        """The rest of the range as string."""
        s = self.data[self.pos:self.end].decode("latin-1")
        self.pos = self.end
        return s

    def left(self) -> int:
        return self.end - self.pos


# ---------------------------------------------------------------------------------------------------------- data


@dataclass
class MasterHeader:
    """Header at the very end of the file that describes the debug information."""
    signature: int
    exe_major: int
    exe_minor: int
    obj_major: int
    obj_minor: int
    lang_size: int
    segment_size: int
    debug_size: int


@dataclass
class Demand:
    """Where one module's table of one kind lies in a section."""
    offset: int  # offset of the first link table entry, from the section start
    entries: int


@dataclass
class Module:
    """One source module and its tables."""
    index: int
    name: str  # source path as given to the compiler
    language: str
    locals: Demand
    types: Demand
    lines: Demand


@dataclass
class GlobalSymbol:
    """A public or static symbol with its address."""
    name: str
    segment: int
    offset: int
    module: int
    kind: int  # GBL_* bits
    address: int | None = None  # linear address (object base + offset), None if the segment has no LE object

    @property
    def is_code(self) -> bool:
        return bool(self.kind & GBL_CODE)

    @property
    def is_data(self) -> bool:
        return bool(self.kind & GBL_DATA)

    @property
    def is_static(self) -> bool:
        return bool(self.kind & GBL_STATIC)


@dataclass
class AddrRange:
    """Which module a piece of a segment belongs to."""
    segment: int
    offset: int  # start offset of the module's piece of the segment
    size: int
    module: int
    info_offset: int  # offset of this addr_info entry inside the address class (line segments point here)
    non_section: bool = False
    address: int | None = None


@dataclass
class Routine:
    """A routine or block with address, size and register parameters."""
    module: int
    name: str
    kind: str  # SYM_NAMES value of the record (near_rtn386, block386, ...)
    segment: int
    offset: int
    size: int
    record_offset: int  # offset of the record inside the module's locals block (parents refer to it)
    parent: int = 0  # record offset of the enclosing block, 0 = none
    prologue: int = 0
    epilogue: int = 0
    ret_addr_offset: int = 0
    type_index: int = 0
    return_loc: str = ""
    params: list[str] = field(default_factory=list)  # register parameters, in order
    address: int | None = None


@dataclass
class LocalSymbol:
    """A variable of a module or routine with its location."""
    module: int
    name: str
    kind: str  # module / module386 / module_loc / local
    type_index: int
    location: str  # decoded location expression, or segment:offset for static storage
    scope: int = -1  # record offset of the enclosing routine/block, -1 = module level
    segment: int | None = None
    offset: int | None = None
    address: int | None = None


@dataclass
class TypeRecord:
    """One type record."""
    module: int
    index: int  # 0 for records without an own index (fields, enum constants, table markers)
    code: int
    kind: str
    values: dict
    name: str = ""
    members: list[dict] = field(default_factory=list)  # struct fields / enum constants / extra parameters


@dataclass
class LineEntry:
    """Address of a source line."""
    module: int
    line: int
    segment: int
    offset: int  # segment offset (module range start + code offset)
    file: str = ""
    address: int | None = None


@dataclass
class Section:
    """One section of the debug information with its tables."""
    file_offset: int
    section_id: int
    size: int
    mod_offset: int
    gbl_offset: int
    addr_offset: int
    modules: list[Module] = field(default_factory=list)
    globals: list[GlobalSymbol] = field(default_factory=list)
    ranges: list[AddrRange] = field(default_factory=list)
    routines: list[Routine] = field(default_factory=list)
    locals: list[LocalSymbol] = field(default_factory=list)
    types: list[TypeRecord] = field(default_factory=list)
    lines: list[LineEntry] = field(default_factory=list)
    includes: dict[int, list[str]] = field(default_factory=dict)  # module -> source files of its cue table
    cues: dict[int, list] = field(default_factory=dict)  # module -> (cue, file number, line, column) entries


@dataclass
class LEObject:
    """Object of the LE program (to turn segment:offset into linear addresses)."""
    number: int
    base: int
    size: int
    flags: int


@dataclass
class DebugInfo:
    """Everything read from the file."""
    file_size: int
    header: MasterHeader
    start: int  # file offset of the debug information (= size of the program part)
    languages: list[str]
    segments: list[int]
    sections: list[Section]
    objects: list[LEObject]

    def linear(self, segment: int, offset: int) -> int | None:
        """Linear address of segment:offset, or None for an unknown segment."""
        for o in self.objects:
            if o.number == segment:
                return o.base + offset
        return None


# ------------------------------------------------------------------------------------------------------- parsing


LE_PATTERN = re.compile(rb"LE\x00\x00\x00\x00\x00\x00[\x02\x03]\x00\x01\x00")  # LE, little endian, 386+, OS/2 type


def read_le_objects(data: bytes, limit: int) -> list[LEObject]:
    """Object table of the LE program in data[:limit] (bound DOS/4G EXEs hide it behind the extender stub)."""
    off = None
    if data[:2] == b"MZ" and len(data) >= 0x40:
        lfanew = struct.unpack_from("<I", data, 0x3C)[0]
        if lfanew + 0x48 <= limit and data[lfanew:lfanew + 2] == b"LE":
            off = lfanew
    if off is None:
        m = LE_PATTERN.search(data, 0, limit)
        if not m:
            log.warning("no LE header in the program part: linear addresses stay empty")
            return []
        off = m.start()
    objtab, nobj = struct.unpack_from("<II", data, off + 0x40)
    objs = []
    for i in range(nobj):
        p = off + objtab + 24 * i
        if p + 24 > limit:
            raise WatcomDbgError(f"LE object table entry {i + 1} at {p:#x} runs past the program part ({limit:#x})")
        vsize, base, flags = struct.unpack_from("<III", data, p)
        objs.append(LEObject(i + 1, base, vsize, flags))
    log.debug("LE header at %#x, %d objects: %s", off, nobj, ", ".join(f"{o.number}@{o.base:#x}+{o.size:#x}" for o in objs))
    return objs


def parse(data: bytes, end_offset: int | None = None) -> DebugInfo:
    """Parse the whole debug information of an executable image. `end_offset`: file offset where the debug block
    ends, for files that carry more data after it (the community 1.50 EXE appends its extension there); default:
    the end of the file. Offsets in the result stay file offsets."""
    if end_offset is not None:
        if not 0 < end_offset <= len(data):
            raise WatcomDbgError(f"end offset {end_offset} lies outside the file (1..{len(data)} bytes)")
        data = data[:end_offset]
    where = f"the {MASTER.size} bytes before offset {len(data)}" if end_offset is not None else f"last {MASTER.size} bytes"
    if len(data) < MASTER.size:
        raise NoDebugInfo(f"file has {len(data)} bytes, too short for a debug master header ({MASTER.size})")
    hdr = MasterHeader(*MASTER.unpack_from(data, len(data) - MASTER.size))
    if hdr.signature != SIGNATURE:
        raise NoDebugInfo(f"no Watcom debug information: {where} start with {hdr.signature:#06x}, expected "
                          f"{SIGNATURE:#06x}" + ("" if end_offset is not None else
                                                 " (if other data follows the debug block, pass --end-offset)"))
    if hdr.exe_major != SUPPORTED_EXE_MAJOR:
        raise WatcomDbgError(f"debug format version {hdr.exe_major}.{hdr.exe_minor} not supported "
                             f"(this reader knows {SUPPORTED_EXE_MAJOR}.x)")
    if not MASTER.size + hdr.lang_size + hdr.segment_size <= hdr.debug_size <= len(data):
        raise WatcomDbgError(f"debug_size {hdr.debug_size} does not fit the file ({len(data)} bytes) with "
                             f"lang_size {hdr.lang_size} and segment_size {hdr.segment_size}")
    start = len(data) - hdr.debug_size
    end = len(data) - MASTER.size
    log.debug("debug info %d bytes at %#x, version %d.%d / obj %d.%d", hdr.debug_size, start, hdr.exe_major,
              hdr.exe_minor, hdr.obj_major, hdr.obj_minor)
    p = start
    languages = data[p:p + hdr.lang_size].rstrip(b"\0").decode("latin-1").split("\0") if hdr.lang_size else []
    lang_at = {}  # language table offset -> name (modules refer to their language by offset)
    o = 0
    for name in languages:
        lang_at[o] = name
        o += len(name) + 1
    p += hdr.lang_size
    if hdr.segment_size % 2:
        raise WatcomDbgError(f"segment table size {hdr.segment_size} is odd (expected 16-bit entries)")
    segments = list(struct.unpack_from(f"<{hdr.segment_size // 2}H", data, p))
    p += hdr.segment_size
    objects = read_le_objects(data, start)
    info = DebugInfo(len(data), hdr, start, languages, segments, [], objects)
    while p < end:
        info.sections.append(_parse_section(data, p, end, lang_at, info))
        p += info.sections[-1].size
    if p != end:
        raise WatcomDbgError(f"sections end at {p:#x}, but the master header starts at {end:#x}")
    return info


def _parse_section(data: bytes, base: int, end: int, lang_at: dict, info: DebugInfo) -> Section:
    """Reads one section with its modules, globals and address map."""
    if base + SECTION.size > end:
        raise WatcomDbgError(f"section header at {base:#x} runs past the master header at {end:#x}")
    mod, gbl, addr, size, sid = SECTION.unpack_from(data, base)
    if not (SECTION.size <= mod <= gbl <= addr <= size and base + size <= end):
        raise WatcomDbgError(f"section at {base:#x}: offsets out of order or too large: mod {mod:#x}, "
                             f"gbl {gbl:#x}, addr {addr:#x}, size {size:#x}, room {end - base:#x}")
    sec = Section(base, sid, size, mod, gbl, addr)
    r = _Reader(data, base + mod, base + gbl, f"module info of section {sid}")
    while r.left():
        lang_off = r.unpack("<H")
        dem = [Demand(*r.unpack("<IH")) for _ in DEMAND_KINDS]
        name = r.pstr()
        sec.modules.append(Module(len(sec.modules), name, lang_at.get(lang_off, f"lang@{lang_off}"), *dem))
    r = _Reader(data, base + gbl, base + addr, f"global symbols of section {sid}")
    while r.left():
        off, seg, mi, kind = r.unpack("<IHHB")
        g = GlobalSymbol(r.pstr(), seg, off, mi, kind, info.linear(seg, off))
        if mi >= len(sec.modules):
            raise WatcomDbgError(f"global {g.name!r} at {r.pos:#x} names module {mi}, only {len(sec.modules)} exist")
        sec.globals.append(g)
    r = _Reader(data, base + addr, base + size, f"address info of section {sid}")
    while r.left():
        seg_start, seg, num = r.unpack("<IHH")
        acc = seg_start
        for _ in range(num & 0x7FFF):
            info_off = r.pos - (base + addr)
            sz, mi = r.unpack("<IH")
            sec.ranges.append(AddrRange(seg, acc, sz, mi, info_off, bool(num & 0x8000), info.linear(seg, acc)))
            acc += sz
    log.debug("section %d at %#x: %d modules, %d globals, %d address ranges", sid, base, len(sec.modules),
              len(sec.globals), len(sec.ranges))
    by_info = {a.info_offset: a for a in sec.ranges}
    for m in sec.modules:
        for blk in _blocks(data, base, m.locals, m, "locals"):
            _parse_locals(data, blk, m.index, sec, info)
        for blk in _blocks(data, base, m.types, m, "types"):
            _parse_types(data, blk, m.index, sec)
        for blk in _blocks(data, base, m.lines, m, "lines"):
            _parse_lines(data, blk, m.index, sec, by_info, info)
    return sec


def _blocks(data: bytes, base: int, dem: Demand, m: Module, what: str):
    """(start, end) file offsets of the demand-loaded blocks; block size = next link entry - this entry."""
    for i in range(dem.entries):
        p = base + dem.offset + 4 * i
        a, b = struct.unpack_from("<II", data, p)
        if not a <= b:
            raise WatcomDbgError(f"module {m.index} {what} link {i} at {p:#x}: block {a:#x}..{b:#x} not ascending")
        yield base + a, base + b


# location expressions -------------------------------------------------------------------------------------------


def _reg(n: int) -> str:
    """Register name of a register number."""
    return REGISTERS[n] if n < len(REGISTERS) else f"reg{n}"


def read_location(r: _Reader) -> str:
    """Decode a location expression: one entry, or (first byte >= 0x80) a list of first-0x80 bytes."""
    first = r.u8()
    if first == 0:
        return ""  # no location (written for routines without a return value)
    if first < 0x80:
        r.pos -= 1
        return _loc_entry(r)
    sub = _Reader(r.data, r.pos, r.pos + first - 0x80, r.what)
    sub.need(first - 0x80)
    ops = []
    while sub.left():
        ops.append(_loc_entry(sub))
    r.pos = sub.end
    return " ".join(ops)


def _loc_entry(r: _Reader) -> str:
    """One location expression (where a variable lives) as text."""
    op = r.u8()
    cls, sub = op >> 4, op & 0xF
    if cls == 1 and sub <= 2:
        off = r.unpack(("<b", "<h", "<i")[sub])
        return f"[EBP{off:+#x}]".replace("+-", "-")
    if cls == 2:
        if sub == 0:
            off, seg = r.unpack("<HH")
            return f"addr {seg}:{off:#x}"
        if sub == 1:
            off, seg = r.unpack("<IH")
            return f"addr {seg}:{off:#x}"
        if sub in (2, 3, 4):
            return f"const {r.unpack(('<b', '<h', '<i')[sub - 2])}"
    if cls == 3:
        regs = [_reg(r.u8()) for _ in range(sub + 1)]
        return ":".join(reversed(regs))  # listed low-order first; shown high:low
    if cls == 4:
        return _reg(sub)
    if cls == 5 and sub <= 3:
        regs = [_reg(r.u8()) for _ in range(2 if sub & 1 else 1)]
        return f"{('caller', 'callee')[sub >> 1]}_alloc({':'.join(regs)})"
    if cls == 6 and sub <= 0xB:
        names = ("ind2", "ind4", "ind_addr286", "ind_addr386", "zeb", "zew", "mk_fp", "pop", "xchg", "add", "dup",
                 "nop")
        return f"xchg {r.u8()}" if sub == 8 else names[sub]
    raise WatcomDbgError(f"{r.what}: unknown location operator {op:#04x} at file offset {r.pos - 1:#x}")


# local symbols -----------------------------------------------------------------------------------------------


def _parse_locals(data: bytes, blk: tuple[int, int], mi: int, sec: Section, info: DebugInfo) -> None:
    """Reads the routines and variables of one module."""
    start, end = blk
    p = start
    base_seg, base_off = 0, 0  # set by SET_BASE records; routine starts are relative to it
    scope = -1
    while p < end:
        n, code = data[p], data[p + 1] if p + 1 < end else -1
        if n < 2 or p + n > end:
            raise WatcomDbgError(f"module {mi} locals: record at {p:#x} has length {n}, block ends at {end:#x}")
        r = _Reader(data, p + 2, p + n, f"module {mi} locals record {code:#04x} at {p:#x}")
        rec_off = p - start
        if code in (0x10, 0x12):
            off, seg = r.unpack("<HH" if code == 0x10 else "<IH")
            t = r.index()
            sec.locals.append(LocalSymbol(mi, r.rest_str(), SYM_NAMES[code], t, f"addr {seg}:{off:#x}", -1, seg, off,
                                          info.linear(seg, off)))
        elif code in (0x11, 0x13):
            loc = read_location(r)
            t = r.index()
            ls = LocalSymbol(mi, r.rest_str(), SYM_NAMES[code], t, loc, scope if code == 0x11 else -1)
            m = re.fullmatch(r"addr (\d+):(0x[0-9a-f]+)", loc)
            if m:  # static local: fixed storage
                ls.segment, ls.offset = int(m[1]), int(m[2], 16)
                ls.address = info.linear(ls.segment, ls.offset)
            sec.locals.append(ls)
        elif 0x20 <= code <= 0x25:
            wide = code >= 0x23
            st, sz = r.unpack("<II" if wide else "<HH")
            parent = r.unpack("<H")
            rt = Routine(mi, "", SYM_NAMES[code], base_seg, base_off + st, sz, rec_off, parent)
            if code not in (0x20, 0x23):
                rt.prologue, rt.epilogue = r.unpack("<BB")
                rt.ret_addr_offset = r.unpack("<I" if wide else "<H")
                rt.type_index = r.index()
                rt.return_loc = read_location(r)
                rt.params = [read_location(r) for _ in range(r.u8())]
                rt.name = r.rest_str()
            rt.address = info.linear(rt.segment, rt.offset)
            sec.routines.append(rt)
            scope = rec_off
        elif code == 0x26:
            scope_parent = r.unpack("<H")
            r.index()
            log.debug("module %d: member scope at %#x (parent %#x) kept as a scope only", mi, p, scope_parent)
            scope = rec_off
        elif code == 0x30:
            base_seg += r.unpack("<H")
        elif code in (0x31, 0x32):
            base_off, base_seg = r.unpack("<HH" if code == 0x31 else "<IH")
        else:
            raise WatcomDbgError(f"module {mi} locals: unknown record code {code:#04x} at {p:#x}")
        p += n


# types -------------------------------------------------------------------------------------------------------


def _parse_types(data: bytes, blk: tuple[int, int], mi: int, sec: Section) -> None:
    """Reads the type records of one module."""
    start, end = blk
    p, idx, cue_off, owner = start, 0, None, None
    first = len(sec.types)
    while p < end:
        n, code = data[p], data[p + 1] if p + 1 < end else -1
        if n < 2 or p + n > end:
            raise WatcomDbgError(f"module {mi} types: record at {p:#x} has length {n}, block ends at {end:#x}")
        if code not in TYPE_NAMES:
            raise WatcomDbgError(f"module {mi} types: unknown record code {code:#04x} at {p:#x}")
        r = _Reader(data, p + 2, p + n, f"module {mi} types record {code:#04x} at {p:#x}")
        counted = code not in UNCOUNTED_TYPES
        if counted:
            idx += 1
        rec = TypeRecord(mi, idx if counted else 0, code, TYPE_NAMES[code], _type_values(code, r))
        rec.name = r.rest_str() if r.left() and code in _NAMED_TYPES else ""
        if code == 0x13:
            cue_off = rec.values["offset"]
        if code in (0x50, 0x60, 0x70, 0x71, 0x72, 0x73):
            owner = rec
        if code in (0x51, 0x52, 0x53) or 0x61 <= code <= 0x69 or code == 0x74:
            if owner is None:
                raise WatcomDbgError(f"module {mi} types: member record {code:#04x} at {p:#x} has no list before it")
            owner.members.append(dict(rec.values, kind=rec.kind, name=rec.name))
        else:
            sec.types.append(rec)
        p += n
        if code == 0x14:
            break
    log.debug("module %d: %d type records, %d indices", mi, len(sec.types) - first, idx)
    if cue_off is not None:  # special line table right behind the EOF record: cues, then source file names
        sec.cues[mi], sec.includes[mi] = _parse_cue_table(data, start + cue_off, end, mi)


_NAMED_TYPES = {0x10, 0x11, 0x12, 0x51, 0x52, 0x53, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68}


def _type_values(code: int, r: _Reader) -> dict:
    """Fixed fields of a type record (the trailing name is read by the caller)."""
    if code == 0x10:
        return {"scalar": r.u8()}
    if code == 0x12:
        return {"scope": r.index(), "type": r.index()}
    if code == 0x13:
        return {"offset": r.unpack("<I")}
    if code in (0x20, 0x21, 0x22):
        return {"high": r.unpack(("<B", "<H", "<I")[code - 0x20]), "base": r.index()}
    if code == 0x23:
        return {"index_type": r.index(), "base": r.index()}
    if code in (0x24, 0x25):
        lo, cnt = r.unpack("<BB")
        ptr = r.unpack("<HH" if code == 0x24 else "<IH")
        return {"low_scalar": lo, "count_scalar": cnt, "bounds": list(ptr), "base": r.index()}
    if code in (0x30, 0x31, 0x32):
        fmt = ("<bb", "<hh", "<ii")[code - 0x30]
        lo, hi = r.unpack(fmt)
        return {"low": lo, "high": hi, "base": r.index()}
    if 0x40 <= code <= 0x49:
        v = {"base": r.index()}
        if r.left():
            v["locator"] = read_location(r)
        return v
    if code == 0x50:
        cnt, sc = r.unpack("<HB")
        return {"count": cnt, "scalar": sc}
    if code in (0x51, 0x52, 0x53):
        return {"value": r.unpack(("<b", "<h", "<i")[code - 0x51])}
    if code == 0x60:
        v = {"count": r.unpack("<H")}
        if r.left() >= 4:
            v["size"] = r.unpack("<I")
        return v
    if code in (0x61, 0x62, 0x63):
        return {"offset": r.unpack(("<B", "<H", "<I")[code - 0x61]), "type": r.index()}
    if code in (0x64, 0x65, 0x66):
        off = r.unpack(("<B", "<H", "<I")[code - 0x64])
        sb, bs = r.unpack("<BB")
        return {"offset": off, "start_bit": sb, "bit_size": bs, "type": r.index()}
    if code in (0x67, 0x68):
        v = {"attrib": r.u8(), "locator": read_location(r)}
        if code == 0x68:
            v["start_bit"], v["bit_size"] = r.unpack("<BB")
        v["type"] = r.index()
        return v
    if code == 0x69:
        return {"locator": read_location(r), "ancestor": r.index()}
    if code in (0x70, 0x71, 0x72, 0x73):
        ret, n = r.index(), r.u8()
        parms = []
        while r.left() and len(parms) < n:
            parms.append(r.index())
        return {"return": ret, "count": n, "params": parms}
    if code == 0x74:
        parms = []
        while r.left():
            parms.append(r.index())
        return {"params": parms}
    if code in (0x80, 0x81, 0x82):
        return {"length": r.unpack(("<B", "<H", "<I")[code - 0x80])}
    if code in (0x83, 0x84):
        sc = r.u8()
        return {"scalar": sc, "length_at": list(r.unpack("<HH" if code == 0x83 else "<IH"))}
    if code == 0x85:
        return {"scalar": r.u8(), "locator": read_location(r)}
    return {}  # scope (name only), eof


def _parse_cue_table(data: bytes, p: int, end: int, mi: int) -> tuple[list, list[str]]:
    """Cue entries (cue, file number, line, column) and the source file names (index table of offsets into a
    table of zero-terminated names) of a module's special line table."""
    r = _Reader(data, p, end, f"module {mi} cue table at {p:#x}")
    cues = [r.unpack("<4H") for _ in range(r.unpack("<H"))]
    fidx = [r.unpack("<H") for _ in range(r.unpack("<H"))]
    files = []
    for o in fidx:
        q = r.pos + o
        z = data.find(b"\0", q, end)
        if q >= end or z < 0:
            raise WatcomDbgError(f"module {mi}: cue file name at {q:#x} not terminated before {end:#x}")
        files.append(data[q:z].decode("latin-1"))
    return cues, files


# lines -------------------------------------------------------------------------------------------------------


def _parse_lines(data: bytes, blk, mi: int, sec: Section, by_info: dict, info: DebugInfo) -> None:
    """Reads the line numbers of one module."""
    start, end = blk
    r = _Reader(data, start, end, f"module {mi} lines")
    files = sec.includes.get(mi, [])
    cues = sec.cues.get(mi, [])
    while r.left():
        info_off, count = r.unpack("<IH")
        rng = by_info.get(info_off)
        if rng is None:
            raise WatcomDbgError(f"module {mi} lines at {r.pos - 6:#x}: no address range at address-class offset "
                                 f"{info_off:#x}")
        for _ in range(count):
            ln, off = r.unpack("<HI")
            src = files[0] if files else ""
            if ln & 0x8000:  # special line table: cue -> (file, line)
                ln, src = _resolve_cue(ln & 0x7FFF, cues, files, mi)
            seg_off = rng.offset + off
            sec.lines.append(LineEntry(mi, ln, rng.segment, seg_off, src, info.linear(rng.segment, seg_off)))


def _resolve_cue(cue: int, cues, files, mi: int) -> tuple[int, str]:
    """Source file and line number a cue belongs to."""
    best = None
    for c in cues:
        if c[0] <= cue:
            best = c
        else:
            break
    if best is None:
        raise WatcomDbgError(f"module {mi}: line cue {cue} lies before the first cue table entry")
    c, fno, line, _col = best
    return line + cue - c, files[fno] if fno < len(files) else f"file{fno}"


# ----------------------------------------------------------------------------------------------- type rendering


class TypeNames:
    """Best-effort C spelling of the type indices of one module."""

    def __init__(self, sec: Section, mi: int):
        self.by_index = {t.index: t for t in sec.types if t.module == mi and t.index}
        self.tag = {}  # struct/enum list index -> "struct name"
        for t in self.by_index.values():
            if t.code == 0x12 and t.values["scope"]:
                scope = self.by_index.get(t.values["scope"])
                self.tag.setdefault(t.values["type"], f"{scope.name if scope else '?'} {t.name}")

    def name(self, idx: int, depth: int = 0) -> str:
        """A type as C-like text."""
        t = self.by_index.get(idx)
        if t is None or depth > 8:
            return f"type{idx}"
        v, c = t.values, t.code
        if c == 0x10:
            return t.name or self._scalar(v["scalar"])
        if c == 0x12:
            return self.tag.get(v["type"]) if v["scope"] else t.name
        if 0x40 <= c <= 0x49:
            return self.name(v["base"], depth + 1) + " *"
        if c in (0x20, 0x21, 0x22):
            return f"{self.name(v['base'], depth + 1)}[{v['high'] + 1}]"
        if c in (0x50, 0x60):
            return self.tag.get(idx, f"{'enum' if c == 0x50 else 'struct'} <anon{idx}>")
        if 0x70 <= c <= 0x73:
            parms = [self.name(p, depth + 1) for p in v["params"] + [q for m in t.members for q in m["params"]]]
            return f"{self.name(v['return'], depth + 1)} (*)({', '.join(parms) or 'void'})"
        return f"{t.kind}{idx}"

    @staticmethod
    def _scalar(b: int) -> str:
        """Name of a scalar type from its code byte."""
        cls = (b >> 4) & 7
        return f"{SCALAR_CLASSES[cls] if cls < len(SCALAR_CLASSES) else 'scalar'}{((b & 0xF) + 1) * 8}"

    def signature(self, rt: Routine) -> str:
        """A routine's prototype as text, or "" without type information."""
        t = self.by_index.get(rt.type_index)
        if t is None or not 0x70 <= t.code <= 0x73:
            return ""
        types = t.values["params"] + [q for m in t.members for q in m["params"]]
        parms = []
        for i, p in enumerate(types):
            reg = f" /*{rt.params[i]}*/" if i < len(rt.params) and rt.params[i] else ""
            parms.append(self.name(p) + reg)
        return f"{self.name(t.values['return'])} {rt.name}({', '.join(parms) or 'void'})"


# ------------------------------------------------------------------------------------------------------ outputs


def statistics(info: DebugInfo) -> dict:
    """Counts of everything in the debug information."""
    h = info.header
    st = {"file_size": info.file_size, "program_size": info.start, "debug_size": h.debug_size,
          "version": f"{h.exe_major}.{h.exe_minor}", "obj_version": f"{h.obj_major}.{h.obj_minor}",
          "languages": info.languages, "segments": info.segments,
          "objects": [asdict(o) for o in info.objects], "sections": []}
    for s in info.sections:
        g = s.globals
        ext = Counter(m.name.rsplit(".", 1)[-1].lower() if "." in m.name else "(none)" for m in s.modules)
        routines = [r for r in s.routines if r.name]
        st["sections"].append({
            "id": s.section_id, "size": s.size,
            "modules": len(s.modules), "module_extensions": dict(ext.most_common()),
            "modules_with": {k: sum(1 for m in s.modules if getattr(m, k).entries) for k in DEMAND_KINDS},
            "globals": len(g),
            "globals_code": sum(1 for x in g if x.is_code), "globals_code_static": sum(1 for x in g if x.is_code and x.is_static),
            "globals_data": sum(1 for x in g if x.is_data), "globals_data_static": sum(1 for x in g if x.is_data and x.is_static),
            "globals_unknown_kind": sum(1 for x in g if not x.kind & (GBL_CODE | GBL_DATA)),
            "address_ranges": {str(seg): {"count": sum(1 for a in s.ranges if a.segment == seg),
                                          "bytes": sum(a.size for a in s.ranges if a.segment == seg)}
                               for seg in sorted({a.segment for a in s.ranges})},
            "routines": len(routines), "routines_far": sum(1 for r in routines if "far" in r.kind),
            "routines_with_register_params": sum(1 for r in routines if r.params),
            "blocks": sum(1 for r in s.routines if not r.name),
            "local_symbols": sum(1 for x in s.locals if x.kind == "local"),
            "static_locals": sum(1 for x in s.locals if x.kind == "local" and x.address is not None),
            "module_symbols": sum(1 for x in s.locals if x.kind != "local"),
            "type_records": len(s.types), "type_kinds": dict(Counter(t.kind for t in s.types).most_common()),
            "struct_types": sum(1 for t in s.types if t.code == 0x60),
            "struct_fields": sum(len(t.members) for t in s.types if t.code == 0x60),
            "line_entries": len(s.lines),
            "line_files": len({ln.file for ln in s.lines}),
        })
    return st


def print_summary(path: str, info: DebugInfo, out=None) -> None:
    """Prints the statistics as text."""
    out = out or sys.stdout  # looked up at call time (redirect_stdout in tests)
    st = statistics(info)
    w = lambda *a: print(*a, file=out)  # noqa: E731
    w(f"{path}: {st['file_size']} bytes = program {st['program_size']} + debug info {st['debug_size']} "
      f"(format {st['version']}, object format {st['obj_version']})")
    w(f"  languages: {', '.join(st['languages']) or '-'}; segments: {st['segments']}")
    for o in info.objects:
        w(f"  LE object {o.number}: base {o.base:#x}, size {o.size:#x}")
    for s in st["sections"]:
        w(f"  section {s['id']}: {s['size']} bytes")
        w(f"    modules {s['modules']} ({', '.join(f'{k} {v}' for k, v in s['module_extensions'].items())}); "
          f"with locals {s['modules_with']['locals']}, types {s['modules_with']['types']}, "
          f"lines {s['modules_with']['lines']}")
        w(f"    globals {s['globals']}: code {s['globals_code']} (static {s['globals_code_static']}), "
          f"data {s['globals_data']} (static {s['globals_data_static']}), unknown {s['globals_unknown_kind']}")
        for seg, a in s["address_ranges"].items():
            w(f"    address ranges segment {seg}: {a['count']} module pieces, {a['bytes']:#x} bytes")
        w(f"    routines {s['routines']} (far {s['routines_far']}, with register parameters "
          f"{s['routines_with_register_params']}), nested blocks {s['blocks']}, local variables "
          f"{s['local_symbols']} (static {s['static_locals']}), module variables {s['module_symbols']}")
        w(f"    type records {s['type_records']} (structs {s['struct_types']} with {s['struct_fields']} fields)")
        w(f"    line entries {s['line_entries']} in {s['line_files']} source files")


def symbol_rows(info: DebugInfo) -> list[dict]:
    """Merged symbol list: globals first, then routines and static variables only known from the local info."""
    rows = []
    for s in info.sections:
        mods = s.modules
        tn = {}
        routine_at = {}
        for rt in s.routines:
            if rt.name:
                routine_at.setdefault((rt.segment, rt.offset), rt)

        def sig(rt):
            if rt.module not in tn:
                tn[rt.module] = TypeNames(s, rt.module)
            return tn[rt.module].signature(rt)

        for g in s.globals:
            rt = routine_at.get((g.segment, g.offset)) if g.is_code else None
            rows.append(_row(g.address, g.segment, g.offset, "code" if g.is_code else "data" if g.is_data else "unknown",
                             "static" if g.is_static else "public", g.module, mods, g.name, rt.size if rt else "",
                             "global", ",".join(rt.params) if rt else "", sig(rt) if rt else ""))
        glob_at = {(g.segment, g.offset) for g in s.globals}
        for (seg, off), rt in sorted(routine_at.items()):
            if (seg, off) not in glob_at:
                rows.append(_row(rt.address, seg, off, "code", "local", rt.module, mods, rt.name, rt.size, "locals",
                                 ",".join(rt.params), sig(rt)))
        for ls in s.locals:
            if ls.address is not None and (ls.segment, ls.offset) not in glob_at:
                rows.append(_row(ls.address, ls.segment, ls.offset, "data",
                                 "static_local" if ls.kind == "local" else "static", ls.module, mods, ls.name, "",
                                 "locals", "", ""))
    rows.sort(key=lambda r: (r["address"] if r["address"] != "" else "~", r["name"]))
    return rows


def _row(addr, seg, off, kind, scope, mi, mods, name, size, source, params, signature) -> dict:
    return {"address": f"0x{addr:08x}" if addr is not None else "", "segment": seg, "offset": f"0x{off:x}",
            "kind": kind, "scope": scope, "module_index": mi, "module": mods[mi].name if mi < len(mods) else "",
            "name": name, "size": size, "source": source, "params": params, "signature": signature}


def line_rows(info: DebugInfo) -> list[dict]:
    """Line number table as CSV rows."""
    rows = []
    for s in info.sections:
        for ln in s.lines:
            rows.append({"address": f"0x{ln.address:08x}" if ln.address is not None else "", "segment": ln.segment,
                         "offset": f"0x{ln.offset:x}", "module_index": ln.module, "file": ln.file, "line": ln.line})
    return rows


def to_json(info: DebugInfo) -> dict:
    """Everything as a dict for --json."""
    d = {"statistics": statistics(info), "header": asdict(info.header), "sections": []}
    for s in info.sections:
        sd = {k: v for k, v in asdict(s).items() if k not in ("includes", "cues")}
        sd["includes"] = {str(k): v for k, v in s.includes.items()}
        sd["cues"] = {str(k): v for k, v in s.cues.items()}
        d["sections"].append(sd)
    return d


def ensure_untracked(path: Path) -> None:
    """Refuse output paths git could track: the symbol names come from the game (issue #38).

    Inside a git checkout (a folder with a .git entry) only the git-ignored workspace <checkout>/local/ is allowed;
    paths outside any checkout are fine. No git call: the check must also hold in worktrees and without git."""
    path = path.resolve()
    root = next((p for p in path.parents if (p / ".git").exists()), None)
    if root is not None and path.relative_to(root).parts[0] != "local":
        raise WatcomDbgError(f"refusing to write {path}: it lies in the git checkout {root} outside its "
                             f"git-ignored local/ folder; symbol lists from the game belong under local/, "
                             f"e.g. local/re/watcom-symbols/")
    path.parent.mkdir(parents=True, exist_ok=True)


def write_csv(path: Path, rows: list[dict]) -> None:
    """Writes rows as CSV; refuses a target that git would track."""
    ensure_untracked(path)
    with open(path, "w", newline="", encoding="utf-8") as f:
        if not rows:
            return
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)
    log.info("wrote %d rows to %s", len(rows), path)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Read the Watcom debug information appended to a DOS/4G EXE.",
                                 epilog="example: py -3 -I original/tools/watcomdbg.py ORION2.EXE --summary\n"
                                        "         py -3 -I original/tools/watcomdbg.py ORION2.EXE "
                                        "--csv local/re/watcom-symbols/1.31.csv",
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("exe", type=Path, help="executable with appended Watcom debug info (read only)")
    ap.add_argument("--summary", action="store_true", help="print statistics (default when nothing else is chosen)")
    ap.add_argument("--json", action="store_true", help="JSON on stdout: the whole parse, or with --summary the statistics")
    ap.add_argument("--csv", type=Path, metavar="OUT", help="write the symbol list (git-ignored path only)")
    ap.add_argument("--lines-csv", type=Path, metavar="OUT", help="write the line number table (git-ignored path only)")
    ap.add_argument("--end-offset", type=lambda s: int(s, 0), metavar="N",
                    help="file offset where the debug block ends, when more data follows it (decimal or 0x hex; "
                         "community 1.50 EXE: 2644842)")
    ap.add_argument("-v", "--verbose", action="store_true", help="debug logging on stderr")
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.WARNING, format="%(name)s: %(levelname)s: %(message)s")
    try:
        data = a.exe.read_bytes()
    except OSError as e:
        print(f"error: cannot read {a.exe}: {e}", file=sys.stderr)
        return 2
    try:
        info = parse(data, a.end_offset)
        if a.csv:
            write_csv(a.csv, symbol_rows(info))
        if a.lines_csv:
            write_csv(a.lines_csv, line_rows(info))
    except NoDebugInfo as e:
        print(f"error: {a.exe}: {e}", file=sys.stderr)
        return 1
    except (WatcomDbgError, OSError) as e:
        print(f"error: {a.exe}: {e}", file=sys.stderr)
        return 2
    if a.json:
        json.dump(statistics(info) if a.summary else to_json(info), sys.stdout, indent=1)
        print()
    elif a.summary or not (a.csv or a.lines_csv):
        print_summary(str(a.exe), info)
    return 0


if __name__ == "__main__":
    sys.exit(main())
