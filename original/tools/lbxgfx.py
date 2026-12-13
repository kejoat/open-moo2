#!/usr/bin/env python3
"""Decoder for the picture, palette and font entries inside Master of Orion II .LBX archives (own code, stdlib only).

Spec: docs/re/formats/lbx-images.md, lbx-palettes.md, lbx-fonts.md. Library:
    parse_picture(), decode_frames()             picture entries (RLE sprites, raw bitmaps, embedded palette parts)
    parse_palette_entry(), compose_palette()     the 256-colour palettes (+ mouse cursors) of the font archives
    parse_font_file(), decode_glyph(), render_text()   the font entry 0 of the font archives
    write_png()                                  minimal PNG writer (RGBA, zlib)
CLI (run as `py -3 -I original/tools/lbxgfx.py ...`):
    info FILE [ENTRY...]                  header of picture entries
    png FILE ENTRY OUTDIR [--frames] [--palette FONTFILE:N] [--base-palette ...]
    palette FONTFILE OUTDIR               swatches + cursors of every palette entry
    font FONTFILE OUTDIR [--palette ...]  glyph sheets of the six fonts
    survey DIR [--json]                   decode every picture/palette/font entry of every LBX in DIR
OUTDIR must be inside <repo>/local/ (git-ignored): the output is game data and must never be committed.
"""
from __future__ import annotations

import argparse
import json
import logging
import struct
import sys
import zlib
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import lbx  # noqa: E402  (sibling module)

log = logging.getLogger("lbxgfx")


class GfxError(Exception):
    """Malformed or unsupported graphics entry; the message names the entry, frame, offset and values."""


# ---- pictures ---------------------------------------------------------------------------------------------------

PIC_HEADER = 12  # u16 w, u16 h, u16 current frame, u16 frame count, u8 loop frame, u8 key interval, u8 0, u8 flags
KIND_RLE, KIND_RAW, KIND_SCREEN = 0, 1, 2
FLAG_KIND = 0x03       # bits 0-1: frame coding (0 RLE sprite, 1 raw bitmap, 2 screen-sized background, 3 invalid)
FLAG_FULL_STORE = 0x04  # hypothesis: every frame is complete (see spec)
FLAG_GLASS = 0x08      # pixel values 0xF0..0xFF are translucent ("glass") colours
FLAG_PALETTE = 0x10    # a palette part follows the frame offset table
FLAG_LOOP_MODE = 0x20  # alternative end-of-animation rule (see spec)
GLASS_FIRST = 0xF0
RLE_END_ROWS = 1000    # the row skip that ends every RLE frame in the files (any skip past the bottom works)


@dataclass
class PalettePart:
    start: int
    colours: list[tuple[int, int, int]]  # 6-bit VGA (0..63)
    flags: bytes  # first byte of every 4-byte colour (0 in the files)


@dataclass
class Picture:
    width: int
    height: int
    current_frame: int
    frame_count: int
    loop_frame: int
    key_interval: int  # 0: frame 0 is the only full frame; k > 0: frames 0, k, 2k ... start a new composition
    reserved: int
    flags: int
    frame_offsets: list[int]  # frame_count + 1 offsets from the entry start; the last one is the entry size
    palette: PalettePart | None = None

    @property
    def kind(self) -> int:
        return self.flags & FLAG_KIND

    @property
    def glass(self) -> bool:
        return bool(self.flags & FLAG_GLASS)


