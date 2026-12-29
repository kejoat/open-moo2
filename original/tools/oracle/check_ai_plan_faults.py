# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Shows the faults in the plans of the computer players in the original's own routines (#1735, #1738, #1740, #1741,
#1743, #2215): the random checks of the models hardly ever meet these values.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_plan_faults.py SAVE.GAM [--exe PATH]

Each part puts the values of one fault into the emulator, runs the original's routine and prints what comes out. Exit 0
only when every fault shows itself as docs/re/original-bugs.md describes it.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
import ai_needs as N  # noqa: E402
import economy as EC  # noqa: E402
from oracle import check_ai_buildings as CB  # noqa: E402
from oracle import check_ai_helpers as CH  # noqa: E402
from oracle import check_ai_needs as CN  # noqa: E402
from oracle import check_espionage as CS  # noqa: E402
from oracle import check_ship_design_ai as CD  # noqa: E402
from oracle.check_ai_colonies import patch_segment_ops, prepare  # noqa: E402
from oracle.check_ai_helpers import Env as Bench  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle  # noqa: E402
from oracle.save_state import SaveState  # noqa: E402

BAD: list[str] = []


def expect(what: str, got, want) -> None:
    """Prints a result and notes it when it is not the expected one."""
    print(f"  {what}: {got}" + ("" if got == want else f"  <-- expected {want}"))
    if got != want:
        BAD.append(what)


def strong_ships(exe: Path, save: bytes) -> None:
    """#1735: the needs pass adds up a fleet of one ship with each strength."""
    print("fleet strength in the needs table, by the strength of the only ship")
    o = Oracle.from_exe(str(exe))
    patch_segment_ops(o)
    o.replace(CN.FRAME_UPDATE, lambda oo, r: None)
    st = SaveState(o, save)
    o._heap = st.nebula + 0x10000
    info_addr, str_addr = o.alloc(8 * 0x3A + 16), o.alloc(500 * 16 + 16)
    o.w32(CN.G_INFO, info_addr)
    o.w32(CN.G_STRENGTHS, str_addr)
    for strength, want in ((32767, 32767), (32768, -32768), (34020, -31516), (64000, -1536)):
        b = bytearray(save)
        g = EC.Game.from_save(bytes(b))
        for i in range(g.num_ships):  # one warship in orbit, of empire 0; the others are free records
            so = EC.SHIP_OFF + i * EC.SHIP_SIZE
            b[so + 0x63], b[so + 0x64], b[so + 0x11] = 0, 5 if i else 0, 0
        prepare(o, st, bytes(b), run_step=False)
        info = bytearray(8 * 0x3A)
        for p in range(8):
            struct.pack_into("<h", info, p * 0x3A + 0xC, 1)
            info[p * 0x3A + 0xE:p * 0x3A + 0xE + 8] = b"\1" * 8
        o.write(info_addr, bytes(info))
        o.write(str_addr, struct.pack("<H", strength) * (500 * 8))
        o.call(CN.FN_NEEDS, max_insn=50_000_000)
        expect(f"strength {strength}", struct.unpack("<i", o.read(N.A_STRENGTH, 4))[0], want)


def spy_groups(exe: Path) -> None:
    """#1738: one empire to steal from and no spies at home to answer."""
    print("spies left after the plan of a computer empire, by the number before")
    c = CS.Check(exe, False)
    for total, want in ((63, 63), (64, 1), (126, 63)):
        left = set()
        for seed in range(1, 6):
            rng = random.Random(seed)
            t = bytearray(CS.SIZE)
            for tech in range(1, 100):
                t[CS.D.REC + 0x117 + tech] = 3
                t[0x117 + tech] = 1
            t[0x584 + 1] = t[CS.D.REC + 0x584] = 1
            t[0xE57], t[0xE57 + 1] = max(total - 63, 0), min(total, 63)
            s = dict(t=t, n=2, ncol=0, leaders=CS.rand_leaders(rng), colonies=CS.rand_colonies(rng, 2, 0),
                     state=seed * 7919, diff=2, stardate=36000, restrict=0, flag34=0, skills=[0] * 16, star=[1] * 8)
            c.blk = set()
            c.poke(s)
            c.o.call(CS.ADDR["ai"], eax=c.player)
            left.add(sum(c.o.read(c.player + 0xE57, 2)[k] & 0x3F for k in range(2)))
        expect(f"{total} spies", sorted(left), [want])


