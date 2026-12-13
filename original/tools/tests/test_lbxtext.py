"""Tests for lbxtext.py with synthetic entries only (no game data). Run: py -3 -I -m unittest discover original/tools/tests"""
import contextlib
import io
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import lbx  # noqa: E402
import lbxtext as T  # noqa: E402


def table(count, size, payload):
    return struct.pack("<HH", count, size) + payload.ljust(count * size, b"\0")


def wav(channels=1, rate=22050, data=b"\x80" * 10, extra=b""):
    fmt = struct.pack("<HHIIHH", 1, channels, rate, rate * channels, channels, 8)
    body = b"WAVE" + b"fmt " + struct.pack("<I", 16) + fmt + b"data" + struct.pack("<I", len(data)) + data
    if len(data) & 1:
        body += b"\0"
    body += extra
    return b"RIFF" + struct.pack("<I", len(body)) + body


def archive(name, entries):
    pad = b"\0" * (2048 - 8 - 4 * (len(entries) + 1))
    offs, pos = [], 2048
    for e in entries:
        offs.append(pos)
        pos += len(e)
    offs.append(pos)
    head = struct.pack("<HIH", len(entries), lbx.MAGIC, 0) + struct.pack(f"<{len(offs)}I", *offs) + pad
    return head + b"".join(entries)


class TableTests(unittest.TestCase):
    def test_parse_table_exact_size_only(self):
        self.assertEqual(T.parse_table(table(3, 4, b"ab")).payload, b"ab".ljust(12, b"\0"))
        self.assertIsNone(T.parse_table(table(3, 4, b"") + b"x"))
        self.assertIsNone(T.parse_table(b"\x01\x00"))
        self.assertIsNone(T.parse_table(struct.pack("<HH", 0, 4)))

    def test_packed_strings_ignores_trailing_padding(self):
        self.assertEqual(T.packed_strings(b"ab\0\0cd\0\0\0\0"), [b"ab", b"", b"cd"])
        self.assertEqual(T.packed_strings(b"\0\0\0"), [])

    def test_record_strings_first_string_only(self):
        t = T.parse_table(table(2, 8, b"ab\0cd\0\0\0" + b"xyz"))
        self.assertEqual(T.record_strings(t), [b"ab", b"xyz"])

    def test_escape_and_codes(self):
        self.assertEqual(T.escape_text(b"a\x80b\\\n"), "a\\x80b\\\\\\x0a")
        self.assertEqual(T.split_codes(b"a\x83")[-1], ("code", 0x83))
        self.assertEqual(T.split_codes(b"a")[0], ("lit", 97))


class LayoutTests(unittest.TestCase):
    def test_packed_file(self):
        e = table(1, 20, b"one\0two\0three\0")
        lay = T.entry_layout("ESTRINGS", 0, e)
        self.assertEqual((lay["kind"], lay["strings"], lay["max_len"]), ("packed", 3, 5))
        self.assertEqual(T.strings_of_entry("RSTRING3", e), [b"one", b"two", b"three"])

    def test_message_and_empty_message(self):
        self.assertEqual(T.entry_layout("JIMTEXT", 0, table(1, 100, b"hello"))["kind"], "message")
        lay = T.entry_layout("JIMTEXT", 1, table(1, 100, b""))
        self.assertEqual((lay["kind"], lay["empty"]), ("message", True))

    def test_diplomacy_slots(self):
        payload = bytes((1, 2)) + b"first".ljust(200, b"\0") + b"second".ljust(200, b"\0")
        e = table(1, 5202, payload)
        lay = T.entry_layout("DIPLOMSE", 0, e)
        self.assertEqual((lay["kind"], lay["slots_used"], lay["header"]), ("diplomacy", 2, [1, 2]))
        self.assertEqual(T.strings_of_entry("DIPLOMSE", e), [b"first", b"second"])

    def test_headerless_strings_and_binary(self):
        e = b"Alpha\0Beta\0Gamma\0"
        self.assertEqual(T.entry_layout("TECHNAME", 0, e)["kind"], "packed-noheader")
        self.assertEqual(T.entry_layout("TECHNAME", 0, bytes(range(1, 40)))["kind"], "binary")

    def test_image_archive_raw_bitmap_is_not_text(self):
        # raw bitmaps look like tables (u16 w, u16 h, w*h bytes): only data archives are classified
        self.assertEqual(T.entry_layout("RACEICON", 0, table(4, 4, b"ab"))["kind"], "other")

    def test_records_text_and_mixed(self):
        self.assertEqual(T.entry_layout("SHIPNAME", 0, table(2, 16, b"Name"))["kind"], "records-text")
        self.assertEqual(T.entry_layout("HERODATA", 0, table(2, 8, b"\x01\x02"))["kind"], "records-mixed")


