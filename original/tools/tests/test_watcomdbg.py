# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests for watcomdbg.py with synthetic debug information built here (no game data).

Run: py -3 -I -m unittest discover original/tools/tests
"""
import io
import struct
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import watcomdbg as w  # noqa: E402

CODE_BASE, DATA_BASE = 0x10000, 0x170000


def pstr(s: str) -> bytes:
    """A length-prefixed string."""
    b = s.encode("latin-1")
    return bytes([len(b)]) + b


def rec(code: int, payload: bytes) -> bytes:
    """Length-prefixed record: total length (incl. the length byte), code, payload."""
    return bytes([len(payload) + 2, code]) + payload


def idx(i: int) -> bytes:
    """An index in the debug format."""
    return bytes([i]) if i < 0x80 else bytes([0x80 | (i >> 8), i & 0xFF])


def program_part(via_lfanew: bool = True) -> bytes:
    """MZ stub with an LE header (2 objects: code at CODE_BASE, data at DATA_BASE)."""
    prog = bytearray(0x200)
    prog[0:2] = b"MZ"
    le = 0x80
    struct.pack_into("<I", prog, 0x3C, le if via_lfanew else 0x40)
    prog[le:le + 12] = b"LE\x00\x00\x00\x00\x00\x00\x02\x00\x01\x00"
    objtab = 0xC4
    struct.pack_into("<II", prog, le + 0x40, objtab, 2)
    struct.pack_into("<6I", prog, le + objtab, 0x1000, CODE_BASE, 0x2045, 1, 1, 0)
    struct.pack_into("<6I", prog, le + objtab + 24, 0x800, DATA_BASE, 0x2043, 2, 1, 0)
    return bytes(prog)


def locals_block() -> bytes:
    """A debug block with local variables."""
    b = rec(0x12, struct.pack("<IH", 0x20, 2) + idx(2) + b"counter")  # module variable at 2:0x20
    b += rec(0x32, struct.pack("<IH", 0x10, 1))  # SET_BASE386 1:0x10
    main_at = len(b)
    b += rec(0x24, struct.pack("<IIHBBI", 0, 0x30, 0, 3, 2, 4) + idx(9) + b"\x30\x1c" + b"\x02\x30\x1c\x30\x1f"
             + b"main")
    b += rec(0x11, b"\x10\xfc" + idx(5) + b"p")  # [EBP-4]
    b += rec(0x11, b"\x21" + struct.pack("<IH", 0x40, 2) + idx(2) + b"calls")  # static local 2:0x40
    block_at = len(b)
    b += rec(0x23, struct.pack("<IIH", 8, 0x10, main_at))
    b += rec(0x11, b"\x12" + struct.pack("<i", -0x100) + idx(7) + b"s")  # [EBP-0x100] in the block
    b += rec(0x24, struct.pack("<IIHBBI", 0x30, 0x10, 0, 1, 1, 4) + idx(11) + b"\x00" + b"\x00" + b"helper")
    return b, main_at, block_at


def types_block() -> bytes:
    """A debug block with types."""
    t = rec(0x13, struct.pack("<I", 0))  # CUE_TABLE, offset patched below (no own index)
    t += rec(0x11, b"struct")  # 1
    t += rec(0x10, b"\x03int")  # 2
    t += rec(0x10, b"\x10unsigned char")  # 3
    t += rec(0x12, idx(0) + idx(3) + b"BYTE")  # 4
    t += rec(0x46, idx(4))  # 5: BYTE *
    t += rec(0x60, struct.pack("<HI", 2, 8))  # 6: struct, 2 fields, 8 bytes
    t += rec(0x63, struct.pack("<I", 4) + idx(2) + b"y")
    t += rec(0x61, b"\x00" + idx(2) + b"x")
    t += rec(0x12, idx(1) + idx(6) + b"point")  # 7: struct point
    t += rec(0x20, b"\x09" + idx(2))  # 8: int[10]
    t += rec(0x72, idx(2) + b"\x02" + idx(2) + idx(5))  # 9: int (*)(int, BYTE *)
    t += rec(0x50, struct.pack("<HB", 2, 0))  # 10: enum with 2 constants
    t += rec(0x51, b"\x00RED")
    t += rec(0x51, b"\x01BLUE")
    t += rec(0x72, idx(10 + 1) + b"\x00")  # 11: proc returning type 11 (itself: rendering must not loop)
    t += rec(0x14, b"")  # EOF; the cue table follows
    cue_off = len(t)
    names = b"game.c\x00game.h\x00"
    t += struct.pack("<H4H", 1, 2, 1, 100, 0) + struct.pack("<HHH", 2, 0, 7) + names
    t = t[:2] + struct.pack("<I", cue_off) + t[6:]
    return t


def lines_block() -> bytes:
    """A debug block with line numbers."""
    # addr_info entry of module 0 in segment 1 sits at offset 8 of the address class (after the seg_info header)
    return struct.pack("<IH", 8, 3) + struct.pack("<HI", 10, 0x10) + struct.pack("<HI", 11, 0x18) + \
        struct.pack("<HI", 0x8000 | 4, 0x30)


def debug_info(program: bytes, *, bad_order: bool = False, locals_override: bytes | None = None) -> bytes:
    """A whole synthetic debug information blob."""
    lang = b"C\x00"
    segs = struct.pack("<HH", 1, 2)
    loc, _, _ = locals_block()
    if locals_override is not None:
        loc = locals_override
    typ, lin = types_block(), lines_block()
    link_at = w.SECTION.size
    blocks_at = link_at + 4 * 4
    links = [blocks_at, blocks_at + len(loc), blocks_at + len(loc) + len(typ), blocks_at + len(loc) + len(typ) + len(lin)]
    body = struct.pack("<4I", *links) + loc + typ + lin
    mods = struct.pack("<H", 0) + struct.pack("<IHIHIH", link_at, 1, link_at + 4, 1, link_at + 8, 1) + pstr("src\\game.c")
    mods += struct.pack("<H", 0) + struct.pack("<IHIHIH", 0, 0, 0, 0, 0, 0) + pstr("lib")
    gbls = b"".join(struct.pack("<IHHB", off, seg, mi, kind) + pstr(name) for off, seg, mi, kind, name in [
        (0x10, 1, 0, w.GBL_CODE, "main_"), (0x40, 1, 0, w.GBL_CODE | w.GBL_STATIC, "helper_"),
        (0x80, 1, 1, w.GBL_CODE, "asmfn_"), (0x20, 2, 0, w.GBL_DATA, "_counter"),
        (0x100, 2, 1, w.GBL_DATA | w.GBL_STATIC, "_table")])
    addr = struct.pack("<IHH", 0, 1, 2) + struct.pack("<IH", 0x80, 0) + struct.pack("<IH", 0x20, 1)
    addr += struct.pack("<IHH", 0, 2, 2) + struct.pack("<IH", 0x100, 0) + struct.pack("<IH", 0x10, 1)
    mod_off = w.SECTION.size + len(body)
    gbl_off = mod_off + len(mods)
    addr_off = gbl_off + len(gbls)
    size = addr_off + len(addr)
    if bad_order:
        mod_off, gbl_off = gbl_off, mod_off
    section = w.SECTION.pack(mod_off, gbl_off, addr_off, size, 0) + body + mods + gbls + addr
    debug_size = len(lang) + len(segs) + len(section) + w.MASTER.size
    master = w.MASTER.pack(w.SIGNATURE, 3, 0, 1, 3, len(lang), len(segs), debug_size)
    return program + lang + segs + section + master


class ParseTest(unittest.TestCase):
    def setUp(self):
        self.info = w.parse(debug_info(program_part()))
        self.sec = self.info.sections[0]

    def test_header_tables_and_objects(self):
        h = self.info.header
        self.assertEqual((h.signature, h.exe_major, h.exe_minor, h.obj_major, h.obj_minor), (0x8386, 3, 0, 1, 3))
        self.assertEqual(self.info.start, 0x200)
        self.assertEqual(self.info.languages, ["C"])
        self.assertEqual(self.info.segments, [1, 2])
        self.assertEqual([(o.number, o.base) for o in self.info.objects], [(1, CODE_BASE), (2, DATA_BASE)])
        self.assertEqual(len(self.info.sections), 1)
        self.assertEqual([m.name for m in self.sec.modules], ["src\\game.c", "lib"])
        self.assertEqual(self.sec.modules[0].language, "C")
        self.assertEqual((self.sec.modules[0].types.entries, self.sec.modules[1].lines.entries), (1, 0))

    def test_le_found_by_pattern_when_lfanew_points_elsewhere(self):
        info = w.parse(debug_info(program_part(via_lfanew=False)))
        self.assertEqual([o.base for o in info.objects], [CODE_BASE, DATA_BASE])

    def test_globals_map_to_linear_addresses(self):
        g = {x.name: x for x in self.sec.globals}
        self.assertEqual(g["main_"].address, CODE_BASE + 0x10)
        self.assertEqual(g["_counter"].address, DATA_BASE + 0x20)
        self.assertTrue(g["helper_"].is_code and g["helper_"].is_static)
        self.assertTrue(g["_table"].is_data and not g["_table"].is_code)
        self.assertEqual(g["asmfn_"].module, 1)

    def test_address_ranges(self):
        r = [(a.segment, a.offset, a.size, a.module, a.info_offset) for a in self.sec.ranges]
        self.assertEqual(r, [(1, 0, 0x80, 0, 8), (1, 0x80, 0x20, 1, 14), (2, 0, 0x100, 0, 28), (2, 0x100, 0x10, 1, 34)])
        self.assertEqual(self.sec.ranges[1].address, CODE_BASE + 0x80)

    def test_routines_blocks_and_locals(self):
        _, main_at, block_at = locals_block()
        rts = {r.name: r for r in self.sec.routines}
        main = rts["main"]
        self.assertEqual((main.address, main.size, main.kind), (CODE_BASE + 0x10, 0x30, "near_rtn386"))
        self.assertEqual((main.prologue, main.epilogue, main.ret_addr_offset, main.type_index), (3, 2, 4, 9))
        self.assertEqual((main.return_loc, main.params), ("EAX", ["EAX", "EDX"]))
        self.assertEqual((rts["helper"].address, rts["helper"].return_loc, rts["helper"].params), (CODE_BASE + 0x40, "", []))
        block = rts[""]
        self.assertEqual((block.kind, block.address, block.parent, block.record_offset), ("block386", CODE_BASE + 0x18, main_at, block_at))
        loc = {x.name: x for x in self.sec.locals}
        self.assertEqual((loc["counter"].kind, loc["counter"].address), ("module386", DATA_BASE + 0x20))
        self.assertEqual((loc["p"].location, loc["p"].scope, loc["p"].type_index), ("[EBP-0x4]", main_at, 5))
        self.assertEqual((loc["calls"].address, loc["calls"].scope), (DATA_BASE + 0x40, main_at))
        self.assertEqual((loc["s"].location, loc["s"].scope), ("[EBP-0x100]", block_at))

    def test_types_indices_members_and_names(self):
        types = {t.index: t for t in self.sec.types if t.index}
        self.assertEqual(max(types), 11)  # CUE_TABLE, fields and enum constants take no index
        self.assertEqual([m["name"] for m in types[6].members], ["y", "x"])
        self.assertEqual([m["value"] for m in types[10].members], [0, 1])
        tn = w.TypeNames(self.sec, 0)
        self.assertEqual(tn.name(5), "BYTE *")
        self.assertEqual(tn.name(6), "struct point")
        self.assertEqual(tn.name(7), "struct point")
        self.assertEqual(tn.name(8), "int[10]")
        self.assertEqual(tn.name(9), "int (*)(int, BYTE *)")
        self.assertIn("(*)", tn.name(11))  # self-referencing type stops at the depth limit
        main = next(r for r in self.sec.routines if r.name == "main")
        self.assertEqual(tn.signature(main), "int main(int /*EAX*/, BYTE * /*EDX*/)")

    def test_lines_and_cue_table(self):
        self.assertEqual(self.sec.includes[0], ["game.c", "game.h"])
        lines = [(ln.address, ln.file, ln.line) for ln in self.sec.lines]
        self.assertEqual(lines, [(CODE_BASE + 0x10, "game.c", 10), (CODE_BASE + 0x18, "game.c", 11),
                                 (CODE_BASE + 0x30, "game.h", 100 + 4 - 2)])

    def test_symbol_rows_merge_globals_and_local_info(self):
        rows = {r["name"]: r for r in w.symbol_rows(self.info)}
        self.assertEqual(rows["main_"]["address"], "0x00010010")
        self.assertEqual((rows["main_"]["size"], rows["main_"]["params"]), (0x30, "EAX,EDX"))
        self.assertEqual(rows["main_"]["signature"], "int main(int /*EAX*/, BYTE * /*EDX*/)")
        self.assertEqual((rows["calls"]["scope"], rows["calls"]["source"]), ("static_local", "locals"))
        self.assertNotIn("counter", rows)  # module variable already listed as the global _counter
        self.assertEqual(rows["_table"]["module"], "lib")
        st = w.statistics(self.info)["sections"][0]
        self.assertEqual((st["globals"], st["globals_code"], st["globals_data_static"], st["routines"]), (5, 3, 1, 2))


class LocationTest(unittest.TestCase):
    def loc(self, b: bytes) -> str:
        """Decodes one location expression."""
        return w.read_location(w._Reader(b, 0, len(b), "test"))

    def test_entries_and_lists(self):
        self.assertEqual(self.loc(b"\x48"), "AX")
        self.assertEqual(self.loc(b"\x31\x1c\x1f"), "EDX:EAX")
        self.assertEqual(self.loc(b"\x83\x10\xf8\x61"), "[EBP-0x8] ind4")
        self.assertEqual(self.loc(b"\x22\xff"), "const -1")
        self.assertEqual(self.loc(b"\x00"), "")

    def test_unknown_operator_names_the_byte(self):
        with self.assertRaisesRegex(w.WatcomDbgError, "0x7f"):
            self.loc(b"\x7f")


class ErrorTest(unittest.TestCase):
    def test_missing_signature(self):
        with self.assertRaisesRegex(w.NoDebugInfo, "0x8386"):
            w.parse(program_part())

    def test_debug_size_larger_than_file(self):
        d = bytearray(debug_info(program_part()))
        struct.pack_into("<I", d, len(d) - 4, len(d) + 1)
        with self.assertRaisesRegex(w.WatcomDbgError, "debug_size"):
            w.parse(bytes(d))

    def test_unsupported_version(self):
        d = bytearray(debug_info(program_part()))
        d[len(d) - w.MASTER.size + 2] = 4
        with self.assertRaisesRegex(w.WatcomDbgError, "version 4.0"):
            w.parse(bytes(d))

    def test_section_offsets_out_of_order(self):
        with self.assertRaisesRegex(w.WatcomDbgError, "out of order"):
            w.parse(debug_info(program_part(), bad_order=True))

    def test_truncated_record(self):
        loc, _, _ = locals_block()
        bad = loc + bytes([0x20, 0x11, 0x10])  # claims 32 bytes, 3 left in the block
        with self.assertRaisesRegex(w.WatcomDbgError, "length 32"):
            w.parse(debug_info(program_part(), locals_override=bad))

    def test_end_offset_reads_a_block_followed_by_other_data(self):
        # the community 1.50 EXE keeps the debug block and appends its extension after it
        good = debug_info(program_part())
        tail = b"\x01\x02\x03" * 100
        with self.assertRaisesRegex(w.NoDebugInfo, "--end-offset"):
            w.parse(good + tail)
        info = w.parse(good + tail, len(good))
        self.assertEqual(info.start, 0x200)  # offsets stay file offsets
        self.assertEqual(len(info.sections[0].globals), 5)
        with self.assertRaisesRegex(w.NoDebugInfo, "before offset"):
            w.parse(good + tail, len(good) + 1)
        with self.assertRaisesRegex(w.WatcomDbgError, "outside the file"):
            w.parse(good, len(good) + 1)
        with tempfile.TemporaryDirectory() as t:
            p = Path(t) / "tail.exe"
            p.write_bytes(good + tail)
            out, err = io.StringIO(), io.StringIO()
            with redirect_stdout(out), redirect_stderr(err):
                self.assertEqual(w.main([str(p), "--summary"]), 1)
                self.assertEqual(w.main([str(p), "--summary", "--end-offset", hex(len(good))]), 0)
            self.assertIn("globals 5", out.getvalue())

    def test_cli_exit_codes(self):
        with tempfile.TemporaryDirectory() as t:
            good, bad = Path(t) / "good.exe", Path(t) / "bad.exe"
            good.write_bytes(debug_info(program_part()))
            bad.write_bytes(program_part())
            out, err = io.StringIO(), io.StringIO()
            with redirect_stdout(out), redirect_stderr(err):
                self.assertEqual(w.main([str(good), "--summary"]), 0)
                self.assertEqual(w.main([str(bad)]), 1)
                self.assertEqual(w.main([str(Path(t) / "missing.exe")]), 2)
            self.assertIn("globals 5", out.getvalue())
            self.assertIn("no Watcom debug information", err.getvalue())


class OutputPathTest(unittest.TestCase):
    def test_only_local_inside_a_checkout(self):
        with tempfile.TemporaryDirectory() as t:
            root = Path(t)
            (root / ".git").mkdir()
            with self.assertRaisesRegex(w.WatcomDbgError, "refusing to write"):
                w.ensure_untracked(root / "docs" / "symbols.csv")
            w.ensure_untracked(root / "local" / "re" / "symbols.csv")
            self.assertTrue((root / "local" / "re").is_dir())

    def test_csv_written_outside_a_checkout(self):
        with tempfile.TemporaryDirectory() as t:
            out = Path(t) / "symbols.csv"
            w.write_csv(out, w.symbol_rows(w.parse(debug_info(program_part()))))
            text = out.read_text(encoding="utf-8").splitlines()
            self.assertEqual(text[0].split(",")[:4], ["address", "segment", "offset", "kind"])
            self.assertEqual(len(text), 1 + 6)


if __name__ == "__main__":
    unittest.main()
