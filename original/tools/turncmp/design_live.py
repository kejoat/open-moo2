#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Live case of the AI's ship design refresh in the headless original and its comparison with the model (issue #131).

  design_live.py run ID PLAYER OUT.json [rich]
                                          start save, hook the call sites of the per-technology design refresh (counters, the
                                          player table + globals before and after each call), poke the research counter of
                                          empire PLAYER so a technology completes at the turn end, end one turn -> OUT.json
  design_live.py compare OUT.json         run the model (ship_design_ai.refresh_ai_designs) on the "before" snapshot and compare
                                          the five new design records and the random state with the live "after"
                                          (needs the oracle venv for nothing but the shared rule files; plain python is fine)

The refresh routine is called from three places (technology gain). Each call site gets a stub in free conventional memory (REST
memory PUT): it records the call, snapshots the player table, the random state and the globals the routine reads, runs the
original call and snapshots again. Only the last call is kept, so poke one empire only. Instance ids 3, 4, 5 only; dumps stay
under local/tmp (they hold game data and are never committed).
"""
from __future__ import annotations

import json
import struct
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))

REC = 0xEA9
DC, DD = 0x224000, 0x21E000          # linear base of the code / data of the 1.31 English program in DOSBox
SITES = (0xE4307, 0xE5ABB, 0xFEC45)  # the three `call` instructions of the refresh routine
STUB, CNT, SNAP1, SNAP2 = 0x90000, 0x91000, 0x93000, 0x9A000
NDW = 4692                           # dwords copied (five empires)
DATA0, DATA1 = 0x175900, 0x179800      # the rule tables the routines read (checked against the program image: runtime changes?)
GLOBALS = (0x3CFE34, 0x18AFD8 + DD, 0x191CB0 + DD, 0x191CB4 + DD, 0x1918F0 + DD, 0x19199C + DD, 0x191998 + DD)


def u32(x: int) -> bytes:
    return struct.pack('<I', x & 0xFFFFFFFF)


def snap_code(dst: int) -> bytes:
    """Machine code that copies the records and the listed globals to dst."""
    c = b'\x60\x8b\x35' + u32(0x18FF98 + DD) + b'\xbf' + u32(dst) + b'\xb9' + u32(NDW)
    c += b'\x8b\x06\x89\x07\x83\xc6\x04\x83\xc7\x04\x49\x75\xf3'
    for k, g in enumerate(GLOBALS):
        c += b'\xa1' + u32(g) + b'\xa3' + u32(dst + 0x5000 + 4 * k)
    return c + b'\x61'


BOMB_SITE, RING, IDX = 0x61B09, 0x92000, 0x91F00      # the call of the bomb helper: budget, slot counter and the record so far


def ring_stub(i, tgt_la: int) -> bytes:
    """Stub that logs one call into the ring buffer."""
    c = b'\x9c\x60\xa1' + u32(IDX) + b'\xc1\xe0\x07\x05' + u32(RING) + b'\x89\xc7\x89\x0f\x0f\xb7\x03\x89\x47\x04\x8d\x7f\x08'
    c += b'\x89\xd6\xb9' + u32(0x63) + b'\xf3\xa4\xff\x05' + u32(IDX) + b'\x61\x9d'
    return c


STEP_SITES = (0x61D25, 0x61DCA, 0x61E04, 0x61E40, 0x61E7F, 0x61FA7, 0x61FE6, 0x62025)   # helper calls of ship kinds 1 and 4
PREC = 0x9F100
RING2, IDX2, TMP2 = 0x92400, 0x91F10, 0x91F20


def step_stub(la: int, e: int) -> bytes:
    """Unused placeholder, returns no code."""
    orig_tgt = None
    return b''


def install_steps(i) -> None:
    """Record budget (ECX before) and return value (EAX after) of the helper calls of the ship kinds with fighters."""
    i.put(IDX2, bytes(4))
    e = 0x91100
    for site in STEP_SITES:
        la = site + DC
        orig = i.mem(la, 5)
        if orig[0] != 0xE8:
            continue
        tgt = la + 5 + struct.unpack('<i', orig[1:5])[0]
        c = b''
        if site == 0x61E04:      # the fighter helper: copy the empire's record as the helper sees it
            c += b'\x9c\x60\x69\xf0' + u32(0xEA9) + b'\x03\x35' + u32(0x18FF98 + DD) + b'\xbf' + u32(PREC) + b'\xb9' + u32(0xEA9) + b'\xf3\xa4\x61\x9d'
        c += b'\x9c\x89\x0d' + u32(TMP2) + b'\x9d'
        c += b'\xe8' + struct.pack('<i', tgt - (e + len(c) + 5))
        c += b'\x9c\x60\x8b\x3d' + u32(IDX2) + b'\xc1\xe7\x04\x81\xc7' + u32(RING2) + b'\x89\x07\x8b\x0d' + u32(TMP2)
        c += b'\x89\x4f\x04\xc7\x47\x08' + u32(site) + b'\xff\x05' + u32(IDX2) + b'\x61\x9d'
        c += b'\xe9' + struct.pack('<i', (la + 5) - (e + len(c) + 5))
        i.put(e, c)
        i.put(la, b'\xe9' + struct.pack('<i', e - (la + 5)))
        e += (len(c) + 15) & ~15


def install(i) -> None:
    """Patches the hooked call sites of the running game."""
    code = bytearray()
    patches = []
    la = BOMB_SITE + DC
    orig = i.mem(la, 5)
    if orig[0] != 0xE8:
        raise SystemExit(f'bomb site is not a call: {orig.hex()}')
    tgt = la + 5 + struct.unpack('<i', orig[1:5])[0]
    e0 = STUB + 0x800
    stub = ring_stub(i, tgt)
    stub += b'\xe8' + struct.pack('<i', tgt - (e0 + len(stub) + 5))
    stub += b'\xe9' + struct.pack('<i', (la + 5) - (e0 + len(stub) + 5))
    i.put(IDX, bytes(4))
    i.put(e0, stub)
    i.put(la, b'\xe9' + struct.pack('<i', e0 - (la + 5)))
    for k, site in enumerate(SITES):
        la = site + DC
        orig = i.mem(la, 5)
        if orig[0] != 0xE8:
            raise SystemExit(f'site {site:#x} is not a call: {orig.hex()}')
        tgt = la + 5 + struct.unpack('<i', orig[1:5])[0]
        e = STUB + len(code)
        code += b'\x9c\xa3' + u32(CNT + 0x40) + b'\xff\x05' + u32(CNT + 4 * k)      # pushfd; mov [last],eax; inc [cnt]
        code += snap_code(SNAP1) + b'\x9d'                                          # snapshot before; popfd
        code += b'\xe8' + struct.pack('<i', tgt - (STUB + len(code) + 5))           # the original call
        code += b'\x9c' + snap_code(SNAP2) + b'\x9d'
        code += b'\xe9' + struct.pack('<i', (la + 5) - (STUB + len(code) + 5))
        patches.append((la, e))
    i.put(CNT, bytes(0x100))
    i.put(STUB, bytes(code))
    for la, e in patches:
        i.put(la, b'\xe9' + struct.pack('<i', e - (la + 5)))


def run(iid: int, player: int, out: Path, rich: bool = False, accumulated: int = 100000) -> None:
    """The live case: loads the save, lets the original refresh the designs and writes before and after as JSON."""
    import session as S
    import turncmp as T
    i = S.load(iid, S.START)
    i.hl('mouse', '--id', iid, 300, 300, 'move')
    time.sleep(1)
    base = int.from_bytes(i.mem(0x18FF98 + DD, 4), 'little')
    n = int.from_bytes(i.mem(0x191998 + DD, 2), 'little')
    install(i)
    install_steps(i)
    i.put(0x191CB4 + DD, b'\x00')          # Tactical Combat on: the start save has it off, the AI design routine only runs with it on
    if rich:     # most technologies known and a harder difficulty level: the richer branches of the routine
        i.put(base + player * REC + 0x117 + 1, bytes([3 if (t % 5) else 1 for t in range(1, 200)]))
        i.put(0x191CB0 + DD, b'\x03')
    i.put(base + player * REC + 0x1EB, accumulated.to_bytes(4, 'little'))
    i.put(T.RNG_ADDR, (0x12345678).to_bytes(4, 'little'))
    i.click(T.TURN_BUTTON, 0.5)
    i.hl('mouse', '--id', iid, 300, 440, 'move')
    try:
        T.wait_until(lambda: sum(int.from_bytes(i.mem(CNT + 4 * k, 4), 'little') for k in range(3)) >= 1, 120, 'a refresh call', 1.0)
        time.sleep(2)
    finally:
        counts = [int.from_bytes(i.mem(CNT + 4 * k, 4), 'little') for k in range(3)]
        last = int.from_bytes(i.mem(CNT + 0x40, 4), 'little')
        out.write_text(json.dumps(dict(n=n, player=player, counts=counts, last=last,
                                       before=i.mem(SNAP1, 0x5040).hex(), after=i.mem(SNAP2, 0x5040).hex(),
                                       data=i.mem(DATA0 + DD, DATA1 - DATA0).hex(),
                                       ring=i.mem(RING, 0x80 * 6).hex(), steps=i.mem(RING2, 16 * 40).hex(), steps_n=int.from_bytes(i.mem(IDX2, 4), 'little'), prec=i.mem(PREC, 0xEA9).hex(), bss=b''.join(i.mem(DD + 0x170000 + k * 0x4000, 0x4000) for k in range(0x14)).hex(), ring_n=int.from_bytes(i.mem(IDX, 4), 'little'))))
        print('counts', counts, 'last player', last & 0xFFFF)
        i.stop()


def compare(path: Path) -> int:
    """Runs our model on the "before" records of a live case and compares with the original's "after"."""
    import ship_design as S
    import ship_design_ai as A
    from moo2rng import Moo2Rng
    j = json.loads(path.read_text())
    before, after = bytes.fromhex(j['before']), bytes.fromhex(j['after'])
    g = lambda blob: [int.from_bytes(blob[0x5000 + 4 * k:0x5000 + 4 * k + 4], 'little') for k in range(len(GLOBALS))]  # noqa: E731
    g1, g2 = g(before), g(after)
    p = j['last'] & 0xFFFF
    table = bytearray(before[:NDW * 4]) + bytearray(8 * REC - NDW * 4)
    w = S.World(S.read_rules(), table, current=g1[5] & 0xFFFF, n_players=g1[6] & 0xFFFF)
    w.stardate = g1[1] & 0xFFFF
    diff = g1[2] & 0xFF
    tact_off = g1[3] & 0xFF
    no_design = (g1[4] & 0xFFFF)
    if no_design & 0x8000:
        no_design -= 0x10000
    import oracle.emu as E
    img = E.Oracle.from_exe(str(HERE.parents[2] / 'original' / 'install' / '1.31-en' / 'ORION2.EXE') if (HERE.parents[2] / 'original' / 'install').is_dir() else str(next(b / 'original' / 'install' / '1.31-en' / 'ORION2.EXE' for b in HERE.parents if (b / 'original' / 'install').is_dir()))).read(DATA0, DATA1 - DATA0)
    live_data = bytes.fromhex(j['data']) if 'data' in j else b''
    if live_data:
        diffs = [k for k in range(len(live_data)) if live_data[k] != img[k]]
        print('rule table bytes changed at run time:', len(diffs), [hex(DATA0 + k) for k in diffs[:12]])
    print('player', p, 'control', table[p * REC + 0x28], 'tactical off', tact_off, 'difficulty', diff, 'rng before', hex(g1[0]),
          'after', hex(g2[0]), 'stardate', w.stardate)
    rg = Moo2Rng(g1[0])
    ships = bytearray(0)
    A.refresh_ai_designs(w, rg, p, ships, 0, [b''] * 6, diff, no_design)
    aft = after[:NDW * 4]
    bad = 0
    for slot in range(5):
        o = S.slot_off(p, slot)
        live, mod = aft[o:o + 99], bytes(w.p[o:o + 99])
        d = [(hex(k), live[k], mod[k]) for k in range(16, 99) if live[k] != mod[k]]      # bytes 0..15 are the name
        print(f'slot {slot}: live name {bytes(live[:16]).split(bytes(1))[0]!r} hull {live[0x10]} cost {int.from_bytes(live[0x5E:0x60], "little")} '
              f'{"equal" if not d else "DIFFERENT " + str(d[:6])}')
        bad += bool(d)
    print('random state after: live', hex(g2[0]), 'model', hex(rg.state), 'equal' if g2[0] == rg.state else 'DIFFERENT')
    bad += g2[0] != rg.state
    return 1 if bad else 0


if __name__ == '__main__':
    if len(sys.argv) >= 5 and sys.argv[1] == 'run':
        run(int(sys.argv[2]), int(sys.argv[3]), Path(sys.argv[4]), len(sys.argv) > 5 and sys.argv[5] == 'rich')
    elif len(sys.argv) == 3 and sys.argv[1] == 'compare':
        sys.exit(compare(Path(sys.argv[2])))
    else:
        print(__doc__)
