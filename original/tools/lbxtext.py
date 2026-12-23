#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Text/record tables and sound entries of Master of Orion II .LBX archives (own implementation, stdlib only).

Library:
    parse_table(entry)          -> Table (u16 count, u16 record size, count*size payload) or None
    packed_strings(payload)     -> NUL separated strings of a packed string block
    record_strings(table)       -> first NUL terminated string of every record
    escape_text(raw)            -> printable text, control/high bytes as \\xNN
    split_codes(raw)            -> list of (kind, value) with control codes separated from literal bytes
    parse_leaders(entry)        -> Leader records (59 bytes) of HERODATA; parse_help_records, parse_fire_points likewise
    help_pages(records, n)      -> record numbers of the help pages of entry n; wrap_paragraph() = paragraph printer line breaking
    parse_wav(entry)            -> WavInfo (RIFF/WAVE header, chunk list, duration)
    sound_names(entry0)         -> names of the SOUND.LBX name list (entry 0)
CLI (run as `py -3 -I original/tools/lbxtext.py ...`; `--json` on every command that reports):
    tables FILE...              layout of every text/record table entry (count, record size, kind, string stats)
    survey PATH...              totals per layout kind over directories or files
    dump FILE OUTDIR            text dump of every table entry (game data: OUTDIR must be inside <repo>/local/)
    codes PATH...               histogram of control codes (bytes < 0x20 and >= 0x80) inside the strings
    sound FILE...               WAV entries: format, sample rate, duration, name from the SOUND name list
    sound-extract FILE OUTDIR   write the WAV entries as .wav files (game data: OUTDIR must be inside <repo>/local/)
    leaders FILE                decoded leader records of a HERODATA file (kind, XP, skill masks, tech gifts)
    help FILE                   decoded help records of a HELP file (title, picture, category, page chain)
    firepts FILE                fire point sets of FIREPTS.LBX (9 sets x 49 groups x 4 points)
    digest DIR                  one line per text entry and WAV entry with a CRC-32 (reference of the C++ data test)

