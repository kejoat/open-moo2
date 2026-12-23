# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Records every rnd(n) and srand call of the running original (MOO2 1.31 English EXE) through the DOSBox Staging REST API.

Hook method of docs/re/rng.md: two 5-byte jumps over code in rng_rnd and rng_srand lead to stubs in free conventional
memory (checked zero first) that append (n, result, state) / (0, 0, seed) to a ring. Output is a text file (git-ignored
under local/tmp/), one line per event:  `R <n> <result> <state_after>` (hex) or `S <seed>` (an srand call).
No game data is stored, only RNG values. Addresses are for ORION2.EXE 1.31 under DOS/4G in DOSBox 0.83.1 (see rng.md).

  py -3 -I original/tools/rng_record.py install [--port 8087]
  py -3 -I original/tools/rng_record.py dump out.txt [--port 8087]
  py -3 -I original/tools/rng_record.py count [--port 8087]
"""
from __future__ import annotations

import argparse
import struct
import sys
import urllib.request

RND = 0x3487A0      # rng_rnd (flat linear address, this install; see docs/re/rng.md)
SRAND = 0x348820    # rng_srand
STATE = 0x3CFE34    # rng_state
STUB = 0x60000
RING = 0x61000      # dword count, then entries of 3 dwords
CAP = 12000
EXPECT_RND = bytes.fromhex("8b45fc89ec5d5f5e5a595bc3")      # at RND+0x74: mov eax,[ebp-4]; mov esp,ebp; pop ...
EXPECT_SRAND = bytes.fromhex("a3" "34fe3c00" "89ec")        # at SRAND+0x1e: mov [state],eax; mov esp,ebp


class Api:
    """Guest memory over the REST API."""
    def __init__(self, port: int) -> None:
        self.base = f"http://127.0.0.1:{port}/api/v1/"

    def get(self, addr: int, n: int) -> bytes:
        """Reads and writes memory over the DOSBox REST API."""
        with urllib.request.urlopen(f"{self.base}memory/0x{addr:x}/{n}", timeout=30) as r:
            return r.read()

    def put(self, addr: int, data: bytes) -> None:
        req = urllib.request.Request(f"{self.base}memory/0x{addr:x}", data=data, method="PUT",
                                     headers={"Content-Type": "application/octet-stream"})
        urllib.request.urlopen(req, timeout=30).read()


def jmp(src: int, dst: int) -> bytes:
    return b"\xe9" + struct.pack("<i", dst - (src + 5))


def u32(x: int) -> bytes:
    return struct.pack("<I", x)


def build_stubs() -> tuple[bytes, int, int]:
    """Returns (stub code placed at STUB, entry of the rnd stub, entry of the srand stub)."""
    def record(code: bytearray, load_n: bytes, result_reg: bytes) -> None:
        """Code that appends one entry to the ring buffer."""
        # ebx = count; if count >= CAP skip; edx = count*12; store n, result, state; count++
        code += b"\x53\x52"                                      # push ebx; push edx
        code += b"\x8b\x1d" + u32(RING)                           # mov ebx,[RING]
        code += b"\x81\xfb" + u32(CAP)                            # cmp ebx,CAP
        skip_at = len(code)
        code += b"\x73\x00"                                       # jae skip (patched below)
        code += b"\x6b\xd3\x0c"                                   # imul edx,ebx,12
        code += load_n                                            # ebx = n (or 0)
        code += b"\x89\x9a" + u32(RING + 4)                       # mov [edx+RING+4],ebx
        code += result_reg                                        # store result (eax or 0)
        code += b"\x8b\x1d" + u32(STATE)                          # mov ebx,[state]
        code += b"\x89\x9a" + u32(RING + 12)                      # mov [edx+RING+12],ebx
        code += b"\xff\x05" + u32(RING)                           # inc dword [RING]
        code[skip_at + 1] = len(code) - (skip_at + 2)
        code += b"\x5a\x5b"                                       # pop edx; pop ebx

    code = bytearray()
    rnd_entry = STUB + len(code)
    code += b"\x8b\x45\xfc"                                       # displaced: mov eax,[ebp-4] (result)
    record(code, b"\x8b\x5d\xec", b"\x89\x82" + u32(RING + 8))     # n = [ebp-0x14]; result = eax
    code += b"\x89\xec"                                           # displaced: mov esp,ebp
    code += jmp(STUB + len(code), RND + 0x79)
    srand_entry = STUB + len(code)
    code += b"\xa3" + u32(STATE)                                  # displaced: mov [state],eax
    # srand event: n = 0, result = 0, state = new seed (eax was stored to state above)
    record(code, b"\x31\xdb", b"\xc7\x82" + u32(RING + 8) + u32(0))
    code += b"\x89\xec"
    code += jmp(STUB + len(code), SRAND + 0x23)
    return bytes(code), rnd_entry, srand_entry


def cmd_install(api: Api) -> None:
    """install: hooks rnd and srand of the running game."""
    for addr, size in ((STUB, 0x400), (RING, 8), (RING + 8, 4096)):
        if any(api.get(addr, size)):
            sys.exit(f"memory at 0x{addr:x} is not zero: hook already installed or area in use")
    if api.get(RND + 0x74, len(EXPECT_RND)) != EXPECT_RND or api.get(SRAND + 0x1E, len(EXPECT_SRAND)) != EXPECT_SRAND:
        sys.exit("rng_rnd / rng_srand bytes differ from the expected ones (wrong EXE or load address)")
    code, rnd_entry, srand_entry = build_stubs()
    api.put(STUB, code)
    api.put(RND + 0x74, jmp(RND + 0x74, rnd_entry))
    api.put(SRAND + 0x1E, jmp(SRAND + 0x1E, srand_entry))
    print(f"hook installed: {len(code)} bytes of stub at 0x{STUB:x}, ring at 0x{RING:x} (capacity {CAP})")


def read_ring(api: Api) -> list[tuple[int, int, int]]:
    """All entries of the ring buffer."""
    count = min(struct.unpack("<I", api.get(RING, 4))[0], CAP)
    raw = b"".join(api.get(RING + 4 + i, min(24000, count * 12 - i)) for i in range(0, count * 12, 24000))
    return [struct.unpack_from("<3I", raw, i * 12) for i in range(count)]


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("action", choices=["install", "dump", "count"])
    ap.add_argument("out", nargs="?")
    ap.add_argument("--port", type=int, default=8087)
    a = ap.parse_args()
    api = Api(a.port)
    if a.action == "install":
        cmd_install(api)
        return
    events = read_ring(api)
    if a.action == "count":
        print(f"{len(events)} events (capacity {CAP})")
        return
    if not a.out:
        sys.exit("dump needs an output file")
    with open(a.out, "w", newline="\n") as f:
        for n, res, state in events:
            f.write(f"S {state:x}\n" if n == 0 and res == 0 else f"R {n:x} {res:x} {state:x}\n")
    print(f"{len(events)} events -> {a.out}")


if __name__ == "__main__":
    main()
