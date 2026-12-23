#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Reader/writer for Master of Orion II .LBX archives (own implementation, Python 3 stdlib only).

Library: parse_lbx(), build_lbx(), guess_entry_type(), classify_file().
CLI (run as `py -3 -I original/tools/lbx.py ...`):
    list FILE...        entries, offsets, sizes, guessed entry type
    survey PATH...      per-file summary of guessed entry types (hypothesis, see docs/re/formats/lbx.md)
    roundtrip PATH...   parse, rewrite, byte-compare; exit code 1 if any LBX differs
    extract FILE OUTDIR dump entries as files; OUTDIR must be inside <repo>/local/ (git-ignored, game data!)

Layout (see docs/re/formats/lbx.md): u16 count, u32 magic 0x0000FEAD, u16 version/flags, u32 offsets[count+1]
(last = file size), padding up to offsets[0], entry data back to back.
"""
from __future__ import annotations

import argparse
import logging
import struct
import sys
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

log = logging.getLogger("lbx")

MAGIC = 0x0000FEAD
HEADER_SIZE = 8  # count u16, magic u32, u16 version/flags
# Smacker video magics; the video LBX (INTRO, *FIN) are plain Smacker files with the extension .LBX
VIDEO_MAGICS = (b"SMK2", b"SMK4")


class LbxError(Exception):
    """Any problem with an LBX file; the message names the file, offset and values involved."""


class NotLbxError(LbxError):
    """File is not an LBX archive (wrong magic); `kind` says what it looks like instead."""

    def __init__(self, msg: str, kind: str):
        super().__init__(msg)
        self.kind = kind


@dataclass
class Lbx:
    """A parsed archive: entries and what is needed to write it back byte for byte."""
    name: str
    version: int  # u16 at offset 6 (always 0 in the 1.31 data)
    offsets: list[int]  # count+1 offsets as stored
    pad: bytes  # bytes between the end of the offset table and offsets[0]
    entries: list[bytes]
    tail: bytes = b""  # bytes after the last offset (empty in all known files)

    @property
    def count(self) -> int:
        return len(self.entries)


def parse_lbx(data: bytes, name: str = "<memory>") -> Lbx:
    """Parses an archive; NotLbxError for video files and damaged tables."""
    size = len(data)
    if size < HEADER_SIZE:
        raise NotLbxError(f"{name}: {size} bytes, too short for an LBX header ({HEADER_SIZE})", "too-short")
    if data[:4] in VIDEO_MAGICS:
        raise NotLbxError(f"{name}: starts with {data[:4]!r}: video LBX (Smacker), not an archive", "video")
    count, magic, version = struct.unpack_from("<HIH", data, 0)
    if magic != MAGIC:
        raise NotLbxError(f"{name}: offset 2: magic 0x{magic:08X}, expected 0x{MAGIC:08X}", "unknown")
    table_end = HEADER_SIZE + 4 * (count + 1)
    if table_end > size:
        raise LbxError(f"{name}: offset table of {count} entries ends at {table_end}, file has {size} bytes")
    offsets = list(struct.unpack_from(f"<{count + 1}I", data, HEADER_SIZE))
    if offsets[0] < table_end:
        raise LbxError(f"{name}: first offset {offsets[0]} lies inside the offset table (ends at {table_end})")
    for i in range(count):
        if offsets[i + 1] < offsets[i]:
            raise LbxError(f"{name}: offset table entry {i + 1} at file offset {HEADER_SIZE + 4 * (i + 1)}: "
                           f"{offsets[i + 1]} < previous {offsets[i]}")
    if offsets[-1] > size:
        raise LbxError(f"{name}: last offset {offsets[-1]} beyond file size {size}")
    if offsets[-1] != size:
        log.warning("%s: last offset %d != file size %d, keeping %d trailing bytes", name, offsets[-1], size,
                    size - offsets[-1])
    entries = [data[offsets[i]:offsets[i + 1]] for i in range(count)]
    log.debug("%s: %d entries, first offset %d, version field %d", name, count, offsets[0], version)
    return Lbx(name, version, offsets, data[table_end:offsets[0]], entries, data[offsets[-1]:])


def build_lbx(lbx: Lbx) -> bytes:
    """Serialise; offsets are recomputed from the entry sizes (so the round trip really tests them)."""
    count = lbx.count
    pos = HEADER_SIZE + 4 * (count + 1) + len(lbx.pad)
    offs = [pos]
    for e in lbx.entries:
        pos += len(e)
        offs.append(pos)
    out = bytearray(struct.pack("<HIH", count, MAGIC, lbx.version))
    out += struct.pack(f"<{count + 1}I", *offs)
    out += lbx.pad
    for e in lbx.entries:
        out += e
    out += lbx.tail
    return bytes(out)


def _u16(b: bytes, o: int) -> int:
    return struct.unpack_from("<H", b, o)[0]


def _u32(b: bytes, o: int) -> int:
    return struct.unpack_from("<I", b, o)[0]


def guess_entry_type(e: bytes) -> str:
    """Heuristic type of one entry (HYPOTHESIS, from headers and sizes only)."""
    n = len(e)
    if n == 0:
        return "empty"
    if e[:4] == b"RIFF" and e[8:12] == b"WAVE":
        return "wav"
    if e[:4] == b"FORM" and e[8:12] in (b"XDIR", b"XMID"):
        return "xmidi"
    if e[:4] == b"MThd":
        return "midi"
    if e[:8] == b"ELEBLST2":
        return "eleblst2"
    if e[:19] == b"Creative Voice File":
        return "voc"
    # image: u16 w, u16 h, u16 0, u16 frames, u16 ?, u16 flags, u32 frame offsets[frames+1], last == size
    if n >= 16:
        w, h, z, frames = struct.unpack_from("<HHHH", e, 0)
        if z == 0 and 1 <= frames <= 1024 and 0 < w <= 4096 and 0 < h <= 4096 and 12 + 4 * (frames + 1) <= n:
            offs = struct.unpack_from(f"<{frames + 1}I", e, 12)
            if offs[-1] == n and all(offs[i] <= offs[i + 1] for i in range(frames)) and offs[0] >= 12 + 4 * (frames + 1):
                return "image" if frames == 1 else "image-anim"
    # text/record table: u16 count, u16 record size, count*size records
    if n >= 4:
        cnt, rec = struct.unpack_from("<HH", e, 0)
        if cnt >= 1 and rec >= 1 and 4 + cnt * rec == n:
            payload = e[4:]
            printable = sum(1 for c in payload if c == 0 or 32 <= c < 127)
            return "text-table" if printable >= 0.9 * len(payload) else "record-table"
    if n == 768:
        return "palette?"
    if n == 12544:
        # the palette entries of the font archives (256 x 4 colour bytes + 20 cursors,
        # docs/re/formats/lbx-palettes.md); same label as the C++ `lbx list`
        return "palette"
    if sum(1 for c in e if c in (0, 9, 10, 13) or 32 <= c < 127) >= 0.95 * n:
        return "text"
    return "other"


def classify_file(data: bytes, name: str = "<memory>") -> tuple[str, Lbx | None]:
    """('lbx', Lbx) | ('video', None) | ('other', None)."""
    try:
        return "lbx", parse_lbx(data, name)
    except NotLbxError as e:
        return ("video" if e.kind == "video" else "other"), None


def roundtrip_bytes(data: bytes, name: str = "<memory>") -> bool:
    """Whether writing the parsed archive again gives the same bytes."""
    return build_lbx(parse_lbx(data, name)) == data


def iter_lbx_files(paths: list[str]):
    """The given files, and the LBX files of given folders."""
    for p in paths:
        pp = Path(p)
        if pp.is_dir():
            yield from sorted(f for f in pp.iterdir() if f.suffix.lower() == ".lbx")
        else:
            yield pp


# ---- CLI ----------------------------------------------------------------------------------------------------

def cmd_list(args) -> int:
    """list: entries with offsets and sizes."""
    rc = 0
    for f in iter_lbx_files(args.files):
        data = f.read_bytes()
        kind, lbx = classify_file(data, f.name)
        if lbx is None:
            extra = ""
            if kind == "video":
                w, h, frames = struct.unpack_from("<III", data, 4)
                extra = f" (Smacker {data[:4].decode()}, {w}x{h}, {frames} frames)"
            print(f"{f.name}: {kind} format{extra}, {len(data)} bytes")
            continue
        print(f"{f.name}: LBX, {lbx.count} entries, {len(data)} bytes, data starts at {lbx.offsets[0]}")
        for i, e in enumerate(lbx.entries):
            print(f"  {i:4d}  off={lbx.offsets[i]:9d}  size={len(e):9d}  {guess_entry_type(e)}")
    return rc


def cmd_survey(args) -> int:
    """survey: facts about many archives."""
    for f in iter_lbx_files(args.paths):
        data = f.read_bytes()
        kind, lbx = classify_file(data, f.name)
        if lbx is None:
            print(f"{f.name}\t{kind}")
            continue
        c = Counter(guess_entry_type(e) for e in lbx.entries)
        print(f"{f.name}\tlbx\t{lbx.count}\t" + " ".join(f"{k}={v}" for k, v in sorted(c.items())))
    return 0


def cmd_roundtrip(args) -> int:
    """roundtrip: checks that reading and writing changes nothing."""
    ok = diff = other = video = 0
    for f in iter_lbx_files(args.paths):
        data = f.read_bytes()
        try:
            same = roundtrip_bytes(data, f.name)
        except NotLbxError as e:
            if e.kind == "video":
                video += 1
            else:
                other += 1
            log.info("%s", e)
            print(f"{f.name}: {e.kind}")
            continue
        except LbxError as e:
            diff += 1
            print(f"{f.name}: ERROR {e}")
            continue
        if same:
            ok += 1
            log.debug("%s: OK", f.name)
        else:
            diff += 1
            print(f"{f.name}: DIFFERS")
    print(f"round-trip: OK {ok}, differing {diff}, video {video}, other {other}")
    return 1 if diff else 0


def is_inside_repo_local(path: Path) -> bool:
    """The commit safety net: game data may only land in a git-ignored local/ tree of a repo checkout (the main
    checkout or one of its worktrees, recognised by .git next to local/; CLAUDE.md is not in public clones)."""
    path = path.resolve()
    return any(p.name == "local" and (p.parent / ".git").exists() for p in [path, *path.parents])


def cmd_extract(args) -> int:
    """extract: the entries into a folder below local/."""
    out = Path(args.outdir).resolve()
    if not is_inside_repo_local(out):
        print(f"refusing to extract to {out}: must be inside <repo>/local/", file=sys.stderr)
        return 2
    f = Path(args.file)
    data = f.read_bytes()
    lbx = parse_lbx(data, f.name)
    out.mkdir(parents=True, exist_ok=True)
    for i, e in enumerate(lbx.entries):
        t = guess_entry_type(e)
        ext = {"wav": "wav", "xmidi": "xmi", "midi": "mid"}.get(t, "bin")
        p = out / f"{f.stem}_{i:04d}.{ext}"
        p.write_bytes(e)
        log.debug("wrote %s (%d bytes, %s)", p, len(e), t)
    print(f"{f.name}: extracted {lbx.count} entries to {out}")
    return 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--verbose", "-v", action="store_true", help="debug logging")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("list"); p.add_argument("files", nargs="+"); p.set_defaults(fn=cmd_list)
    p = sub.add_parser("survey"); p.add_argument("paths", nargs="+"); p.set_defaults(fn=cmd_survey)
    p = sub.add_parser("roundtrip"); p.add_argument("paths", nargs="+"); p.set_defaults(fn=cmd_roundtrip)
    p = sub.add_parser("extract"); p.add_argument("file"); p.add_argument("outdir"); p.set_defaults(fn=cmd_extract)
    args = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    try:
        return args.fn(args)
    except LbxError as e:
        print(f"error: {e}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
