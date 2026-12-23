# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests for lbx.py with synthetic archives only (no game data). Run: py -3 -I -m unittest discover original/tools/tests

Optional real-data check: set MOO2_LBX_DIR to a folder with .LBX files (read-only use).
"""
import os
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import lbx  # noqa: E402


def make_lbx(entries, pad_to=0x800, version=0):
    """Builds an LBX archive of the given entries."""
    count = len(entries)
    first = max(pad_to, 8 + 4 * (count + 1))
    offs = [first]
    for e in entries:
        offs.append(offs[-1] + len(e))
    out = struct.pack("<HIH", count, lbx.MAGIC, version) + struct.pack(f"<{count + 1}I", *offs)
    out += b"\0" * (first - len(out))
    return out + b"".join(entries)


def make_image(w=4, h=3, frames=1):
    """Builds a small picture entry."""
    hdr = 12 + 4 * (frames + 1)
    body = b"\x01" * 8
    offs = [hdr + i * len(body) for i in range(frames + 1)]
    return struct.pack("<HHHHHH", w, h, 0, frames, 0, 0) + struct.pack(f"<{frames + 1}I", *offs) + body * frames


def make_text_table(n=2, rec=8):
    """Builds a small text table entry."""
    return struct.pack("<HH", n, rec) + b"hello\0\0\0" * n


class RoundTrip(unittest.TestCase):
    def test_roundtrip_mixed(self):
        data = make_lbx([b"", make_image(), make_image(frames=3), make_text_table(), b"\xde\xad" * 5, b""])
        self.assertTrue(lbx.roundtrip_bytes(data, "synthetic"))

    def test_roundtrip_nonzero_padding_and_version(self):
        data = bytearray(make_lbx([b"abc", b"defg"], version=7))
        data[100] = 0x55  # padding is preserved, not assumed zero
        self.assertTrue(lbx.roundtrip_bytes(bytes(data)))

    def test_roundtrip_small_header_region(self):
        data = make_lbx([b"x" * 10], pad_to=0)
        self.assertEqual(lbx.parse_lbx(data).offsets[0], 8 + 8)
        self.assertTrue(lbx.roundtrip_bytes(data))

    def test_roundtrip_zero_entries(self):
        self.assertTrue(lbx.roundtrip_bytes(make_lbx([])))

    def test_entries_parsed(self):
        e = [b"one", b"", b"three!"]
        parsed = lbx.parse_lbx(make_lbx(e))
        self.assertEqual(parsed.entries, e)
        self.assertEqual(parsed.count, 3)


class Errors(unittest.TestCase):
    def test_too_short(self):
        with self.assertRaises(lbx.NotLbxError) as c:
            lbx.parse_lbx(b"\1\0", "a.lbx")
        self.assertIn("a.lbx", str(c.exception))

    def test_wrong_magic(self):
        with self.assertRaises(lbx.NotLbxError) as c:
            lbx.parse_lbx(b"\1\0\x11\x22\x33\x44\0\0" + b"\0" * 20, "b.lbx")
        self.assertEqual(c.exception.kind, "unknown")
        self.assertIn("0x44332211", str(c.exception))

    def test_video_variant_identified(self):
        kind, parsed = lbx.classify_file(b"SMK2" + b"\0" * 60, "v.lbx")
        self.assertEqual((kind, parsed), ("video", None))

    def test_table_beyond_file(self):
        with self.assertRaises(lbx.LbxError) as c:
            lbx.parse_lbx(struct.pack("<HIH", 1000, lbx.MAGIC, 0) + b"\0" * 16, "c.lbx")
        self.assertIn("1000", str(c.exception))

    def test_decreasing_offsets(self):
        d = bytearray(make_lbx([b"aaaa", b"bbbb"]))
        struct.pack_into("<I", d, 12, 0x700)  # offsets[1] < offsets[0]
        with self.assertRaises(lbx.LbxError) as c:
            lbx.parse_lbx(bytes(d), "d.lbx")
        self.assertIn("d.lbx", str(c.exception))

    def test_last_offset_beyond_file(self):
        d = make_lbx([b"aaaa"])
        with self.assertRaises(lbx.LbxError):
            lbx.parse_lbx(d[:-1], "e.lbx")


class Guess(unittest.TestCase):
    def test_types(self):
        g = lbx.guess_entry_type
        self.assertEqual(g(b""), "empty")
        self.assertEqual(g(make_image()), "image")
        self.assertEqual(g(make_image(frames=4)), "image-anim")
        self.assertEqual(g(make_text_table()), "text-table")
        self.assertEqual(g(b"RIFF\0\0\0\0WAVEfmt "), "wav")
        self.assertEqual(g(b"FORM\0\0\0\0XDIRINFO"), "xmidi")
        self.assertEqual(g(b"\x00\x01\x02\xff" * 7), "other")


class Cli(unittest.TestCase):
    def test_extract_refuses_outside_local(self):
        import tempfile
        with tempfile.TemporaryDirectory() as t:
            f = Path(t) / "x.lbx"
            f.write_bytes(make_lbx([b"abc"]))
            self.assertEqual(lbx.main(["extract", str(f), str(Path(t) / "out")]), 2)


@unittest.skipUnless(os.environ.get("MOO2_LBX_DIR"), "set MOO2_LBX_DIR to check real data")
class RealData(unittest.TestCase):
    def test_all_roundtrip(self):
        n = 0
        for f in sorted(Path(os.environ["MOO2_LBX_DIR"]).glob("*.LBX")):
            data = f.read_bytes()
            kind, parsed = lbx.classify_file(data, f.name)
            if parsed is not None:
                n += 1
                self.assertEqual(lbx.build_lbx(parsed), data, f.name)
        self.assertGreater(n, 0)


if __name__ == "__main__":
    unittest.main()
