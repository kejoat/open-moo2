# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Call routines of a loaded LE image (or hand-assembled code) in Unicorn with the Watcom register convention.

    o = Oracle.from_exe(r"original/install/1.31-en/ORION2.EXE")
    o.w32(0x1B1E34, 0x1234)                  # poke the data object
    r = o.call(0x1247A0, eax=100)            # args in EAX, EDX, EBX, ECX, then the stack
    r.eax, o.r32(0x1B1E34)
    buf = o.alloc(20 * 0x139)                # zeroed heap block for tables the routine reaches through pointers
    o.replace(0x2885A, lambda o, regs: 5)    # isolate: a callee returns 5 instead of running (memory only)

Run with the oracle venv (local/tools/oracle-venv). Any interrupt, invalid instruction or access outside the
mapped objects/stack raises OracleError; the routines under test must be pure computation.
"""
from __future__ import annotations

import logging
import struct
from dataclasses import dataclass

from unicorn import (UC_ARCH_X86, UC_HOOK_CODE, UC_HOOK_INTR, UC_HOOK_MEM_UNMAPPED, UC_MODE_32, Uc, UcError)
from unicorn import x86_const as X

from .le import LEImage, load_exe

log = logging.getLogger("oracle")
PAGE = 0x1000
STACK_BASE, STACK_SIZE = 0x7F00000, 0x10000
SENTINEL = 0x7FF0000                      # fake return address (never executed: the code hook stops first)
HEAP_BASE, HEAP_END = 0x4000000, 0x7E00000  # alloc() blocks, far above the LE objects and below the stack
REG_NAMES = ("eax", "ebx", "ecx", "edx", "esi", "edi", "ebp", "esp", "eip", "eflags")
REGS = {n: getattr(X, f"UC_X86_REG_{n.upper()}") for n in REG_NAMES}
ARG_REGS = ("eax", "edx", "ebx", "ecx")   # Watcom register convention order


class OracleError(RuntimeError):
    """A call into the original's code failed (unmapped memory, instruction limit)."""
    pass


@dataclass(frozen=True)
class CallResult:
    """The registers a routine returned."""
    eax: int
    edx: int
    ebx: int
    ecx: int
    esi: int
    edi: int
    ebp: int
    esp: int
    eflags: int