def spy_targets(exe: Path) -> None:
    """#2215: two empires with the same to steal and the same guard at home."""
    c = CS.Check(exe, False)
    rec = CS.D.REC

    def groups(defence: tuple, techs: int, guard: int, group: int, foreign: int) -> int:
        """How many of 200 groups go to the second one; `foreign` spies of others are there."""
        chosen = 0
        for seed in range(1, 201):
            t = bytearray(CS.SIZE)
            for tech in range(1, techs):
                t[tech + 0x117] = 1
                t[rec + 0x117 + tech] = t[2 * rec + 0x117 + tech] = 3
            for empire in (1, 2):
                t[0x584 + empire] = t[empire * rec + 0x584] = 1
                t[empire * rec + 0xE57 + empire] = guard
            left = foreign
            for other in range(3, 8):
                t[other * rec + 0xE57 + 2] = min(left, 63)
                left -= min(left, 63)
            t[0xE57] = group
            rng = random.Random(seed)
            s = dict(t=t, n=8, ncol=0, leaders=CS.rand_leaders(rng), colonies=CS.rand_colonies(rng, 8, 0),
                     state=seed * 7919, diff=2, stardate=36000, restrict=0, flag34=0,
                     skills=[0, 0, 0, defence[0], 0, defence[1]] + [0] * 10, star=[1] * 8)
            c.blk = set()
            w = c.model(s)
            CS.E.ai_spies(w, 0)
            c.poke(s)
            c.o.call(CS.ADDR["ai"], eax=c.player)
            after = c.o.read(c.player, CS.SIZE)
            if after != bytes(w.d.t):
                BAD.append(f"model of the spies, defence {defence}")
            chosen += after[0xE57 + 2] & 0x3F == group
        return chosen

    print("groups of 200 a computer empire sends to the better protected of two empires (the other one's defence is 50)")
    for defence, want in ((50, 101), (99, 4), (100, 0), (101, 200), (102, 200), (108, 200)):
        expect(f"defence {defence}", groups((50, defence), 100, 5, 5, 0), want)
    print("groups of 200 to an empire with spies of others, the other one has none: more make it more tempting")
    for foreign, want in ((20, 192), (210, 4)):
        expect(f"{foreign} spies", groups((1, 1), 204, 2, 1, foreign), want)


def heavy_mount(exe: Path) -> None:
    """#1740: an empire with beams 3 and 6 against a shield of level 4."""
    print("heavy weapon of the computer's choice with weapons 3 and 6 known")
    c = CD.AICheck(exe, False)
    weapons = c.rules["design.weapon"]
    best = c.rules["design.shield"][4][0]
    for difficulty, want in ((1, 3), (2, 6), (4, 6)):
        t = bytearray(CD.C.SIZE)
        rec = CD.S.PLAYER_REC
        t[best + CD.S.P_TECH_STATE] = 3
        for w in (3, 6):
            t[rec + CD.S.P_TECH_STATE + weapons[w][0]] = 3
        t[rec + CD.S.P_CONTROL] = 3
        c.poke(t, 0, 0)
        c.o.w8(CD.G_DIFFICULTY, difficulty)
        c.o.w8(CD.C.G_TACTICAL_OFF, 0)
        out = c.out
        c.o.call(CD.AD["beamchoice"], eax=1, edx=3, ebx=out, ecx=out + 6,
                 stack=(out + 12, out + 2, out + 8, out + 14, out + 4, out + 10, out + 16))
        expect(f"difficulty {difficulty}: weapon", c.o.r16(out + 4), want)
    print(f"  weapon 6 may have the modifiers {c.rules['design.weapon_flags'][6][2]:#x}; the heavy mount is 0x2")


