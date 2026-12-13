#!/usr/bin/env python3
"""Text/record tables and sound entries of Master of Orion II .LBX archives (own implementation, stdlib only).

Library:
    parse_table(entry)          -> Table (u16 count, u16 record size, count*size payload) or None
    packed_strings(payload)     -> NUL separated strings of a packed string block
    record_strings(table)       -> first NUL terminated string of every record
    escape_text(raw)            -> printable text, control/high bytes as \\xNN
    split_codes(raw)            -> list of (kind, value) with control codes separated from literal bytes
    parse_wav(entry)            -> WavInfo (RIFF/WAVE header, chunk list, duration)
    sound_names(entry0)         -> names of the SOUND.LBX name list (entry 0)
CLI (run as `py -3 -I original/tools/lbxtext.py ...`; `--json` on every command that reports):
    tables FILE...              layout of every text/record table entry (count, record size, kind, string stats)
    survey PATH...              totals per layout kind over directories or files
    dump FILE OUTDIR            text dump of every table entry (game data: OUTDIR must be inside <repo>/local/)
    codes PATH...               histogram of control codes (bytes < 0x20 and >= 0x80) inside the strings
    sound FILE...               WAV entries: format, sample rate, duration, name from the SOUND name list
    sound-extract FILE OUTDIR   write the WAV entries as .wav files (game data: OUTDIR must be inside <repo>/local/)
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
    for p in lbx.iter_lbx_files(paths):
        yield p


def load_archive(path: Path) -> lbx.Lbx | None:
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


# --- WAV --------------------------------------------------------------------------------------------------------

@dataclass
class WavInfo:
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
    if not is_inside_repo_local(out):
        print(f"error: {out} is outside <repo>/local/; text and sounds are game data and must stay in local/",
              file=sys.stderr)
        return False
    return True


def cmd_dump(args) -> int:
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


def cmd_digest(args) -> int:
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