Formats: docs/re/formats/lbx-text.md and docs/re/formats/lbx-sound.md.
"""
from __future__ import annotations

import argparse
import json
import logging
import struct
import sys
import zlib
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import lbx  # noqa: E402

log = logging.getLogger("lbxtext")


@dataclass
class Table:
    """A record table: number and size of the records."""
    count: int
    size: int
    payload: bytes  # exactly count * size bytes


def parse_table(entry: bytes) -> Table | None:
    """Return the table if the entry is exactly `u16 count, u16 size, count*size bytes`, else None."""
    if len(entry) < 4:
        return None
    count, size = struct.unpack_from("<HH", entry, 0)
    if count == 0 or size == 0 or 4 + count * size != len(entry):
        return None
    return Table(count, size, entry[4:])


def packed_strings(payload: bytes) -> list[bytes]:
    """NUL terminated strings back to back. A trailing run of padding NULs gives no extra strings."""
    end = len(payload.rstrip(b"\0"))
    if end == 0:
        return []
    # every string ends with its own NUL; the last non-empty string needs one more byte to be terminated
    parts = payload[: end + 1].split(b"\0")
    return parts[:-1]


def record_strings(t: Table) -> list[bytes]:
    """First NUL terminated string of each record (bytes after the NUL are stale packer leftovers)."""
    out = []
    for i in range(t.count):
        rec = t.payload[i * t.size : (i + 1) * t.size]
        out.append(rec.split(b"\0", 1)[0])
    return out


def escape_text(raw: bytes) -> str:
    """Printable ASCII kept, everything else as \\xNN (control codes and the accented-letter slots)."""
    out = []
    for b in raw:
        if b == 0x5C:
            out.append("\\\\")
        elif 0x20 <= b < 0x7F:
            out.append(chr(b))
        else:
            out.append(f"\\x{b:02x}")
    return "".join(out)


def split_codes(raw: bytes) -> list[tuple[str, int]]:
    """Split a string into ('lit', byte) and ('code', byte) items; codes are bytes < 0x20 and >= 0x80."""
    return [("code" if (b < 0x20 or b >= 0x80) else "lit", b) for b in raw]


# --- layout classification --------------------------------------------------------------------------------------

# Archive stems that hold text or rule records (the image archives contain raw bitmaps that look like tables).
PACKED_STEMS = ("ESTRINGS", "ESTRFREN", "ESTRGERM", "ESTRITAL", "ESTRPOLI", "ESTRSPAN", "HESTRNGS", "HGSTRNGS", "HFSTRNGS", "HSSTRNGS", "HISTRNGS", "RSTRING")
MESSAGE_STEMS = ("BILLTEXT", "BILLTEX2", "JIMTEXT", "JIMTEXT2", "KENTEXT", "KENTEXT1", "COUNCMSG", "ANTARMSG",
                 "MAINTEXT", "MAINFREN", "MAINGERM", "MAINITAL", "MAINSPAN", "MAINPOLI", "EVENTMSE", "EVENTMSF", "EVENTMSG", "EVENTMSI", "EVENTMSP", "EVENTMSS")
DIPLOMACY_STEMS = ("DIPLOMSE", "DIPLOMSF", "DIPLOMSG", "DIPLOMSI", "DIPLOMSP", "DIPLOMSS")
TEXT_RECORD_STEMS = ("RACENAME", "SHIPNAME", "STARNAME", "SKILDESC", "TECHDESC", "CREDITS", "HELP", "FRE_HELP", "GER_HELP", "ITA_HELP", "SPA_HELP", "MSGENG",
                     "ENGMSG")
MIXED_STEMS = ("HERODATA", "HERODATF", "HERODATG", "HERODATI", "HERODATS", "NDATA", "FIREPTS", "FILEDATA",
               "RACESTUF", "PLAYSPEC", "CUSTMSTR", "TECHNAME")
DATA_STEMS = set(MESSAGE_STEMS) | set(DIPLOMACY_STEMS) | set(TEXT_RECORD_STEMS) | set(MIXED_STEMS)
DIPLOMACY_SLOT = 200  # bytes per message slot in a DIPLOMS? entry (after the 2 header bytes)


def is_data_stem(name: str) -> bool:
    return name in DATA_STEMS or _is_packed_stem(name)


def _is_packed_stem(name: str) -> bool:
    return any(name == p or (name.startswith(p) and name[len(p):].isdigit()) for p in PACKED_STEMS)


def entry_layout(name: str, index: int, entry: bytes) -> dict:
    """Describe one entry: layout kind plus numbers. `name` is the archive stem (upper case)."""
    t = parse_table(entry)
    base = {"entry": index, "bytes": len(entry)}
    if len(entry) == 0:
        return {**base, "kind": "empty"}
    if not is_data_stem(name):
        return {**base, "kind": "other"}
    if t is None:
        # TECHNAME, RACESTUF, PLAYSPEC, CUSTMSTR: entries without a table header
        if sum(1 for b in entry if b == 0 or 0x20 <= b < 0x7F or b >= 0x80) / len(entry) >= 0.9 and entry.count(0) > 1:
            s = packed_strings(entry)
            return {**base, "kind": "packed-noheader", "strings": len(s), "max_len": max((len(x) for x in s), default=0)}
        return {**base, "kind": "binary"}
    base.update(count=t.count, size=t.size)
    if t.count == 1 and _is_packed_stem(name):
        s = packed_strings(t.payload)
        return {**base, "kind": "packed", "strings": len(s), "max_len": max((len(x) for x in s), default=0),
                "padding": len(t.payload) - len(t.payload.rstrip(b"\0"))}
    if t.count == 1 and name in DIPLOMACY_STEMS and t.size == 2 + 26 * DIPLOMACY_SLOT:
        sl = diplomacy_slots(entry)
        return {**base, "kind": "diplomacy", "slots_used": sum(1 for x in sl if x), "header": list(t.payload[:2])}
    if t.count == 1 and name in MESSAGE_STEMS:
        rs = record_strings(t)
        return {**base, "kind": "message", "empty": not rs[0], "max_len": len(rs[0])}
    if name in TEXT_RECORD_STEMS:
        rs = record_strings(t)
        return {**base, "kind": "records-text", "nonempty": sum(1 for x in rs if x), "max_len": max(len(x) for x in rs)}
    rs = record_strings(t)
    ne = sum(1 for x in rs if x)
    return {**base, "kind": "records-mixed" if ne else "records-binary", "nonempty": ne}


def iter_files(paths: list[str]):
    """All LBX files under the given paths."""
    for p in lbx.iter_lbx_files(paths):
        yield p


def load_archive(path: Path) -> lbx.Lbx | None:
    """The parsed archive, or None when the file is none."""
    try:
        return lbx.parse_lbx(path.read_bytes(), path.name)
    except lbx.NotLbxError as exc:
        log.debug("skip %s: %s", path.name, exc)
        return None


# --- control codes ----------------------------------------------------------------------------------------------

def strings_of_entry(name: str, entry: bytes) -> list[bytes]:
    """All strings of an entry in layout order (packed strings, or the first string of every record)."""
    lay = entry_layout(name, 0, entry)
    if lay["kind"] == "packed-noheader":
        return packed_strings(entry)
    t = parse_table(entry)
    if t is None:
        return []
    if lay["kind"] == "packed":
        return packed_strings(t.payload)
    if lay["kind"] in ("message", "records-text"):
        return record_strings(t)
    if lay["kind"] == "diplomacy":
        return [x for x in diplomacy_slots(entry) if x]
    return []


def _extra_strings(t: Table, size: int) -> list[bytes]:
    """Strings of the large text field of a wide record (help text, diplomacy lists): slots of `size` bytes."""
    return [t.payload[i * size : (i + 1) * size].split(b"\0", 1)[0] for i in range(len(t.payload) // size)]


def diplomacy_slots(entry: bytes) -> list[bytes]:
    """DIPLOMS?/EVENTMS? entries: 1 record = 2 header bytes + n slots of 200 (diplomacy) bytes each."""
    t = parse_table(entry)
    if t is None:
        return []
    body = t.payload[2:]
    return [body[i : i + 200].split(b"\0", 1)[0] for i in range(0, len(body) - len(body) % 200, 200)]


# --- numeric record tables (issue #56) --------------------------------------------------------------------------

LEADER_SIZE = 59
LEADER_KINDS = {0: "ship officer", 1: "colony leader"}
# placeholder bytes of the diplomacy decoder, meaning per code (docs/re/formats/lbx-text.md); 0x80/0x81/0x83 verified live
DIPLOMACY_PLACEHOLDERS = {
    0x80: "leader name of the addressed player",
    0x81: "race name of the addressed player",
    0x82: "race name of the speaker",
    0x83: "leader name of the speaker",
    0x84: "article 'a'/'an' by the next letter (English), fixed text otherwise",
    0x85: "article 'a'/'an' by the next letter (English), fixed text otherwise",
    0x86: "name of the star stored in relation slot 0x67f",
    0x87: "race name of the third party (relation slot 0x787)",
    0x88: "race name of the third party (relation slot 0x787)",
    0x89: "tech application name (tech id from the caller)",
    0x8A: "treaty name (relation slots 0x627/0x62f/0x637)",
    0x8B: "leader name of the third party (relation slot 0x787)",
    0x8C: "attitude word from relation slot 0x6e7 (1..4), a placeholder word otherwise",
    0x8D: "name from the 19-byte-stride name table indexed by relation slot 0x66f",
    0x8E: "stardate as n.m",
    0x8F: "nothing (empty)",
    0x90: "traded item: n BC, a system, a tech or a stat",
    0x91: "race name of the third party (relation slot 0x787)",
    0x92: "treaty/relation name (relation slot 0x6df)",
    0x93: "name of the star stored in relation slot 0x67f",
    0x94: "race name of the player in relation slot 0x7f6",
    0x95: "traded item: n BC, a system, a tech or a stat (same as 0x90)",
}


@dataclass
class Leader:
    """One 59 byte leader/officer record of HERODATA (entry 0 holds 67 of them; the game copies the whole block)."""
    index: int
    name: bytes
    title: bytes
    kind: int  # +35: 0 ship officer, 1 colony leader
    start_xp: int  # +36 u16
    common_skills: int  # +38 u32 bit mask of the common skills (two bits per skill: normal, improved)
    kind_skills: int  # +42 u32 bit mask of the officer-only (kind 0) or colony-only (kind 1) skills
    tech_gifts: tuple[int, int, int]  # +46..48 tech application ids the empire gains on hiring (0 = none)
    portrait: int  # +49 picture index in OFFICER.LBX (equals the record index)
    hire_value: int  # +50 u16, filled in at game start from the skill points
    unknown_52: int  # +52 (always 0 in the file)
    assigned: int  # +53 s16 ship/colony id the leader serves on (-1 = none)
    pool_turns: int  # +55 turns spent in the hire pool; 0 in the file
    flag_56: int  # +56 (0 in the file; cleared by the officer screen code)
    status: int  # +57: 0xFF not yet seen, 4 offered for hire, 0 employed (hypothesis for the other values)
    owner: int  # +58: employing player, 0xFF = none


def parse_leaders(entry: bytes) -> list[Leader]:
    """Leader records of a HERODATA entry 0 (count x 59 bytes); empty list when the shape is wrong."""
    t = parse_table(entry)
    if t is None or t.size != LEADER_SIZE:
        return []
    out = []
    for i in range(t.count):
        r = t.payload[i * LEADER_SIZE : (i + 1) * LEADER_SIZE]
        assigned = struct.unpack_from("<h", r, 53)[0]
        out.append(Leader(
            index=i, name=r[:15].split(b"\0", 1)[0], title=r[15:35].split(b"\0", 1)[0], kind=r[35],
            start_xp=struct.unpack_from("<H", r, 36)[0], common_skills=struct.unpack_from("<I", r, 38)[0],
            kind_skills=struct.unpack_from("<I", r, 42)[0], tech_gifts=(r[46], r[47], r[48]), portrait=r[49],
            hire_value=struct.unpack_from("<H", r, 50)[0], unknown_52=r[52], assigned=assigned, pool_turns=r[55],
            flag_56=r[56], status=r[57], owner=r[58]))
    return out


HELP_RECORD_SIZE = 1403
HELP_TEXT_OFFSET = 103
HELP_MAX_PAGES = 9


@dataclass
class HelpRecord:
    """One 1403 byte record of HELP entry 0 (layout verified against the help box code, 2026-12-13)."""
    index: int
    title: bytes  # +0, 80 bytes; a first byte 0x14 means "no heading line"
    picture_archive: bytes  # +80, 14 bytes, empty = no picture
    picture_entry: int  # +94 u16 entry index in that archive
    picture_frame: int  # +96 u8 frame shown
    category: int  # +98 u8 category list 1..16 (0 = none)
    next_record: int  # +99 s32: 0 ends the chain, -1 means the following record, else a record number
    text: bytes  # +103, up to 1300 bytes, first NUL terminated string


def parse_help_records(entry: bytes) -> list[HelpRecord]:
    """The help records of an entry, or None when it is no help table."""
    t = parse_table(entry)
    if t is None or t.size != HELP_RECORD_SIZE:
        return []
    out = []
    for i in range(t.count):
        r = t.payload[i * HELP_RECORD_SIZE : (i + 1) * HELP_RECORD_SIZE]
        out.append(HelpRecord(
            index=i, title=r[:80].split(b"\0", 1)[0],
            picture_archive=r[80:94].split(b"\0", 1)[0], picture_entry=struct.unpack_from("<H", r, 94)[0],
            picture_frame=r[96], category=r[98], next_record=struct.unpack_from("<i", r, 99)[0],
            text=r[HELP_TEXT_OFFSET:].split(b"\0", 1)[0]))
    return out


def help_pages(records: list[HelpRecord], first: int) -> list[int]:
    """Record numbers of the help pages shown for entry `first`: follows next_record (-1 = following record, 0 = end),
    at most 9 pages as the help box does."""
    pages, cur = [], first
    while len(pages) < HELP_MAX_PAGES and 0 <= cur < len(records):
        pages.append(cur)
        nxt = records[cur].next_record
        if nxt == 0:
            break
        cur = cur + 1 if nxt == -1 else nxt
    return pages


FIRE_POINT_SETS = 8  # the game reads records 0..7 only; record 8 is never loaded (static)
FIRE_POINT_GROUPS = 49  # per record: 49 groups of 4 points
FIRE_POINT_ORIGIN = (0x1A, 0x18)  # sprite centre subtracted from every point (sprites are 52 x 48)


def parse_fire_points(entry: bytes) -> list[list[list[tuple[int, int]]]]:
    """FIREPTS entry 0: 9 records x 49 groups x 4 (x, y) points (s16 pixel offsets inside the ship sprite)."""
    t = parse_table(entry)
    if t is None or t.size != 784:
        return []
    out = []
    for i in range(t.count):
        v = struct.unpack_from("<392h", t.payload, i * 784)
        out.append([[(v[g * 8 + p * 2], v[g * 8 + p * 2 + 1]) for p in range(4)] for g in range(FIRE_POINT_GROUPS)])
    return out


def fire_point_count(ship_count: int, in_nebula_or_flat: bool = False) -> int:
    """Number of fire points used for a stack of `ship_count` ships (1 up to 10 or flagged, 2 to 29, 3 to 59, 4 to 98, 5 at 99)."""
    if ship_count < 11 or in_nebula_or_flat:
        return 1
    if ship_count < 30:
        return 2
    if ship_count < 60:
        return 3
    if ship_count < 99:
        return 4
    return 5 if ship_count == 99 else 1


def diplomacy_header(entry: bytes) -> tuple[int, int] | None:
    """(variant flag byte, used slot count) of a DIPLOMS? entry; the flag picks one of two speaker-state values."""
    t = parse_table(entry)
    if t is None or t.size != 5202:
        return None
    return t.payload[0], t.payload[1]


def wrap_paragraph(text: bytes, width: int, glyph_width, spacing: int = 1, hyphen_width: int = 0) -> list[bytes]:
    """Line breaking of the paragraph printer (static analysis of the original, observed once on screen).

    Walks the text; TAB acts as space; space (0x20) and soft hyphen (0x08, only when the word so far plus the hyphen
    glyph fits) are break candidates; CR (13) and LF (10) force a break; other bytes below 0x20 are skipped. A glyph
    that would pass `width` makes the line break at the last candidate (a soft hyphen appends '-'), or in the middle of
    a word when none exists. Trailing spaces are dropped. `glyph_width(b)` gives the advance of byte b, `spacing` the
    letter spacing added after each glyph.
    """
    lines: list[bytes] = []
    out = bytearray()
    cand_in = cand_out = None
    cand_kind = 0
    w = 0
    i = 0
    n = len(text)

    def flush(kind=0):
        nonlocal out, cand_in, cand_out, w
        line = bytes(out)
        while len(line) > 1 and line.endswith(b" "):
            line = line[:-1]
        if kind == 8:
            line += b"-"
        lines.append(line)
        out = bytearray()
        cand_in = cand_out = None
        w = 0

    while i < n:
        b = text[i]
        if b == 9:
            b = 0x20
        if b == 0x20 or (b == 8 and w + hyphen_width <= width):
            cand_in, cand_out, cand_kind = i, len(out), b
        if b in (10, 13):
            if out or b == 13:
                flush()
            i += 1
            continue
        if b < 0x20:
            i += 1
            continue
        if b != 0x20 and w + glyph_width(b) > width:
            if cand_in is not None:
                head = bytes(out[:cand_out])
                out = bytearray(head)
                i = cand_in
                flush(cand_kind)
                i += 1  # the candidate itself is consumed (a space) or turned into the hyphen
                continue
            flush()
            continue
        out.append(b)
        w += glyph_width(b) + spacing
        i += 1
    if out:
        flush()
    return lines


# --- WAV --------------------------------------------------------------------------------------------------------

@dataclass
class WavInfo:
    """Format of a sound entry."""
    channels: int
    rate: int
    bits: int
    data_bytes: int
    chunks: list[tuple[str, int]]
    riff_size_ok: bool

    @property
    def seconds(self) -> float:
        frame = self.channels * self.bits // 8
        return self.data_bytes / (frame * self.rate) if frame and self.rate else 0.0


def parse_wav(entry: bytes) -> WavInfo | None:
    """Reads a WAV header, or None."""
    if len(entry) < 12 or entry[:4] != b"RIFF" or entry[8:12] != b"WAVE":
        return None
    riff = struct.unpack_from("<I", entry, 4)[0]
    chunks: list[tuple[str, int]] = []
    fmt = None
    pos = 12
    while pos + 8 <= len(entry):
        tag = entry[pos : pos + 4].decode("latin-1")
        size = struct.unpack_from("<I", entry, pos + 4)[0]
        chunks.append((tag, size))
        if tag == "fmt " and size >= 16:
            fmt = struct.unpack_from("<HHIIHH", entry, pos + 8)
        pos += 8 + size + (size & 1)
    if fmt is None:
        return None
    if fmt[0] != 1:
        log.warning("WAV format tag %d is not PCM", fmt[0])
    data = next((s for t, s in chunks if t == "data"), 0)
    return WavInfo(fmt[1], fmt[2], fmt[5], data, chunks, riff == len(entry) - 8)


def sound_names(entry0: bytes, stride: int = 20) -> list[str]:
    """SOUND.LBX entry 0: 20-byte NUL padded names, name `i` belongs to WAV entry `i + 1`; later bytes are stale."""
    names = []
    for i in range(0, len(entry0) - stride + 1, stride):
        raw = entry0[i : i + stride]
        if not raw[0]:
            break
        names.append(raw.split(b"\0", 1)[0].decode("latin-1"))
    return names


def is_tag_entry(entry: bytes) -> bool:
    return len(entry) >= 8 and entry[:8].rstrip(b"\0").isalnum() and entry[8:12] == b"\0\0\0\0"


# --- CLI --------------------------------------------------------------------------------------------------------

def is_inside_repo_local(path: Path) -> bool:
    return lbx.is_inside_repo_local(path)


def cmd_tables(args) -> int:
    """Subcommand: record tables per entry."""
    result = {}
    for f in iter_files(args.files):
        a = load_archive(f)
        if a is None:
            continue
        stem = f.stem.upper()
        rows = [entry_layout(stem, i, e) for i, e in enumerate(a.entries)]
        rows = [r for r in rows if r["kind"] not in ("other", "empty")]
        if rows:
            result[f.name] = rows
    if args.json:
        json.dump(result, sys.stdout, indent=1)
        print()
    else:
        for name, rows in result.items():
            for r in rows:
                extra = " ".join(f"{k}={v}" for k, v in r.items() if k not in ("entry", "bytes", "kind"))
                print(f"{name} #{r['entry']} {r['bytes']} B {r['kind']} {extra}")
    return 0


def cmd_survey(args) -> int:
    """Subcommand: what kinds of entries the files hold."""
    kinds: Counter = Counter()
    files: Counter = Counter()
    per_file = {}
    strings_total = 0
    for f in iter_files(args.paths):
        a = load_archive(f)
        if a is None:
            continue
        stem = f.stem.upper()
        c: Counter = Counter()
        for i, e in enumerate(a.entries):
            lay = entry_layout(stem, i, e)
            if lay["kind"] in ("other", "empty"):
                continue
            c[lay["kind"]] += 1
            strings_total += len(strings_of_entry(stem, e))
        if c:
            per_file[f.name] = dict(c)
            files[f.name] += 1
            kinds.update(c)
    out = {"files": len(per_file), "entries_by_kind": dict(kinds), "strings": strings_total, "per_file": per_file}
    if args.json:
        json.dump(out, sys.stdout, indent=1)
        print()
    else:
        print(f"files with text/record entries: {len(per_file)}, strings: {strings_total}")
        for k, v in sorted(kinds.items()):
            print(f"  {k}: {v}")
        if args.verbose:
            for n, c in sorted(per_file.items()):
                print(f"{n}: {dict(c)}")
    return 0


def _ensure_local(out: Path) -> bool:
    """Refuses to write game texts outside the git-ignored local folder."""
    if not is_inside_repo_local(out):
        print(f"error: {out} is outside <repo>/local/; text and sounds are game data and must stay in local/",
              file=sys.stderr)
        return False
    return True


def cmd_dump(args) -> int:
    """Subcommand: writes the texts to files."""
    out = Path(args.outdir).resolve()
    if not _ensure_local(out):
        return 2
    a = load_archive(Path(args.file))
    if a is None:
        print(f"error: {args.file} is not an LBX archive", file=sys.stderr)
        return 2
    stem = Path(args.file).stem.upper()
    out.mkdir(parents=True, exist_ok=True)
    written = 0
    for i, e in enumerate(a.entries):
        lay = entry_layout(stem, i, e)
        if lay["kind"] in ("other", "empty", "records-binary", "binary"):
            continue
        lines = [f"{n}\t{escape_text(s)}" for n, s in enumerate(strings_of_entry(stem, e))]
        (out / f"{stem}_{i:03d}.txt").write_text("\n".join(lines) + "\n", encoding="ascii")
        written += 1
    print(f"{args.file}: {written} entry dumps in {out}")
    return 0


def cmd_codes(args) -> int:
    """Subcommand: histogram of control codes."""
    hist: Counter = Counter()
    per_file: dict[str, Counter] = {}
    for f in iter_files(args.paths):
        a = load_archive(f)
        if a is None:
            continue
        stem = f.stem.upper()
        c: Counter = Counter()
        for e in a.entries:
            for s in strings_of_entry(stem, e):
                for b in s:
                    if b < 0x20 or b >= 0x80:
                        c[b] += 1
        if c:
            per_file[f.name] = c
            hist.update(c)
    if args.json:
        json.dump({"total": {f"0x{k:02x}": v for k, v in sorted(hist.items())},
                   "per_file": {n: {f"0x{k:02x}": v for k, v in sorted(c.items())} for n, c in per_file.items()}},
                  sys.stdout, indent=1)
        print()
    else:
        for k, v in sorted(hist.items()):
            print(f"0x{k:02x}: {v}")
    return 0


def _sound_rows(f: Path):
    """The sound entries of one file."""
    a = load_archive(f)
    if a is None:
        return []
    names = sound_names(a.entries[0]) if f.stem.upper() == "SOUND" and a.entries else []
    rows = []
    for i, e in enumerate(a.entries):
        w = parse_wav(e)
        if w is None:
            continue
        nm = names[i - 1] if f.stem.upper() == "SOUND" and 0 < i <= len(names) else None
        rows.append({"entry": i, "bytes": len(e), "channels": w.channels, "rate": w.rate, "bits": w.bits,
                     "data_bytes": w.data_bytes, "seconds": round(w.seconds, 3), "name": nm,
                     "chunks": [t for t, _ in w.chunks], "riff_size_ok": w.riff_size_ok})
    return rows


def cmd_sound(args) -> int:
    """Subcommand: lists the sounds."""
    result = {}
    for f in iter_files(args.files):
        rows = _sound_rows(f)
        if rows:
            result[f.name] = rows
    if args.json:
        json.dump(result, sys.stdout, indent=1)
        print()
    else:
        for n, rows in result.items():
            for r in rows:
                print(f"{n} #{r['entry']} {r['bytes']} B {r['channels']}ch {r['rate']} Hz {r['bits']} bit "
                      f"{r['seconds']} s {r['name'] or ''}")
    return 0


def cmd_sound_extract(args) -> int:
    """Subcommand: writes the sounds to files."""
    out = Path(args.outdir).resolve()
    if not _ensure_local(out):
        return 2
    f = Path(args.file)
    a = load_archive(f)
    if a is None:
        print(f"error: {f} is not an LBX archive", file=sys.stderr)
        return 2
    out.mkdir(parents=True, exist_ok=True)
    names = sound_names(a.entries[0]) if f.stem.upper() == "SOUND" and a.entries else []
    n = 0
    for i, e in enumerate(a.entries):
        if parse_wav(e) is None:
            continue
        nm = names[i - 1] if 0 < i <= len(names) else ""
        (out / f"{f.stem.upper()}_{i:03d}{'_' + nm if nm else ''}.wav").write_bytes(e)
        n += 1
    print(f"{f}: {n} WAV files in {out}")
    return 0


def digest_file(path: Path):
    """Yield "key crc" lines. T = text entry (key: file, entry, kind, count, size, strings, codes; CRC over every string
    as u32 length + bytes), S = WAV entry (key: file, entry, bytes, channels, rate, bits, data bytes, RIFF length ok,
    chunk count, sound name; CRC over "tag:size;" of the chunk list). The C++ data test (tests/formats/text_data_test.cpp,
    env MOO2_TEXT_DIGESTS) compares its own parse against these lines."""
    a = load_archive(path)
    if a is None:
        return
    stem = path.stem.upper()
    names = sound_names(a.entries[0]) if stem == "SOUND" and a.entries else []
    for i, e in enumerate(a.entries):
        lay = entry_layout(stem, i, e)
        if lay["kind"] not in ("other", "empty"):
            strings = strings_of_entry(stem, e)
            codes = sum(1 for s in strings for b in s if b < 0x20 or b >= 0x80)
            crc = 0
            for s in strings:
                crc = zlib.crc32(struct.pack("<I", len(s)) + s, crc)
            yield (f"T {path.name} {i} {lay['kind']} {lay.get('count', 0)} {lay.get('size', 0)} {len(strings)} "
                   f"{codes} {crc & 0xFFFFFFFF:08x}")
        w = parse_wav(e)
        if w is not None:
            nm = names[i - 1] if 0 < i <= len(names) else "-"
            crc = zlib.crc32("".join(f"{t}:{n};" for t, n in w.chunks).encode("latin-1"))
            yield (f"S {path.name} {i} {len(e)} {w.channels} {w.rate} {w.bits} {w.data_bytes} "
                   f"{int(w.riff_size_ok)} {len(w.chunks)} {nm} {crc & 0xFFFFFFFF:08x}")


def cmd_records(args) -> int:
    """leaders / help / firepts: decoded numeric records of one archive (game data: output stays on the console)."""
    a = load_archive(Path(args.file))
    if a is None or not a.entries:
        print(f"{args.file}: not an LBX archive", file=sys.stderr)
        return 2
    e = a.entries[0]
    if args.cmd == "leaders":
        rows = [{"index": r.index, "name": r.name.decode("latin-1"), "title": r.title.decode("latin-1"), "kind": r.kind,
                 "start_xp": r.start_xp, "common_skills": f"0x{r.common_skills:08x}",
                 "kind_skills": f"0x{r.kind_skills:08x}", "tech_gifts": list(r.tech_gifts), "portrait": r.portrait,
                 "status": r.status, "owner": r.owner} for r in parse_leaders(e)]
    elif args.cmd == "help":
        rows = [{"index": r.index, "title": r.title.decode("latin-1"), "picture": r.picture_archive.decode("latin-1"),
                 "entry": r.picture_entry, "frame": r.picture_frame, "category": r.category,
                 "next": r.next_record, "text_length": len(r.text)} for r in parse_help_records(e)]
    else:
        rows = [{"set": i, "groups": len(g), "first_group": g[0]} for i, g in enumerate(parse_fire_points(e))]
    if not rows:
        print(f"{args.file}: entry 0 does not have the {args.cmd} record shape", file=sys.stderr)
        return 1
    if args.json:
        json.dump(rows, sys.stdout, indent=1)
        print()
    else:
        for r in rows:
            print(" ".join(f"{k}={v}" for k, v in r.items()))
    return 0


def cmd_digest(args) -> int:
    """Subcommand: hashes of the text entries."""
    for p in iter_files([args.dir]):
        for line in digest_file(p):
            print(line)
    return 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-v", "--verbose", action="store_true")
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name, fn, arg in (("tables", cmd_tables, "files"), ("survey", cmd_survey, "paths"),
                          ("codes", cmd_codes, "paths"), ("sound", cmd_sound, "files")):
        p = sub.add_parser(name)
        p.add_argument(arg, nargs="+")
        p.add_argument("--json", action="store_true")
        p.set_defaults(func=fn)
    p = sub.add_parser("dump")
    p.add_argument("file")
    p.add_argument("outdir")
    p.set_defaults(func=cmd_dump)
    for name in ("leaders", "help", "firepts"):
        p = sub.add_parser(name)
        p.add_argument("file")
        p.add_argument("--json", action="store_true")
        p.set_defaults(func=cmd_records)
    p = sub.add_parser("digest")
    p.add_argument("dir")
    p.set_defaults(func=cmd_digest)
    p = sub.add_parser("sound-extract")
    p.add_argument("file")
    p.add_argument("outdir")
    p.set_defaults(func=cmd_sound_extract)
    args = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