class Oracle:
    """An emulated 32-bit address space with stack in which routines can be called."""
    def __init__(self) -> None:
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(STACK_BASE, STACK_SIZE)
        self.uc.mem_map(SENTINEL, PAGE)
        self.uc.mem_write(SENTINEL, b"\xF4")
        self._error: str | None = None
        self.uc.hook_add(UC_HOOK_INTR, self._on_intr)
        self.uc.hook_add(UC_HOOK_MEM_UNMAPPED, self._on_unmapped)
        self.entry = 0
        self._heap = HEAP_BASE
        self._replaced: dict[int, tuple] = {}
        self._hooked: set[int] = set()              # addresses that already have the code hook (re-replace must not add a second)

    @classmethod
    def from_exe(cls, path: str) -> "Oracle":
        """Oracle with the objects of the game's EXE mapped at their addresses."""
        o = cls()
        img: LEImage = load_exe(path)
        for ob in img.objects:
            o.map(ob.base, bytes(ob.image))
        o.entry = img.entry
        return o

    def map(self, base: int, data: bytes, size: int | None = None) -> None:
        """Map `data` (zero padded to `size`) at the page-aligned linear address `base`."""
        if base % PAGE:
            raise OracleError(f"map base {base:#x} is not page aligned")
        size = max(len(data), size or 0)
        span = (size + PAGE - 1) // PAGE * PAGE
        self.uc.mem_map(base, span)
        self.uc.mem_write(base, bytes(data))

    def alloc(self, size: int) -> int:
        """Map a zeroed block of at least `size` bytes in the heap area and return its address. Blocks are
        separated by an unmapped guard page, so a routine running past a block end raises OracleError."""
        span = max(PAGE, (size + PAGE - 1) // PAGE * PAGE)
        base = self._heap
        if base + span > HEAP_END:
            raise OracleError(f"heap area full: {size} bytes requested at {base:#x}")
        self.uc.mem_map(base, span)
        self._heap = base + span + PAGE
        return base

    def replace(self, addr: int, fn, ret_pop: int = 0) -> None:
        """Replace the routine at `addr` by a Python function (emulator only; the EXE is never changed), to
        isolate the routine under test from a callee. `fn(oracle, regs)` gets the registers at entry as a dict
        (eax, edx, ebx, ecx, esp; stack argument k is `o.r32(regs['esp'] + 4 * k)`, k = 1, 2, ...), may read and
        write memory and returns the new EAX (None keeps it). The replacement returns like the original: `ret`
        plus `ret_pop` bytes of stack arguments (Watcom callee cleanup, e.g. 0x14 for five stack words)."""
        if addr not in self._hooked:
            self._hooked.add(addr)
            self.uc.hook_add(UC_HOOK_CODE, self._on_code, None, addr, addr)  # one address: no per-insn cost
        self._replaced[addr] = (fn, ret_pop)

    def unreplace(self, addr: int) -> None:
        """Run the original routine at `addr` again (undo `replace`)."""
        self._replaced.pop(addr, None)

    def _on_code(self, uc, address, size, _):
        """Runs a Python stand-in instead of a replaced routine and returns to its caller."""
        hit = self._replaced.get(address)
        if hit is None:
            return
        fn, ret_pop = hit
        regs = {n: uc.reg_read(REGS[n]) for n in ("eax", "edx", "ebx", "ecx", "esp")}
        try:
            v = fn(self, regs)
        except Exception as e:  # noqa: BLE001 - reported as an OracleError of the call
            self._error = f"replacement of {address:#x} failed: {e!r}"
            uc.emu_stop()
            return
        if isinstance(v, dict):                      # several result registers (e.g. a callee that answers in ECX)
            for n, x in v.items():
                uc.reg_write(REGS[n], x & 0xFFFFFFFF)
        elif v is not None:
            uc.reg_write(X.UC_X86_REG_EAX, v & 0xFFFFFFFF)
        esp = regs["esp"]
        ret = self.r32(esp)
        uc.reg_write(X.UC_X86_REG_ESP, esp + 4 + ret_pop)
        uc.reg_write(X.UC_X86_REG_EIP, ret)

    # --- memory ------------------------------------------------------------------------------------------
    def read(self, addr: int, n: int) -> bytes:
        try:
            return bytes(self.uc.mem_read(addr, n))
        except UcError as e:
            raise OracleError(f"read of {n} bytes at {addr:#x} failed: {e}")

    def write(self, addr: int, data: bytes) -> None:
        """Writes memory; OracleError when the range is not mapped."""
        try:
            self.uc.mem_write(addr, bytes(data))
        except UcError as e:
            raise OracleError(f"write of {len(data)} bytes at {addr:#x} failed: {e}")

    def r32(self, addr: int) -> int:
        return struct.unpack("<I", self.read(addr, 4))[0]

    def w32(self, addr: int, v: int) -> None:
        self.write(addr, struct.pack("<I", v & 0xFFFFFFFF))

    def r16(self, addr: int) -> int:
        return struct.unpack("<H", self.read(addr, 2))[0]

    def w16(self, addr: int, v: int) -> None:
        self.write(addr, struct.pack("<H", v & 0xFFFF))

    def r8(self, addr: int) -> int:
        return self.read(addr, 1)[0]

    def w8(self, addr: int, v: int) -> None:
        self.write(addr, bytes([v & 0xFF]))

    # --- running -----------------------------------------------------------------------------------------
    def _on_intr(self, uc, intno, _):
        self._error = f"unexpected interrupt {intno:#x} at eip={uc.reg_read(X.UC_X86_REG_EIP):#x}"
        uc.emu_stop()

    def _on_unmapped(self, uc, access, addr, size, value, _):
        """Remembers where an access outside the mapped memory happened."""
        self._error = f"unmapped access {addr:#x} (+{size}) at eip={uc.reg_read(X.UC_X86_REG_EIP):#x}"
        return False

    def run(self, start: int, until: int, *, frame: int = 0x400, max_insn: int = 5_000_000) -> int:
        """Run the middle of a routine from `start` until the instruction at `until` is reached (not executed),
        with EBP pointing at a fresh zeroed frame (EBP + 0..0x200 usable for the routine's locals) and all other
        registers zero; the caller sets up the globals first. Returns EBP, so locals read as `r32(ebp + k)`."""
        uc = self.uc
        for n in REG_NAMES:
            uc.reg_write(REGS[n], 0)
        uc.reg_write(X.UC_X86_REG_EFLAGS, 0x2)
        ebp = STACK_BASE + STACK_SIZE - frame
        self.write(ebp - 0x100, bytes(0x300))
        uc.reg_write(X.UC_X86_REG_EBP, ebp)
        uc.reg_write(X.UC_X86_REG_ESP, ebp - 0x100)
        self._error = None
        try:
            uc.emu_start(start, until, count=max_insn)
        except UcError as e:
            raise OracleError(self._error or f"emulation error at eip={uc.reg_read(X.UC_X86_REG_EIP):#x}: {e}")
        if self._error:
            raise OracleError(self._error)
        if uc.reg_read(X.UC_X86_REG_EIP) != until:
            raise OracleError(f"run {start:#x}..{until:#x} stopped at eip={uc.reg_read(X.UC_X86_REG_EIP):#x}")
        return ebp

    def call(self, addr: int, *, eax: int = 0, edx: int = 0, ebx: int = 0, ecx: int = 0,
             stack: tuple[int, ...] = (), max_insn: int = 5_000_000) -> CallResult:
        """Call the routine at linear `addr`: register args, then `stack` words (first = lowest address, i.e.
        pushed right to left; the caller cleans up). Memory persists between calls; registers are reset."""
        uc = self.uc
        for n in REG_NAMES:
            uc.reg_write(REGS[n], 0)
        uc.reg_write(X.UC_X86_REG_EFLAGS, 0x2)
        uc.reg_write(X.UC_X86_REG_EAX, eax & 0xFFFFFFFF)
        uc.reg_write(X.UC_X86_REG_EDX, edx & 0xFFFFFFFF)
        uc.reg_write(X.UC_X86_REG_EBX, ebx & 0xFFFFFFFF)
        uc.reg_write(X.UC_X86_REG_ECX, ecx & 0xFFFFFFFF)
        sp = STACK_BASE + STACK_SIZE - 0x100
        for w in reversed(stack):
            sp -= 4
            self.w32(sp, w)
        sp -= 4
        self.w32(sp, SENTINEL)
        uc.reg_write(X.UC_X86_REG_ESP, sp)
        self._error = None
        try:
            uc.emu_start(addr, SENTINEL, count=max_insn)
        except UcError as e:
            raise OracleError(self._error or f"emulation error at eip={uc.reg_read(X.UC_X86_REG_EIP):#x}: {e}")
        if self._error:
            raise OracleError(self._error)
        if uc.reg_read(X.UC_X86_REG_EIP) != SENTINEL:
            raise OracleError(f"routine {addr:#x} did not return within {max_insn} instructions "
                              f"(stopped at eip={uc.reg_read(X.UC_X86_REG_EIP):#x})")
        vals = {n: uc.reg_read(REGS[n]) for n in REG_NAMES if n != "eip"}
        return CallResult(**vals)