def parse_picture(e: bytes, name: str = "<entry>") -> Picture:
    if len(e) < PIC_HEADER + 8:
        raise GfxError(f"{name}: {len(e)} bytes, too short for a picture header")
    w, h, cur, n, loop, key, res, flags = struct.unpack_from("<HHHHBBBB", e, 0)
    if n < 1 or w == 0 or h == 0:
        raise GfxError(f"{name}: not a picture (width {w}, height {h}, frames {n})")
    table_end = PIC_HEADER + 4 * (n + 1)
    if table_end > len(e):
        raise GfxError(f"{name}: frame offset table of {n} frames ends at {table_end}, entry has {len(e)} bytes")
    offs = list(struct.unpack_from(f"<{n + 1}I", e, PIC_HEADER))
    if offs[-1] != len(e) or any(offs[i] > offs[i + 1] for i in range(n)):
        raise GfxError(f"{name}: frame offsets {offs[:4]}...{offs[-1]} not ascending to the entry size {len(e)}")
    pic = Picture(w, h, cur, n, loop, key, res, flags, offs)
    data_start = table_end
    if flags & FLAG_PALETTE:
        if table_end + 4 > len(e):
            raise GfxError(f"{name}: palette flag set but no room for the palette header at {table_end}")
        start, count = struct.unpack_from("<hh", e, table_end)
        end = table_end + 4 + 4 * count
        if start < 0 or count < 0 or start + count > 256 or end > offs[0]:
            raise GfxError(f"{name}: palette part start {start} count {count} (ends at {end}, frame 0 at {offs[0]})")
        raw = e[table_end + 4:end]
        pic.palette = PalettePart(start, [tuple(raw[4 * i + 1:4 * i + 4]) for i in range(count)],
                                  bytes(raw[0::4]))
        data_start = end
    if offs[0] < data_start:
        raise GfxError(f"{name}: frame 0 at {offs[0]} overlaps the header ({data_start} bytes)")
    return pic


@dataclass
class Frame:
    pixels: bytearray  # width*height colour indices, row-major
    mask: bytearray  # 1 where a pixel was drawn, 0 = transparent
    used: int = 0  # bytes of the frame data consumed by the decoder
    size: int = 0  # bytes between this frame's offset and the next one


def _draw_rle(e: bytes, pic: Picture, idx: int, px: bytearray, mask: bytearray, name: str) -> int:
    """Draw one RLE frame onto px/mask; returns the bytes consumed. Layout: u16 (ignored, 1 in the files),
    u16 first row, then records (u16 count, u16 value): count 0 = go down `value` rows (back to column 0),
    otherwise skip `value` pixels and copy `count` pixel bytes, then align to an even offset."""
    w, h = pic.width, pic.height
    start, end = pic.frame_offsets[idx], pic.frame_offsets[idx + 1]
    if end - start < 4:
        raise GfxError(f"{name} frame {idx}: {end - start} bytes, too short for an RLE frame")
    y = struct.unpack_from("<H", e, start + 2)[0]
    p = start + 4
    x = 0
    while y < h:
        if p + 4 > end:
            raise GfxError(f"{name} frame {idx}: data ends at {p - start} of {end - start} bytes in row {y}")
        count, value = struct.unpack_from("<HH", e, p)
        p += 4
        if count == 0:
            y += value
            x = 0
            continue
        x += value
        if p + count > end:
            raise GfxError(f"{name} frame {idx}: run of {count} at offset {p - start} passes the frame end "
                           f"({end - start})")
        if x + count > w:
            raise GfxError(f"{name} frame {idx}: run x={x} count={count} passes the width {w} in row {y}")
        row = y * w + x
        px[row:row + count] = e[p:p + count]
        mask[row:row + count] = b"\x01" * count
        x += count
        p += count + (count & 1)
    return p - start


def _draw_raw(e: bytes, pic: Picture, idx: int, px: bytearray, mask: bytearray, name: str) -> int:
    """Raw bitmap frame: width*height bytes, row-major; value 0 is transparent."""
    n = pic.width * pic.height
    start, end = pic.frame_offsets[idx], pic.frame_offsets[idx + 1]
    if end - start < n:
        raise GfxError(f"{name} frame {idx}: raw bitmap needs {n} bytes, frame has {end - start}")
    raw = e[start:start + n]
    for i, v in enumerate(raw):
        if v:
            px[i] = v
            mask[i] = 1
    return n