class SoundTests(unittest.TestCase):
    def test_parse_wav(self):
        w = T.parse_wav(wav(2, 22050, b"\x80" * 44100, extra=b"LIST" + struct.pack("<I", 4) + b"INFO"))
        self.assertEqual((w.channels, w.rate, w.bits, w.data_bytes), (2, 22050, 8, 44100))
        self.assertAlmostEqual(w.seconds, 1.0)
        self.assertEqual([c for c, _ in w.chunks], ["fmt ", "data", "LIST"])
        self.assertTrue(w.riff_size_ok)

    def test_parse_wav_rejects(self):
        self.assertIsNone(T.parse_wav(b"RIFF\0\0\0\0WAVEjunk"))
        self.assertIsNone(T.parse_wav(b"hello"))

    def test_sound_names_stop_at_first_empty_slot(self):
        e = b"ONE".ljust(20, b"\0") + b"TWO".ljust(20, b"\0") + b"\0" * 20 + b"STALE".ljust(20, b"\0")
        self.assertEqual(T.sound_names(e), ["ONE", "TWO"])


class CliTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        d = Path(self.tmp.name)
        (d / "SOUND.LBX").write_bytes(archive("SOUND", [b"ONE".ljust(20, b"\0"), wav(), wav(2)]))
        (d / "JIMTEXT.LBX").write_bytes(archive("JIMTEXT", [table(1, 100, b"hi\x83"), table(1, 100, b"")]))
        self.dir = d

    def run_cli(self, *argv):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = T.main(list(argv))
        return rc, out.getvalue()

    def test_tables_json(self):
        rc, out = self.run_cli("tables", str(self.dir / "JIMTEXT.LBX"), "--json")
        self.assertEqual(rc, 0)
        rows = json.loads(out)["JIMTEXT.LBX"]
        self.assertEqual([r["kind"] for r in rows], ["message", "message"])

    def test_survey_and_codes(self):
        rc, out = self.run_cli("survey", str(self.dir), "--json")
        self.assertEqual(json.loads(out)["entries_by_kind"], {"message": 2})
        rc, out = self.run_cli("codes", str(self.dir), "--json")
        self.assertEqual(json.loads(out)["total"], {"0x83": 1})

    def test_sound_listing_names(self):
        rc, out = self.run_cli("sound", str(self.dir / "SOUND.LBX"), "--json")
        rows = json.loads(out)["SOUND.LBX"]
        self.assertEqual([(r["entry"], r["channels"]) for r in rows], [(1, 1), (2, 2)])
        self.assertEqual(rows[0]["name"], "ONE")

    def test_digest_lines(self):
        rc, out = self.run_cli("digest", str(self.dir))
        lines = out.splitlines()
        self.assertEqual(rc, 0)
        self.assertEqual([l.split()[:3] for l in lines if l.startswith("S ")],
                         [["S", "SOUND.LBX", "1"], ["S", "SOUND.LBX", "2"]])
        self.assertIn("T JIMTEXT.LBX 0 message 1 100 1 1 ", [l[:len("T JIMTEXT.LBX 0 message 1 100 1 1 ")] for l in lines])
        self.assertTrue(any(l.startswith("S SOUND.LBX 1 ") and " ONE " in l for l in lines))

    def test_dump_refuses_outside_local(self):
        with contextlib.redirect_stderr(io.StringIO()):
            rc, _ = self.run_cli("dump", str(self.dir / "JIMTEXT.LBX"), str(self.dir / "out"))
        self.assertEqual(rc, 2)
        with contextlib.redirect_stderr(io.StringIO()):
            rc, _ = self.run_cli("sound-extract", str(self.dir / "SOUND.LBX"), str(self.dir / "out"))
        self.assertEqual(rc, 2)


if __name__ == "__main__":
    unittest.main()
