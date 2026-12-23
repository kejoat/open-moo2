# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the routine oracle with synthetic code and a synthetic LE image (no game data).

The emulator tests need Unicorn (oracle venv, original/tools/oracle/README.md) and skip cleanly without it.
The optional rnd check also needs the owner's 1.31 EXE and skips when it is missing.
Run: py -3 -I -m unittest discover original/tools/tests
"""
import struct
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS))
from oracle.le import LEError, load_le  # noqa: E402

try:
    from oracle.emu import Oracle, OracleError
    HAVE_UNICORN = True
except ImportError:
    HAVE_UNICORN = False

CODE = 0x10000
DATA = 0x20000


def synthetic_le() -> bytes:
    """Two objects (code at 0x10000, data at 0x20000), one page each; one 32-bit offset fixup in the code page."""
    b = bytearray(0x3000)
    le = 0x100
    b[le:le + 12] = b"LE\0\0\0\0\0\0\x02\0\x01\0"

    def put(o, *v):
        struct.pack_into("<" + "I" * len(v), b, le + o, *v)
    put(0x14, 2)                       # pages
    put(0x18, 1, 0)                    # entry object, eip
    put(0x28, 4096, 16)                # page size, bytes on the last page
    put(0x40, 0x100)                   # object table
    put(0x44, 2)
    put(0x68, 0x200)                   # fixup page table
    put(0x6C, 0x300)                   # fixup records
    put(0x80, 0x1000)                  # data pages (bw_base = 0)
    struct.pack_into("<6I", b, le + 0x100, 0x1000, CODE, 0x5, 1, 1, 0)       # code, r-x
    struct.pack_into("<6I", b, le + 0x118, 0x2000, DATA, 0x3, 2, 1, 0)       # data, rw- (bss beyond the page)
    struct.pack_into("<3I", b, le + 0x200, 0, 9, 9)                          # page 0 has one 9-byte record
    b[le + 0x300:le + 0x309] = bytes([7, 0x10, 0x10, 0x00, 2]) + struct.pack("<I", 0x20)
    b[0x1000:0x1004] = b"\xC3\0\0\0"
    b[0x2000:0x2004] = b"\xAA\xBB\xCC\xDD"
    return bytes(b)


class LeTest(unittest.TestCase):
    def test_objects_and_fixup(self):
        img = load_le(synthetic_le(), bw_base=0)
        self.assertEqual([(o.number, o.base, o.vsize) for o in img.objects], [(1, CODE, 0x1000), (2, DATA, 0x2000)])
        self.assertEqual(img.entry, CODE)
        self.assertEqual(img.fixup_count, 1)
        code, data = img.objects
        self.assertEqual(struct.unpack_from("<I", code.image, 0x10)[0], DATA + 0x20)
        self.assertEqual(bytes(data.image[:4]), b"\xAA\xBB\xCC\xDD")
        self.assertEqual(bytes(data.image[0x1000:0x1010]), bytes(16))      # bss is zero filled

    def test_no_le_header(self):
        with self.assertRaises(LEError):
            load_le(bytes(0x400))

    def test_bad_fixup_target(self):
        b = bytearray(synthetic_le())
        b[0x100 + 0x304] = 9               # target object 9
        with self.assertRaisesRegex(LEError, "object 9"):
            load_le(bytes(b), bw_base=0)


@unittest.skipUnless(HAVE_UNICORN, "unicorn missing (oracle venv)")
class EmuTest(unittest.TestCase):
    def setUp(self):
        self.o = Oracle()
        self.o.map(CODE, b"", 0x1000)
        self.o.map(DATA, b"", 0x1000)

    def code(self, raw: bytes) -> int:
        """Places machine code in the emulator."""
        self.o.write(CODE, raw)
        return CODE

    def test_register_args_and_result(self):
        a = self.code(bytes.fromhex("01d0 01d8 01c8 c3"))          # eax += edx; eax += ebx; eax += ecx
        r = self.o.call(a, eax=1, edx=20, ebx=300, ecx=4000)
        self.assertEqual(r.eax, 4321)

    def test_stack_args(self):
        a = self.code(bytes.fromhex("8b442404 8b542408 29d0 c3"))  # eax = [esp+4] - [esp+8]
        self.assertEqual(self.o.call(a, stack=(50, 8)).eax, 42)

    def test_memory_persists_between_calls(self):
        a = self.code(bytes.fromhex("0105 00000200 c3"))          # add [0x20000], eax
        self.o.w32(DATA, 5)
        self.o.call(a, eax=7)
        self.o.call(a, eax=100)
        self.assertEqual(self.o.r32(DATA), 112)

    def test_wraps_and_registers_reset(self):
        a = self.code(bytes.fromhex("40 c3"))                      # inc eax
        self.assertEqual(self.o.call(a, eax=0xFFFFFFFF).eax, 0)
        self.assertEqual(self.o.call(a).eax, 1)

    def test_divide_error_is_reported(self):
        a = self.code(bytes.fromhex("31d2 f7f2 c3"))               # xor edx,edx; div edx
        with self.assertRaisesRegex(OracleError, "interrupt 0x0"):
            self.o.call(a, eax=1)

    def test_unmapped_access_is_reported(self):
        a = self.code(bytes.fromhex("a1 00000900 c3"))             # mov eax,[0x90000]
        with self.assertRaisesRegex(OracleError, "unmapped"):
            self.o.call(a)

    def test_endless_loop_hits_limit(self):
        a = self.code(bytes.fromhex("ebfe"))
        with self.assertRaisesRegex(OracleError, "did not return"):
            self.o.call(a, max_insn=1000)

    def test_load_synthetic_le(self):
        o = Oracle()
        for ob in load_le(synthetic_le(), bw_base=0).objects:
            o.map(ob.base, bytes(ob.image))
        self.assertEqual(o.r32(CODE + 0x10), DATA + 0x20)
        self.assertEqual(o.call(CODE).eax, 0)


EXE = next((p for b in Path(__file__).resolve().parents for p in [b / "original" / "install" / "1.31-en" / "ORION2.EXE"]
            if p.is_file()), None)


@unittest.skipUnless(HAVE_UNICORN and EXE, "needs unicorn (oracle venv) and the 1.31 install")
class RndOracleTest(unittest.TestCase):
    def test_rnd_matches_reference(self):
        from moo2rng import Moo2Rng
        o = Oracle.from_exe(str(EXE))
        for state, n in [(1, 1), (0xFFFFFFFF, 1), (0x6B1ED3F1, 100), (5, 0x80000001), (7, 0xFFFFFFFF)]:
            ref = Moo2Rng(state)
            o.w32(0x1B1E34, state)
            self.assertEqual(o.call(0x1247A0, eax=n).eax, ref.rnd(n), (state, n))
            self.assertEqual(o.r32(0x1B1E34), ref.state, (state, n))


if __name__ == "__main__":
    unittest.main()