def decode_frame_alone(e: bytes, pic: Picture, idx: int, name: str = "<entry>") -> Frame:
    """Only the pixels stored in frame `idx` (for RLE animations usually a difference to the previous frame)."""
    n = pic.width * pic.height
    f = Frame(bytearray(n), bytearray(n), size=pic.frame_offsets[idx + 1] - pic.frame_offsets[idx])
    if pic.kind == KIND_RLE:
        f.used = _draw_rle(e, pic, idx, f.pixels, f.mask, name)
    elif pic.kind == KIND_RAW:
        f.used = _draw_raw(e, pic, idx, f.pixels, f.mask, name)
    else:
        raise GfxError(f"{name}: frame coding {pic.kind} (flags 0x{pic.flags:02X}) not supported")
    return f


def decode_frames(e: bytes, pic: Picture, name: str = "<entry>") -> list[Frame]:
    """Every frame as the game shows it: RLE frames are drawn over the previous ones, starting again on a blank
    picture at every key frame (frame 0, and every `key_interval`-th frame when that is > 0)."""
    out: list[Frame] = []
    n = pic.width * pic.height
    px, mask = bytearray(n), bytearray(n)
    for i in range(pic.frame_count):
        if pic.kind != KIND_RLE or i == 0 or (pic.key_interval and i % pic.key_interval == 0):
            px, mask = bytearray(n), bytearray(n)
        f = Frame(px, mask, size=pic.frame_offsets[i + 1] - pic.frame_offsets[i])
        if pic.kind == KIND_RLE:
            f.used = _draw_rle(e, pic, i, px, mask, name)
        elif pic.kind == KIND_RAW:
            f.used = _draw_raw(e, pic, i, px, mask, name)
        else:
            raise GfxError(f"{name}: frame coding {pic.kind} (flags 0x{pic.flags:02X}) not supported")
        out.append(Frame(bytearray(px), bytearray(mask), f.used, f.size))
    return out


# ---- palettes ---------------------------------------------------------------------------------------------------

PALETTE_ENTRY_SIZE = 12544  # 256 * 4 colour bytes + 20 cursors of 24x24
CURSOR_SIZE = 24
CURSOR_COUNT = 20


@dataclass
class PaletteEntry:
    colours: list[tuple[int, int, int]]  # 256 colours, 6-bit VGA
    flags: bytes  # first byte of every colour (1 in the files)
    cursors: list[bytes]  # 20 images of 24x24 colour indices, 0 = transparent


def parse_palette_entry(e: bytes, name: str = "<entry>") -> PaletteEntry:
    if len(e) != PALETTE_ENTRY_SIZE:
        raise GfxError(f"{name}: palette entry has {len(e)} bytes, expected {PALETTE_ENTRY_SIZE}")
    cols = [tuple(e[4 * i + 1:4 * i + 4]) for i in range(256)]
    bad = [i for i, c in enumerate(cols) if max(c) > 63]
    if bad:
        raise GfxError(f"{name}: colour {bad[0]} = {cols[bad[0]]} is not a 6-bit VGA value")
    cs = CURSOR_SIZE * CURSOR_SIZE
    return PaletteEntry(cols, bytes(e[0:1024:4]), [bytes(e[1024 + i * cs:1024 + (i + 1) * cs])
                                                   for i in range(CURSOR_COUNT)])


def compose_palette(base: list[tuple[int, int, int]] | None, *parts: PalettePart) -> list[tuple[int, int, int]]:
    """Screen palette = a base palette (from a font archive) with the parts of the pictures drawn later on top."""
    pal = list(base) if base else [(0, 0, 0)] * 256
    for part in parts:
        if part is not None:
            pal[part.start:part.start + len(part.colours)] = part.colours
    return pal


def vga6_to_8(v: int) -> int:
    """6-bit DAC value to 8 bits the way DOSBox shows it (v*4 plus the top bits repeated), verified on screenshots."""
    return (v << 2) | (v >> 4)


# ---- fonts ------------------------------------------------------------------------------------------------------

