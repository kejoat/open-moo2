# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests for lbxgfx.py with synthetic entries only (no game data). Run: py -3 -I -m unittest discover original/tools/tests

Optional real-data check: set MOO2_LBX_DIR to a folder with .LBX files (read-only use, nothing is written).
"""
import os
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import lbx  # noqa: E402
import lbxgfx as G  # noqa: E402


def rle_frame(top, rows):
    """rows: list of (row_skip_before, [(skip, pixels), ...]); ends with the usual (0, 1000) terminator."""
    out = struct.pack("<HH", 1, top)
    for i, (dy, runs) in enumerate(rows):
        if i:
            out += struct.pack("<HH", 0, dy)
        for skip, px in runs:
            out += struct.pack("<HH", len(px), skip) + bytes(px)
            if len(px) & 1:
                out += b"\0"
    return out + struct.pack("<HH", 0, 1000)


def picture(w, h, frames, flags=0, loop=0, key=0, palette=None, tail=b""):
    """palette: (start, [(r, g, b), ...]) -> palette part after the offset table."""
    head = 12 + 4 * (len(frames) + 1)
    pal = b""
    if palette:
        start, cols = palette
        pal = struct.pack("<hh", start, len(cols)) + b"".join(bytes((0, r, g, b)) for r, g, b in cols)
    offs = [head + len(pal)]
    for f in frames:
        offs.append(offs[-1] + len(f) + len(tail))
    return (struct.pack("<HHHHBBBB", w, h, 0, len(frames), loop, key, 0, flags)
            + struct.pack(f"<{len(frames) + 1}I", *offs) + pal + b"".join(f + tail for f in frames))


class PictureTest(unittest.TestCase):
    def test_header_fields(self):
        e = picture(4, 3, [rle_frame(0, [(0, [(0, [1, 2, 3, 4])])])], flags=0x24, loop=7, key=3)
        p = G.parse_picture(e)
        self.assertEqual((p.width, p.height, p.frame_count, p.loop_frame, p.key_interval, p.flags),
                         (4, 3, 1, 7, 3, 0x24))
        self.assertEqual(p.kind, G.KIND_RLE)
        self.assertFalse(p.translucent)
        self.assertIsNone(p.palette)

    def test_rle_runs_skips_rows_and_alignment(self):
        # row 1: skip 1, 3 pixels (odd: one pad byte); row 3 (two rows down): 2 pixels at x 0, 1 pixel at x 3
        f = rle_frame(1, [(0, [(1, [5, 6, 7])]), (2, [(0, [8, 9]), (1, [10])])])
        e = picture(4, 4, [f])
        fr = G.decode_frames(e, G.parse_picture(e))[0]
        self.assertEqual(list(fr.pixels), [0, 0, 0, 0, 0, 5, 6, 7, 0, 0, 0, 0, 8, 9, 0, 10])
        self.assertEqual(list(fr.mask), [0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 1, 1, 0, 1])
        self.assertEqual(fr.used, len(f))

    def test_zero_pixel_inside_a_run_is_drawn(self):
        e = picture(3, 1, [rle_frame(0, [(0, [(0, [0, 4, 0])])])])
        fr = G.decode_frames(e, G.parse_picture(e))[0]
        self.assertEqual(list(fr.mask), [1, 1, 1])  # runs are copied as they are; only skips are transparent

    def test_padding_after_the_terminator_is_ignored(self):
        e = picture(2, 1, [rle_frame(0, [(0, [(0, [1, 2])])])], tail=b"\0\0\0\0")
        fr = G.decode_frames(e, G.parse_picture(e))[0]
        self.assertEqual(fr.size - fr.used, 4)

    def test_top_row_below_the_picture_gives_an_empty_frame(self):
        e = picture(2, 2, [struct.pack("<HH", 1, 636)])
        fr = G.decode_frames(e, G.parse_picture(e))[0]
        self.assertEqual(sum(fr.mask), 0)

    def test_frames_are_drawn_over_the_previous_one(self):
        f0 = rle_frame(0, [(0, [(0, [1, 1, 1])])])
        f1 = rle_frame(0, [(0, [(1, [2])])])
        e = picture(3, 1, [f0, f1])
        frames = G.decode_frames(e, G.parse_picture(e))
        self.assertEqual(list(frames[0].pixels), [1, 1, 1])
        self.assertEqual(list(frames[1].pixels), [1, 2, 1])
        self.assertEqual(list(G.decode_frame_alone(e, G.parse_picture(e), 1).mask), [0, 1, 0])

    def test_complete_frames_stand_alone(self):
        f0 = rle_frame(0, [(0, [(0, [1, 1, 1])])])
        f1 = rle_frame(0, [(0, [(1, [2])])])
        e = picture(3, 1, [f0, f1], flags=0x04)
        frames = G.decode_frames(e, G.parse_picture(e))
        self.assertEqual(list(frames[1].mask), [0, 1, 0])

    def test_key_interval_restarts_on_a_blank_picture(self):
        f0 = rle_frame(0, [(0, [(0, [1, 1])])])
        f1 = rle_frame(0, [(0, [(1, [2])])])
        e = picture(2, 1, [f0, f1, f1, f1], key=2)
        frames = G.decode_frames(e, G.parse_picture(e))
        self.assertEqual(list(frames[1].pixels), [1, 2])
        self.assertEqual(list(frames[2].mask), [0, 1])  # frame 2 is a key frame: starts blank
        self.assertEqual(list(frames[3].mask), [0, 1])

    def test_raw_bitmap_zero_is_transparent(self):
        raw = bytes([0, 3, 4, 0, 5, 0])
        e = picture(3, 2, [raw], flags=0x01)
        p = G.parse_picture(e)
        self.assertEqual(p.kind, G.KIND_RAW)
        fr = G.decode_frames(e, p)[0]
        self.assertEqual(list(fr.pixels), list(raw))
        self.assertEqual(list(fr.mask), [0, 1, 1, 0, 1, 0])

    def test_embedded_palette_part(self):
        e = picture(1, 1, [rle_frame(0, [(0, [(0, [200])])])], flags=0x10, palette=(200, [(1, 2, 3), (63, 0, 9)]))
        p = G.parse_picture(e)
        self.assertEqual(p.palette.start, 200)
        self.assertEqual(p.palette.colours, [(1, 2, 3), (63, 0, 9)])
        pal = G.compose_palette([(5, 5, 5)] * 256, p.palette)
        self.assertEqual(pal[199], (5, 5, 5))
        self.assertEqual(pal[200], (1, 2, 3))
        self.assertEqual(pal[201], (63, 0, 9))

    def test_blend_pixels_of_translucent_pictures(self):
        e = picture(2, 1, [rle_frame(0, [(0, [(0, [7, 0xF1])])])], flags=0x08)
        p = G.parse_picture(e)
        fr = G.decode_frames(e, p)[0]
        blends = [(50, 0, 0, 0), (25, 63, 0, 0)] + [(0, 0, 0, 0)] * 14
        rgba = G.frame_rgba(p, fr, [(i % 64, 0, 0) for i in range(256)], blends)
        self.assertEqual(rgba[0:4], bytes((G.vga6_to_8(7), 0, 0, 255)))
        self.assertEqual(rgba[4:8], bytes((255, 0, 0, 63)))

    def test_errors_name_the_problem(self):
        with self.assertRaisesRegex(G.GfxError, "not ascending"):
            G.parse_picture(struct.pack("<HHHHBBBB", 1, 1, 0, 1, 0, 0, 0, 0) + struct.pack("<2I", 20, 999) + b"\0" * 8)
        bad_run = struct.pack("<HHHH", 1, 0, 5, 0) + b"\1" * 5 + b"\0"
        e = picture(3, 1, [bad_run])
        with self.assertRaisesRegex(G.GfxError, "passes the width 3"):
            G.decode_frames(e, G.parse_picture(e))
        short = struct.pack("<HHHH", 1, 0, 0, 0)  # no terminator: data ends
        e = picture(3, 2, [short])
        with self.assertRaisesRegex(G.GfxError, "data ends"):
            G.decode_frames(e, G.parse_picture(e))
        e = picture(3, 1, [b"\0" * 4], flags=0x02)
        with self.assertRaisesRegex(G.GfxError, "frame coding 2"):
            G.decode_frames(e, G.parse_picture(e))


def palette_entry(colours=None, cursor_value=0):
    """Builds a palette entry."""
    cols = colours or [(i % 64, (i * 3) % 64, (i * 7) % 64) for i in range(256)]
    return b"".join(bytes((1, r, g, b)) for r, g, b in cols) + bytes([cursor_value]) * (20 * 24 * 24)


class PaletteTest(unittest.TestCase):
    def test_palette_entry(self):
        pe = G.parse_palette_entry(palette_entry(cursor_value=9))
        self.assertEqual(pe.colours[5], (5, 15, 35))
        self.assertEqual(set(pe.flags), {1})
        self.assertEqual(len(pe.cursors), 20)
        self.assertEqual(pe.cursors[19][575], 9)

    def test_palette_entry_errors(self):
        with self.assertRaisesRegex(G.GfxError, "12544"):
            G.parse_palette_entry(b"\0" * 768)
        with self.assertRaisesRegex(G.GfxError, "6-bit"):
            G.parse_palette_entry(palette_entry([(64, 0, 0)] * 256))

    def test_vga_scaling(self):
        self.assertEqual([G.vga6_to_8(v) for v in (0, 1, 16, 32, 63)], [0, 4, 65, 130, 255])


def font_entry(glyphs, height=2, widths=None):
    """One font (slot 0) with the given glyph byte strings for codes 65.., the other five empty."""
    blends = bytes((50, 0, 0, 0)) + b"\0" * 60
    head = bytearray(G.FONT_BLOCK)
    struct.pack_into("<8h", head, 1324, height, 0, 0, 0, 0, 0, 0, 0)
    struct.pack_into("<8h", head, 1340, 1, 0, 0, 0, 0, 0, 0, 0)
    struct.pack_into("<8h", head, 1356, 2, 0, 0, 0, 0, 0, 0, 0)
    data = b""
    for i, g in enumerate(glyphs):
        head[1372 + 65 + i] = (widths or [3] * len(glyphs))[i]
        struct.pack_into("<I", head, 2908 + 4 * (65 + i), len(data))
        data += g
    return blends + bytes(head) + data


class FontTest(unittest.TestCase):
    def test_glyph_rows(self):
        # row 0: pixel slot 1, skip 1, pixel slot 2; row 1: skip 2, pixel slot 3
        e = font_entry([bytes([1, 0x81, 2, 0x80, 0x82, 3, 0x80])])
        ff = G.parse_font_file(e)
        self.assertEqual(ff.blends[0], (50, 0, 0, 0))
        fo = ff.fonts[0]
        self.assertEqual((fo.height, fo.hspace, fo.vspace, fo.widths[65]), (2, 1, 2, 3))
        self.assertEqual(G.decode_glyph(ff, 0, 65), [[1, 0, 2], [0, 0, 3]])

    def test_zero_width_glyph_is_empty(self):
        ff = G.parse_font_file(font_entry([b""], widths=[0]))
        self.assertEqual(G.decode_glyph(ff, 0, 65), [[], []])

    def test_render_text_uses_slots_and_spacing(self):
        e = font_entry([bytes([1, 0x80, 2, 0x80]), bytes([0x81, 1, 0x80, 0x80])], widths=[1, 2])
        ff = G.parse_font_file(e)
        width, height, px = G.render_text(ff, 0, b"AB", [10, 20, 30, 40, 50, 60, 70, 80])
        self.assertEqual((width, height), (1 + 1 + 2 + 1, 2))
        self.assertEqual(px, {(0, 0): 10, (0, 1): 20, (3, 0): 10})

    def test_lower_right_shadow_style(self):
        ff = G.parse_font_file(font_entry([bytes([1, 0x80, 0x80])], widths=[1]))
        px = G.render_styled(ff, 0, b"A", [7] * 8, style=1, outline=9)
        self.assertEqual(px, {(0, 0): 7, (1, 1): 9, (0, 1): 9, (1, 0): 9})
        self.assertEqual(len(G.render_styled(ff, 0, b"A", [7] * 8, style=4, outline=9)), 9)  # all 8 neighbours

    def test_truncated_glyph(self):
        ff = G.parse_font_file(font_entry([bytes([1, 0x80])]))
        with self.assertRaisesRegex(G.GfxError, "row 1"):
            G.decode_glyph(ff, 0, 65)


class PngTest(unittest.TestCase):
    def test_png_roundtrip(self):
        rgba = bytes(range(2 * 3 * 4))
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "t.png"
            G.write_png(p, 2, 3, rgba)
            b = p.read_bytes()
        self.assertEqual(b[:8], b"\x89PNG\r\n\x1a\n")
        w, h, depth, ctype = struct.unpack(">IIBB", b[16:26])
        self.assertEqual((w, h, depth, ctype), (2, 3, 8, 6))
        idat_len = struct.unpack(">I", b[33:37])[0]
        raw = zlib.decompress(b[41:41 + idat_len])
        self.assertEqual(b"".join(raw[r * 9 + 1:(r + 1) * 9] for r in range(3)), rgba)

    def test_output_only_into_local(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertFalse(lbx.is_inside_repo_local(Path(d)))
            (Path(d) / ".git").mkdir()
            self.assertTrue(lbx.is_inside_repo_local(Path(d) / "local" / "x"))
            with self.assertRaises(SystemExit):
                G._require_local(d)


class DigestTest(unittest.TestCase):
    def test_digest_lines_of_a_synthetic_archive(self):
        pic = picture(2, 1, [rle_frame(0, [(0, [(0, [3, 4])])])], palette=(10, [(1, 2, 3)]))
        e = [pic, b"zzzz"]
        data = struct.pack("<HIH", 2, lbx.MAGIC, 0) + struct.pack("<3I", 0x800, 0x800 + len(pic), 0x800 + len(pic) + 4)
        data += b"\0" * (0x800 - len(data)) + b"".join(e)
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "T.LBX"
            p.write_bytes(data)
            lines = list(G.digest_file(p))
        self.assertEqual([ln.split()[:4] for ln in lines], [["Q", "T.LBX", "0", "0"], ["P", "T.LBX", "0", "0"]])
        self.assertEqual(lines[1].split()[4], f"{zlib.crc32(bytes([3, 4]) + bytes([1, 1])) & 0xFFFFFFFF:08x}")
        self.assertEqual(lbx.guess_entry_type(b"\0" * 12544), "palette")


@unittest.skipUnless(os.environ.get("MOO2_LBX_DIR"), "set MOO2_LBX_DIR to check real files")
class RealDataTest(unittest.TestCase):
    def test_every_graphics_entry_decodes(self):
        files = list(lbx.iter_lbx_files([os.environ["MOO2_LBX_DIR"]]))
        fails = []
        pictures = 0
        for p in files:
            r = G.survey_file(p)
            fails += r["picture_fail"] + r["font_fail"]
            pictures += r["pictures"]
        self.assertGreater(pictures, 0)
        self.assertEqual(fails, [])


if __name__ == "__main__":
    unittest.main()
