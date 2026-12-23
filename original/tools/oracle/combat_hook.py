# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Combat snapshot hooks for the headless original (1.31 English, DOSBox Staging 0.83.1), issue #89.

Copies the auto-resolve records, the RNG state and the round globals before (after the side loader returns, 0x40410)
and after (0x4064a) the round loop of the strategic combat routine into a ring in free conventional memory, written
through the REST memory PUT like `rng_record.py`. Only plain `mov`/loops (no string instructions: ES may differ).
The ring holds numbers from the player's own running game; keep dumps in git-ignored folders (local/tmp/).
A stub test in the routine oracle (Unicorn) checked the code before the first live run; the combat spot check
driver is `combat_spot.py`."""
import struct

DC, DD = 0x224000, 0x21E000          # code / data delta Ghidra -> DOSBox linear (docs/re/rng.md)
H1 = 0x40410 + DC                      # first instruction after the side loader call: mov ax,[abs]  (66 A1 imm32)
H2 = 0x4064A + DC                      # jmp 0x4087d (E9 rel32) after the round loop result
H2_TARGET = 0x4087D + DC
STATE = 0x3CFE34
QPTR = 0x18A844 + DD
G1, G1N = 0x191880 + DD, 256
G2, G2N = 0x191EE0 + DD, 64
QN = 40 * 0x21
STUB = 0x90000
RING = 0x91000
ENTRY = 0x680
CAP = 8


def u32(x):
    return struct.pack("<I", x & 0xFFFFFFFF)


def jmp(src, dst):
    """x86 near jump from src to dst."""
    return b"\xe9" + struct.pack("<i", dst - (src + 5))


STO = b"\x89\x07\x83\xc7\x04"                  # mov [edi],eax; add edi,4 (no string ops: ES may differ)


def copy(code, src, n):
    """Code that copies n bytes to [edi]."""
    code += b"\xbe" + u32(src) + b"\xb9" + u32(n // 4)          # mov esi,src; mov ecx,n/4
    code += b"\x8b\x06\x89\x07\x83\xc6\x04\x83\xc7\x04\x49\x75\xf3"   # loop: mov eax,[esi]; mov [edi],eax; add esi,4; add edi,4; dec ecx; jnz loop


def capture(code: bytearray, hook_id: int):
    """Code that stores one entry (registers and records) in the ring buffer, up to its capacity."""
    code += b"\x9c\x60"                              # pushfd; pushad
    code += b"\x8b\x1d" + u32(RING)                  # mov ebx,[RING]
    code += b"\x83\xfb" + bytes([CAP])               # cmp ebx,CAP
    skip_at = len(code)
    code += b"\x73\x00"                              # jae skip
    code += b"\x69\xfb" + u32(ENTRY)                 # imul edi,ebx,ENTRY
    code += b"\x81\xc7" + u32(RING + 4)              # add edi,RING+4
    code += b"\xb8" + u32(hook_id) + STO         # mov eax,id; stosd
    code += b"\xa1" + u32(STATE) + STO           # mov eax,[state]; stosd
    code += b"\x8b\x45\x56" + STO                      # mov eax,[ebp+0x56]; stosd   (result slot of the routine)
    code += b"\xa1" + u32(QPTR) + STO            # mov eax,[qptr]; stosd
    copy(code, G1, G1N)
    copy(code, G2, G2N)
    code += b"\x8b\x35" + u32(QPTR) + b"\xb9" + u32(QN // 4)      # mov esi,[qptr]; mov ecx,n
    code += b"\x8b\x06\x89\x07\x83\xc6\x04\x83\xc7\x04\x49\x75\xf3"
    code += b"\xff\x05" + u32(RING)                  # inc dword [RING]
    code[skip_at + 1] = len(code) - (skip_at + 2)
    code += b"\x61\x9d"                              # popad; popfd


def build(h1_instr: bytes):
    """The stub code for both hooks and where each one starts."""
    code = bytearray()
    e1 = STUB + len(code)
    capture(code, 1)
    code += h1_instr                                 # displaced mov ax,[abs]
    code += jmp(STUB + len(code), H1 + 6)
    e2 = STUB + len(code)
    capture(code, 2)
    code += jmp(STUB + len(code), H2_TARGET)
    return bytes(code), e1, e2


def install(get, put):
    """Checks the two hook sites and patches them to jump into the stubs."""
    h1 = get(H1, 6)
    h2 = get(H2, 5)
    if h1[:2] != b"\x66\xa1" or h2[0] != 0xE9 or struct.unpack("<i", h2[1:])[0] + H2 + 5 != H2_TARGET:
        raise SystemExit(f"hook sites differ: {h1.hex()} {h2.hex()}")
    for a, n in ((STUB, 0x200), (RING, 8)):
        if any(get(a, n)):
            raise SystemExit(f"memory at {a:#x} is not zero")
    code, e1, e2 = build(h1)
    put(STUB, code)
    put(H1, jmp(H1, e1) + b"\x90")
    put(H2, jmp(H2, e2))
    return len(code)


def read(get):
    """Reads the captured entries from the ring buffer."""
    n = struct.unpack("<I", get(RING, 4))[0]
    out = []
    for k in range(min(n, CAP)):
        raw = get(RING + 4 + k * ENTRY, ENTRY)
        hid, state, result, qptr = struct.unpack_from("<IIII", raw, 0)
        out.append({"hook": hid, "rng": state, "result": struct.unpack("<i", struct.pack("<I", result))[0],
                    "qptr": qptr, "g1": raw[16:16 + G1N], "g2": raw[16 + G1N:16 + G1N + G2N],
                    "q": raw[16 + G1N + G2N:16 + G1N + G2N + QN]})
    return out