FONT_GLASS = 64  # 16 glass colours of 4 bytes (percent, r, g, b) at the entry start
FONT_HEADER = 9052  # the font block that follows
FONT_COUNT = 6
FONT_SLOTS = 8  # height/spacing tables have 8 slots, only 6 fonts have glyph tables
FONT_GLYPHS = FONT_GLASS + FONT_HEADER  # 0x239C: glyph data; glyph offsets count from here
_TBL_HEIGHT, _TBL_HSPACE, _TBL_VSPACE, _TBL_WIDTH, _TBL_OFFSET = 1324, 1340, 1356, 1372, 2908


@dataclass
class Font:
    height: int  # rows per glyph
    hspace: int  # pixels added after every glyph
    vspace: int  # pixels added between lines
    widths: bytes  # 256 advance widths (without hspace)
    offsets: list[int]  # 256 glyph offsets from the glyph data start


@dataclass
class FontFile:
    glass: list[tuple[int, int, int, int]]  # 16 x (percent, r, g, b)
    fonts: list[Font]
    glyphs: bytes
    state: bytes = b""  # the 44+1280 bytes of run-time state stored in the file (zero in the files)


def parse_font_file(e: bytes, name: str = "<entry>") -> FontFile:
    if len(e) < FONT_GLYPHS:
        raise GfxError(f"{name}: font entry has {len(e)} bytes, needs at least {FONT_GLYPHS}")
    glass = [tuple(e[4 * i:4 * i + 4]) for i in range(16)]
    h = e[FONT_GLASS:FONT_GLYPHS]
    heights = struct.unpack_from(f"<{FONT_SLOTS}h", h, _TBL_HEIGHT)
    hsp = struct.unpack_from(f"<{FONT_SLOTS}h", h, _TBL_HSPACE)
    vsp = struct.unpack_from(f"<{FONT_SLOTS}h", h, _TBL_VSPACE)
    fonts = []
    for f in range(FONT_COUNT):
        widths = bytes(h[_TBL_WIDTH + 256 * f:_TBL_WIDTH + 256 * (f + 1)])
        offs = list(struct.unpack_from("<256I", h, _TBL_OFFSET + 1024 * f))
        fonts.append(Font(heights[f], hsp[f], vsp[f], widths, offs))
    return FontFile(glass, fonts, bytes(e[FONT_GLYPHS:]), bytes(h[:_TBL_HEIGHT]))


def decode_glyph(ff: FontFile, font: int, code: int, name: str = "<font>") -> list[list[int]]:
    """Rows of colour-slot values (0 = transparent, v >= 1 means colour slot v-1). Glyph coding, per row:
    byte 0x80 = end of row, 0x81..0xFF = skip (b & 0x7F) pixels, 0x01..0x7F = one pixel of slot b-1.
    Glyphs with width 0 are not drawn (their offset may point at the end of the data)."""
    fo = ff.fonts[font]
    w = fo.widths[code]
    rows = [[0] * w for _ in range(fo.height)]
    if w == 0:
        return rows
    p = fo.offsets[code]
    g = ff.glyphs
    for y in range(fo.height):
        x = 0
        while True:
            if p >= len(g):
                raise GfxError(f"{name} font {font} char {code}: glyph data ends in row {y}")
            b = g[p]
            p += 1
            if b == 0x80:
                break
            if b > 0x80:
                x += b & 0x7F
                continue
            if x < w:
                rows[y][x] = b
            elif b:
                # the game draws it anyway (no clipping to the advance width); keep the pixel visible
                rows[y].extend([0] * (x + 1 - len(rows[y])))
                rows[y][x] = b
            x += 1
    return rows


def render_text(ff: FontFile, font: int, text: bytes, colours: list[int]) -> tuple[int, int, dict]:
    """Pixels {(x, y): colour index} of a string drawn at (0, 0); colours = the 8 colour slots."""
    fo = ff.fonts[font]
    x = 0
    out: dict[tuple[int, int], int] = {}
    for c in text:
        for y, row in enumerate(decode_glyph(ff, font, c)):
            for dx, v in enumerate(row):
                if v:
                    out[(x + dx, y)] = colours[(v - 1) & 7]
        x += fo.widths[c] + fo.hspace
    return x, fo.height, out