def shortage(exe: Path, save: bytes) -> None:
    """#1741: the value of building 38 by industry, and by the income of a rich empire."""
    print("value of building 38 for a colony")
    o = Oracle.from_exe(str(exe))
    patch_segment_ops(o)
    for addr in (CB.FN_CAN_BUILD, CB.FN_DELETE_PROD, 0xCFF02):
        o.replace(addr, lambda oo, r: 0)
        o.unreplace(addr)
    st = SaveState(o, save)
    o._heap = st.nebula + 0x10000
    info, counts = o.alloc(EC.COLONY_SLOTS * 7 + 16), o.alloc(EC.STAR_SLOTS * 0x31 + 16)
    o.w32(CH.G_COLONY_INFO, info)
    o.w32(CH.G_STAR_COUNTS, counts)
    for industry, pops, income, want in ((12, 5, 0, 1000), (14, 5, 0, 1000), (15, 5, 0, 0), (16, 5, 0, 1), (19, 5, 0, 2),
                                         (16, 4, 0, 0), (16, 4, -63, 0), (16, 4, -64, 1)):
        g, _ = CB.setup(o, st, save, random.Random(1), info, counts)
        c = next(iter(EC.live_colonies(g)))
        p = g.colonies.i8(c, 0)
        g.colonies.w8(c, 0x0A, pops)
        g.colonies.w16(c, 0xE9, industry)
        for building in (0x13D, 0x14C, 0x138):  # nothing cheaper is missing
            g.colonies.w8(c, building, 1)
        g.players.w16(p, 0xB2, income)
        g.players.w16(p, 0x32, 5000)
        g.players.w16(p, 0x34, 0)
        st.write_table("colony", bytes(g.colonies.data))
        st.write_table("player", bytes(g.players.data))
        addr = st.addr("colony", c)
        got = o.call(CB.FN_SCORE, eax=addr, edx=38, ecx=addr, max_insn=200_000).eax & 0xFFFFFFFF
        expect(f"industry {industry}, {pops} people, income {income}", got, want)


def better_shield(exe: Path, save: Path) -> None:
    """#1743: the same ship with an older, the same and a better shield than its owner can build."""
    print("strength of the same ship, its owner knows shield 3")
    bench = Bench(exe, [save])
    o = bench.o
    rules = CH.S.read_rules()
    for tech, typ in enumerate(CH.S.tech_types(rules)):
        o.w8(0x176085 + 13 * tech, typ)
    got = {}
    for shield in (1, 3, 5):
        b = bytearray(bench.saves[0])
        for k in range(1, 6):
            b[EC.PLAYER_OFF + 0x117 + rules["design.shield"][k][0]] = 3 if k <= 3 else 0
        so = EC.SHIP_OFF
        b[so:so + EC.SHIP_SIZE] = bytes(EC.SHIP_SIZE)
        b[so + 0x10], b[so + 0x12], b[so + 0x13] = 2, shield, 1
        struct.pack_into("<h", b, so + 0x1C, 20)
        b[so + 0x1E] = b[so + 0x1F] = 10
        struct.pack_into("<h", b, so + 0x74, -1)
        CH.load_case(bench, bytes(b), random.Random(1))
        o.w8(CH.G_TACTICAL, 0)
        got[shield] = o.call(CH.FN_VS_SHIPS, eax=0, edx=1, max_insn=5_000_000).eax & 0xFFFF
    for shield, want in ((1, 100), (3, 100), (5, 80)):
        expect(f"shield {shield}: {got[shield]}, percent of the usual", round(got[shield] * 100 / max(got[3], 1)), want)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("save", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    a = ap.parse_args(argv)
    save = a.save.read_bytes()
    strong_ships(a.exe, save)
    spy_groups(a.exe)
    spy_targets(a.exe)
    heavy_mount(a.exe)
    shortage(a.exe, save)
    better_shield(a.exe, a.save)
    print("every fault shows itself" if not BAD else f"{len(BAD)} not as described")
    return 1 if BAD else 0


if __name__ == "__main__":
    sys.exit(main())