# ---- PNG --------------------------------------------------------------------------------------------------------

def write_png(path: Path, width: int, height: int, rgba: bytes) -> None:
    if len(rgba) != width * height * 4:
        raise ValueError(f"{path}: {len(rgba)} RGBA bytes for {width}x{height}")

    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + rgba[y * width * 4:(y + 1) * width * 4] for y in range(height))
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))
    path.write_bytes(png)


def frame_rgba(pic: Picture, f: Frame, pal: list[tuple[int, int, int]], glass=None) -> bytes:
    """RGBA of a frame; transparent where nothing is drawn. Glass pixels become the glass colour with the glass
    percentage as alpha (the game blends them with the background, see the spec)."""
    lut = [bytes((vga6_to_8(r), vga6_to_8(g), vga6_to_8(b), 255)) for r, g, b in pal]
    out = bytearray(len(f.pixels) * 4)
    for i, (v, m) in enumerate(zip(f.pixels, f.mask)):
        if not m:
            continue
        if pic.glass and v >= GLASS_FIRST:
            pct, r, g, b = glass[v - GLASS_FIRST] if glass else (50, 0, 0, 0)
            out[4 * i:4 * i + 4] = bytes((vga6_to_8(min(r, 63)), vga6_to_8(min(g, 63)), vga6_to_8(min(b, 63)),
                                          min(255, pct * 255 // 100)))
        else:
            out[4 * i:4 * i + 4] = lut[v]
    return bytes(out)


# ---- CLI --------------------------------------------------------------------------------------------------------

def _require_local(outdir: str) -> Path:
    out = Path(outdir).resolve()
    if not lbx.is_inside_repo_local(out):
        raise SystemExit(f"refusing to write to {out}: must be inside <repo>/local/ (game data, never commit)")
    out.mkdir(parents=True, exist_ok=True)
    return out


def _entries(path: str) -> lbx.Lbx:
    p = Path(path)
    return lbx.parse_lbx(p.read_bytes(), p.name)


def _palette_arg(spec: str | None) -> list[tuple[int, int, int]] | None:
    """FONTFILE:N -> palette N (entry N+1) of that font archive."""
    if not spec:
        return None
    f, _, n = spec.rpartition(":")
    a = _entries(f)
    return parse_palette_entry(a.entries[int(n) + 1], f"{f}:{int(n) + 1}").colours


def cmd_info(args) -> int:
    a = _entries(args.file)
    idx = [int(i) for i in args.entry] or range(a.count)
    for i in idx:
        e = a.entries[i]
        try:
            pic = parse_picture(e, f"{a.name}:{i}")
        except GfxError as ex:
            print(f"{i:4d}  not a picture ({ex})")
            continue
        pal = f" palette {pic.palette.start}+{len(pic.palette.colours)}" if pic.palette else ""
        print(f"{i:4d}  {pic.width}x{pic.height} frames {pic.frame_count} loop {pic.loop_frame} "
              f"key {pic.key_interval} flags 0x{pic.flags:02X} kind {pic.kind}{' glass' if pic.glass else ''}{pal}")
    return 0


def cmd_png(args) -> int:
    out = _require_local(args.outdir)
    a = _entries(args.file)
    name = f"{a.name}:{args.entry}"
    e = a.entries[args.entry]
    pic = parse_picture(e, name)
    glass = None
    if args.palette:
        f = args.palette.rpartition(":")[0]
        glass = parse_font_file(_entries(f).entries[0]).glass
    pal = compose_palette(_palette_arg(args.palette), *[parse_picture(_entries(s.rpartition(":")[0]).entries[
        int(s.rpartition(":")[2])]).palette for s in args.with_palette or []], pic.palette)
    frames = decode_frames(e, pic, name)
    sel = range(len(frames)) if args.frames else [min(args.frame, len(frames) - 1)]
    for i in sel:
        p = out / f"{Path(args.file).stem}_{args.entry:04d}_{i:03d}.png"
        write_png(p, pic.width, pic.height, frame_rgba(pic, frames[i], pal, glass))
        log.info("wrote %s", p)
    print(f"{name}: {len(sel)} frame(s) to {out}")
    return 0


def cmd_palette(args) -> int:
    out = _require_local(args.outdir)
    a = _entries(args.file)
    for i in range(1, a.count):
        pe = parse_palette_entry(a.entries[i], f"{a.name}:{i}")
        lut = [bytes((vga6_to_8(r), vga6_to_8(g), vga6_to_8(b), 255)) for r, g, b in pe.colours]
        sw = bytearray()
        for y in range(16 * 8):
            for x in range(16 * 8):
                sw += lut[(y // 8) * 16 + x // 8]
        write_png(out / f"{Path(args.file).stem}_palette{i - 1:02d}.png", 128, 128, bytes(sw))
        cur = bytearray()
        for y in range(CURSOR_SIZE):
            for c in pe.cursors:
                for x in range(CURSOR_SIZE):
                    v = c[y * CURSOR_SIZE + x]
                    cur += lut[v] if v else b"\0\0\0\0"
        write_png(out / f"{Path(args.file).stem}_cursors{i - 1:02d}.png", CURSOR_SIZE * CURSOR_COUNT, CURSOR_SIZE,
                  bytes(cur))
    print(f"{a.name}: {a.count - 1} palettes to {out}")
    return 0


def cmd_font(args) -> int:
    out = _require_local(args.outdir)
    a = _entries(args.file)
    ff = parse_font_file(a.entries[0], f"{a.name}:0")
    pal = _palette_arg(args.palette) or [(0, 0, 0)] + [(63, 63, 63)] * 255
    slots = [1 + i for i in range(8)]  # colour slot v drawn with palette index v (just to make them visible)
    lut = [bytes((vga6_to_8(r), vga6_to_8(g), vga6_to_8(b), 255)) for r, g, b in pal]
    for f, fo in enumerate(ff.fonts):
        cw = max(fo.widths) + 2
        ch = fo.height + 2
        W, H = cw * 16, ch * 16
        img = bytearray(b"\0\0\0\0" * W * H)
        for code in range(256):
            gx, gy = (code % 16) * cw + 1, (code // 16) * ch + 1
            for y, row in enumerate(decode_glyph(ff, f, code, a.name)):
                for x, v in enumerate(row):
                    if v and gx + x < W:
                        o = 4 * ((gy + y) * W + gx + x)
                        img[o:o + 4] = lut[slots[(v - 1) & 7]]
        write_png(out / f"{Path(args.file).stem}_font{f}.png", W, H, bytes(img))
    print(f"{a.name}: {len(ff.fonts)} fonts to {out}")
    return 0


def survey_file(path: Path) -> dict:
    """Decode every entry of one LBX; result counts per category and failures with reasons."""
    r = {"file": path.name, "pictures": 0, "picture_frames": 0, "picture_fail": [], "palettes": 0, "fonts": 0,
         "font_fail": [], "kinds": Counter(), "flags": Counter(), "leftover": Counter(), "other": Counter()}
    data = path.read_bytes()
    kind, a = lbx.classify_file(data, path.name)
    if a is None:
        r["other"][kind] += 1
        return r
    font_archive = len(a.entries) > 1 and all(len(e) == PALETTE_ENTRY_SIZE for e in a.entries[1:])
    for i, e in enumerate(a.entries):
        name = f"{path.name}:{i}"
        t = lbx.guess_entry_type(e)
        if font_archive:
            try:
                if i == 0:
                    ff = parse_font_file(e, name)
                    for f, fo in enumerate(ff.fonts):
                        for c in range(256):
                            decode_glyph(ff, f, c, name)
                    r["fonts"] += 1
                else:
                    parse_palette_entry(e, name)
                    r["palettes"] += 1
            except GfxError as ex:
                r["font_fail"].append(str(ex))
            continue
        if not t.startswith("image"):
            r["other"][t] += 1
            continue
        try:
            pic = parse_picture(e, name)
            frames = decode_frames(e, pic, name)
        except GfxError as ex:
            r["picture_fail"].append(str(ex))
            continue
        r["pictures"] += 1
        r["picture_frames"] += len(frames)
        r["kinds"][pic.kind] += 1
        r["flags"][f"0x{pic.flags:02X}"] += 1
        for f in frames:
            r["leftover"][f.size - f.used] += 1
    return r


def cmd_survey(args) -> int:
    tot = {"files": 0, "pictures": 0, "picture_frames": 0, "picture_fail": [], "palettes": 0, "fonts": 0,
           "font_fail": [], "kinds": Counter(), "flags": Counter(), "leftover": Counter(), "other": Counter()}
    for p in lbx.iter_lbx_files(args.paths):
        r = survey_file(p)
        tot["files"] += 1
        for k in ("pictures", "picture_frames", "palettes", "fonts"):
            tot[k] += r[k]
        for k in ("picture_fail", "font_fail"):
            tot[k] += r[k]
        for k in ("kinds", "flags", "leftover", "other"):
            tot[k].update(r[k])
        if not args.json:
            print(f"{r['file']}\tpictures={r['pictures']} frames={r['picture_frames']} palettes={r['palettes']} "
                  f"fonts={r['fonts']} failed={len(r['picture_fail']) + len(r['font_fail'])}")
    tot = {k: (dict(v) if isinstance(v, Counter) else v) for k, v in tot.items()}
    if args.json:
        print(json.dumps(tot, indent=1, sort_keys=True))
    else:
        print(f"total: {tot['files']} files, {tot['pictures']} pictures ({tot['picture_frames']} frames) decoded, "
              f"{len(tot['picture_fail'])} failed; {tot['palettes']} palettes, {tot['fonts']} font files, "
              f"{len(tot['font_fail'])} failed")
        print(f"kinds {tot['kinds']}  flags {tot['flags']}")
        print(f"unused bytes after the frame data: {dict(sorted(tot['leftover'].items()))}")
        for m in tot["picture_fail"] + tot["font_fail"]:
            print("FAIL", m)
    return 1 if tot["picture_fail"] or tot["font_fail"] else 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--verbose", "-v", action="store_true", help="debug logging")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("info", help="picture headers")
    p.add_argument("file")
    p.add_argument("entry", nargs="*")
    p.set_defaults(fn=cmd_info)
    p = sub.add_parser("png", help="picture entry to PNG (into <repo>/local/ only)")
    p.add_argument("file")
    p.add_argument("entry", type=int)
    p.add_argument("outdir")
    p.add_argument("--frame", type=int, default=0)
    p.add_argument("--frames", action="store_true", help="all frames")
    p.add_argument("--palette", help="base palette FONTFILE:N (palette N = entry N+1)")
    p.add_argument("--with-palette", action="append", help="also apply the palette part of LBXFILE:ENTRY first")
    p.set_defaults(fn=cmd_png)
    p = sub.add_parser("palette", help="palette swatches and cursors of a font archive")
    p.add_argument("file")
    p.add_argument("outdir")
    p.set_defaults(fn=cmd_palette)
    p = sub.add_parser("font", help="glyph sheets of a font archive")
    p.add_argument("file")
    p.add_argument("outdir")
    p.add_argument("--palette")
    p.set_defaults(fn=cmd_font)
    p = sub.add_parser("survey", help="decode every graphics entry of the LBX files")
    p.add_argument("paths", nargs="+")
    p.add_argument("--json", action="store_true")
    p.set_defaults(fn=cmd_survey)
    args = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    try:
        return args.fn(args)
    except (GfxError, lbx.LbxError) as ex:
        print(f"error: {ex}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
