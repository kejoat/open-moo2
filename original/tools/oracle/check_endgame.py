# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the end-of-game model: original/tools/endgame.py against the original's routines (issue #123).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_endgame.py SAVE.GAM [--exe PATH] [-n 1500]
                                                                                      [--seed 1] [--only NAME[,NAME]] [--control]

Per case a random world (the tables of the save with random owners, colonies, ships, leaders, empires, picks, scores, treaties,
spies) is put into the emulator and into the model, one routine runs on both, and the whole colony / planet / star / ship /
leader / player tables, the result (or the score parts the routine leaves in its work block) and the list of calls into
other subsystems are compared. Callees outside the end-of-game code (colony hand-over, star recalculation, colony and ship
removal, leader release, tech gain and test, the two fleet-screen updates, the race-table archive load) are replaced by
stand-ins in the emulator only, and the model records the same calls. `--control` changes rule values of the model on
purpose, one at a time; the checks must then fail. Exit code 0 = no mismatch.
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
import endgame as EG  # noqa: E402
import events as EV  # noqa: E402
import check_events as CE  # noqa: E402
from economy import s8, s16  # noqa: E402

CUR, GSIZE, WORK = 0x19199C, 0x191CB2, 0x1947C0
A = dict(race=0x58F4A, score=0x9D977, mark=0x7A1A8, icons=0x8A4C4, elim=0xE45FF, absorb=0xE4B5F, handover=0xE493A)
S = dict(race_load=0x126B42, leader_release=0x933F2, leader_pool=0x944A3, may_get=0xE412B, gain=0xE4204, transfer=0xE481F,
         refresh=0xE5296, destroy=0xDCDAC, ship_remove=0xA163A, fleet_a=0xA0305, fleet_b=0xA07C8)
# parts of the score work block: model key -> offset of the word
PARTS = dict(conquest=0x76, tech=0xA8, antares=0x69, orion=0xA2, council=0xB0, captured=0x6C, people=0xA4, time=0xAC,
             total=0xAA, percent=0xB6, score=0xAE)
# rule values changed one at a time by --control: name -> (module attribute, wrong value)
MUTATIONS = {"area": ("AREA_POINTS", 4), "flag": ("FLAG_POINTS", 6), "conquest": ("CONQUEST_POINTS", 49),
             "antares": ("ANTARES_POINTS", 251), "orion": ("ORION_POINTS", 99), "council": ("COUNCIL_POINTS", 101),
             "time": ("TIME_BASE", 0x51), "per_size": ("TIME_PER_SIZE", 0x15), "budget": ("PICK_BUDGET", 11),
             "bonus": ("PICK_BONUS_POINTS", 5), "unit": ("PICK_UNIT", 9), "flat": ("PICK_FLAT", 101),
             "spies": ("MAX_SPIES", 62), "codes": ("PICK_CODES", ((-50, 50, 99),) + EG.PICK_CODES[1:]),
             "cost_flags": ("COST_FLAGS_AT", 0x20), "hand_mark": ("STAR_HAND", 0x68), "star_mask": ("STAR_MASK", 0x39),
             "killer": ("P_KILLER", 0x205), "contact": ("P_CONTACT", 0x585), "orbit": ("STAR_ORBIT", 0x4C),
             "leader_slot": ("STAR_LEADER", 0x43), "spy_row": ("P_SPIES", 0xE58), "treaty_row": ("P_TREATY2", 0x630)}


class Gen(random.Random):
    def b(self, *choices):
        return self.choice(choices)


class Check(CE.Check):
    """The economy check extended for the end-of-game routines."""
    def __init__(self, exe, save, control):
        self.work = None
        super().__init__(exe, save, control)
        o = self.o
        self.work = self.st.nebula + 0x2000
        o.map(self.work, b"", 0x1000)
        o.w32(WORK, self.work)
        self.costbuf = self.st.nebula + 0x4000
        o.map(self.costbuf, b"", 0x1000)
        self.salt = 0

    # --- stand-ins -----------------------------------------------------------------------------------------------------------
    def _stubs(self) -> None:
        o, st = self.o, self.st

        def rec(name, *vals):
            self.log.append((name,) + tuple(vals))

        def player_of(ptr):
            return (ptr - st.base["player"]) // 0xEA9

        def idx(ptr, table, size):
            return (ptr - st.base[table]) // size

        o.replace(S["race_load"], lambda o, r: self.costbuf)
        o.replace(S["leader_release"], lambda o, r: rec("leader_release", s16(r["eax"] & 0xFFFF)))
        o.replace(S["leader_pool"], lambda o, r: rec("leader_to_pool", s16(r["eax"] & 0xFFFF)))
        o.replace(S["may_get"], lambda o, r: int(may_get(self.salt, s16(r["edx"] & 0xFFFF))))
        o.replace(S["gain"], lambda o, r: rec("gain_tech", player_of(r["eax"]), s16(r["edx"] & 0xFFFF)))
        o.replace(S["transfer"], lambda o, r: rec("colony_transfer", idx(r["eax"], "colony", 0x169), s16(r["edx"] & 0xFFFF)))
        o.replace(S["refresh"], lambda o, r: rec("star_refresh", idx(r["eax"], "star", 0x71)))
        o.replace(S["destroy"], lambda o, r: rec("colony_destroy", idx(r["eax"], "colony", 0x169), s16(r["edx"] & 0xFFFF)))
        o.replace(S["ship_remove"], lambda o, r: rec("ship_remove", s16(r["eax"] & 0xFFFF)))
        o.replace(S["fleet_a"], lambda o, r: rec("fleet_update_a"))
        o.replace(S["fleet_b"], lambda o, r: rec("fleet_update_b"))

    def world(self, rng, kinds=True):
        return build(self, rng)

    # --- poke / compare ------------------------------------------------------------------------------------------------------
    def poke(self, w) -> None:
        super().poke(w)
        o = self.o
        o.w16(CUR, w.cur)
        o.w8(GSIZE, w.size)
        o.write(self.costbuf, bytes(w.costs))
        o.write(self.work, bytes(0x125))
        o.w8(self.work + 0x68, getattr(w, "work_empire", 0))
        self.salt = w.salt

    def work_words(self) -> dict:
        """The original's working words."""
        return {k: self.o.r16(self.work + off) for k, off in PARTS.items()}


def may_get(salt: int, tech: int) -> bool:
    return (salt * 31 + tech * 7) % 3 != 0


def build(chk: Check, rng: Gen):
    """A random world for the end-of-game routines."""
    w = CE.Check.world(chk, rng, kinds=False)
    g = w.g
    pl, co, ld, sh, st = g.players, g.colonies, g.leaders, g.ships, g.stars
    n = g.num_players
    w.cur = rng.randrange(n)
    w.size = rng.choice([0, 1, 2, 3, 4, 5, 0, 1, rng.randrange(256)])
    w.salt = rng.getrandbits(16)
    w.costs = bytearray(rng.choice([rng.randrange(256), rng.randrange(-6, 9) & 0xFF, 0, 1, 0xFF]) for _ in range(0x100))
    w.stardate = 35000 + rng.choice([0, 1, 49, 100, 250, 400, 800, 1500, 3000, 20000, rng.randrange(0, 30000)])
    for p in range(n):
        pl.w8(p, EV.P_ELIM, rng.choice([0, 0, 0, 1]))
        for k in range(8):
            pl.w8(p, EG.P_CONTACT + k, rng.choice([0, 1, 1, 0xFF, rng.randrange(256)]))
            pl.w8(p, EG.P_SPIES + k, rng.choice([0, 1, 5, 30, 62, 63, 0x40 | 7, 0x80 | 63, 0xC0, rng.randrange(256)]))
        pl.w8(p, EG.P_SEE_ALL, rng.choice([0, 0, 0, 0, 1]))
        pl.w8(p, EG.P_SEE_ALL2, rng.choice([0, 0, 0, 0, 1]))
        picks = bytearray(31)
        picks[0] = rng.choice([0, 2, 4, 6, 8, 9, 20, 41, rng.randrange(0, 128), 127])
        for i in range(9):
            codes = EG.PICK_CODES[i]
            picks[i + 1] = rng.choice([codes[0] & 0xFF, codes[1] & 0xFF, codes[2] & 0xFF, 0, rng.randrange(256)])
        for j in range(10, 31):
            picks[j] = rng.choice([0, 1, 1, 0xFF, 2, rng.randrange(256)])
        pl.data[pl.off(p, EG.P_PICKS):pl.off(p, EG.P_PICKS) + 31] = picks
        pl.w8(p, EG.P_TECH_FLAG, rng.choice([0, 3, 3, 1, rng.randrange(256)]))
        for i in range(EG.AREAS):
            pl.w8(p, EG.P_AREAS + i, rng.choice([0, 1, 2, 3, 3]))
        for i in range(8):
            pl.w8(p, EG.P_FLAGS_8 + i, rng.choice([0, 0, 1, 5, 255]))
            pl.w16(p, EG.P_CONQUERED + 2 * i, rng.choice([0, 0, 0, 35010, rng.randrange(65536)]))
        pl.w8(p, EG.P_ORION, rng.choice([0, 1, 5]))
        pl.w8(p, EG.P_ANTARES, rng.choice([0, 0, 1, 7]))
        pl.w8(p, EG.P_COUNCIL, rng.choice([0, 0, 1, 2]))
        pl.w16(p, EG.P_CAPTURED, rng.choice([0, 1, 7, 100, 1000, 65535, rng.randrange(65536)]))
        pl.w8(p, EG.P_KILLER, rng.choice([0, 1, 2, 3, 4, 7, 8, 0x80, 0xFF, rng.randrange(256)]))
        pl.w8(p, EG.P_MASTER, rng.choice([0xFF, 0xFF, rng.randrange(n)]))
        pl.w16(p, EG.P_TOTAL_A, rng.choice([0, 100, 0x7FFF, 0xFFFF, rng.randrange(65536)]))
        pl.w16(p, EG.P_TOTAL_B, rng.choice([0, 100, rng.randrange(65536)]))
        pl.data[pl.off(p, EG.P_TREASURY):pl.off(p, EG.P_TREASURY) + 4] = struct.pack("<I", rng.choice([0, 5, 0xFFFFFFFF, 0x7FFFFFFF, rng.getrandbits(32)]))
        for base in (EG.P_TREATY, EG.P_TREATY2, EG.P_TREATY3):
            for k in range(8):
                pl.w8(p, base + k, rng.choice([0, 1, 2, 5, rng.randrange(256)]))
        for k in range(8):
            pl.w16(p, EG.P_TREATY4 + 2 * k, rng.choice([0, 3, rng.randrange(65536)]))
        for t in range(EG.AREAS):
            pl.w8(p, EG.P_TECH_STATE + t, rng.choice([0, 1, 3, 3]))
    for c in range(g.num_colonies):
        co.w8(c, EG.COL_OWNER, rng.choice([rng.randrange(n)] * 6 + [0xFF, rng.randrange(8)]))
        co.w8(c, EG.COL_FLAG6, rng.choice([0, 1, 1, 5]))
        co.w8(c, EG.COL_POP, rng.choice([0, 1, 4, 30, 255, rng.randrange(256)]))
    for i in range(g.num_ships):
        sh.w8(i, EG.SH_OWNER, rng.choice([rng.randrange(n)] * 3 + [0xFF]))
        sh.w16(i, EG.SH_LEADER, rng.choice([0xFFFF, 0xFFFF, rng.randrange(EG.LEADERS)]))
    nstars = w.num_stars
    for s in range(nstars):
        for e in range(8):
            st.w8(s, EG.STAR_HAND + e, rng.choice([0xFF, 0xFF, rng.randrange(n)]))
            st.w8(s, EG.STAR_LEADER + e, rng.choice([0xFF, 0xFF, rng.randrange(EG.LEADERS)]))
        st.w8(s, EG.STAR_AUX, rng.randrange(256))
        st.w8(s, EG.STAR_PRESENT, rng.randrange(256))
    nships = max(g.num_ships, 1)
    for k in range(EG.LEADERS):
        ld.w8(k, EG.LD_OWNER, rng.choice([0xFF, rng.randrange(n), rng.randrange(n)]))
        ld.w8(k, EG.LD_STATE, rng.choice([0, 1, 5, 0xFF, 0xFE]))
        kind = rng.choice([0, 1])
        ld.w8(k, EG.LD_KIND, kind)
        ld.w16(k, EG.LD_REF, rng.choice([0xFFFF, rng.randrange(nships) if kind == 0 else rng.randrange(nstars)]))
        ld.w8(k, EG.LD_AUX, rng.randrange(256))
    w.end = EG.End(g, current=w.cur, num_stars=nstars, galaxy_size=w.size, stardate=w.stardate, race_costs=bytes(w.costs),
                   spy_hook_may_get=lambda master, t: may_get(w.salt, t), effects=w.effects)
    return w


def checks(chk: Check):
    """All checks: how to make a case and how to call both sides."""
    R = {}

    def emp(w, r):
        return r.randrange(w.g.num_players)

    def score_case(w, r):
        e = emp(w, r)
        w.work_empire = e
        w.e_arg = e
        return dict(addr=A["score"], eax=e, conv=lambda x: chk.work_words())

    def score_model(w, k):
        parts = EG.final_score(w.end, k["eax"])
        return {key: parts[key] & 0xFFFF for key in PARTS}

    R["score"] = (score_model, score_case)

    def race_case(w, r):
        return dict(addr=A["race"], eax=emp(w, r), conv=lambda x: x.eax & 0xFFFF)
    R["race"] = (lambda w, k: EG.race_modifier(w.end, k["eax"]) & 0xFFFF, race_case)

    def mark_case(w, r):
        return dict(addr=A["mark"], eax=r.randrange(w.num_stars), edx=w.cur, conv=lambda x: s16(x.eax & 0xFFFF))
    R["mark"] = (lambda w, k: EG.star_mark(w.end, k["eax"]), mark_case)
    R["icons"] = (lambda w, k: EG.ship_icons_update(w.end), lambda w, r: dict(addr=A["icons"], conv=lambda x: None))

    def elim_case(w, r):
        e = emp(w, r)
        return dict(addr=A["elim"], eax=chk.st.addr("player", e), e=e, conv=lambda x: None)
    R["eliminate"] = (lambda w, k: EG.empire_eliminate(w.end, k["e"]), elim_case)

    def absorb_case(w, r):
        e = emp(w, r)
        m = r.choice([x for x in range(w.g.num_players) if x != e])
        return dict(addr=A["absorb"], eax=e, edx=m, conv=lambda x: None)
    R["absorb"] = (lambda w, k: EG.absorb_empire(w.end, k["eax"], k["edx"]), absorb_case)

    def hand_case(w, r):
        return dict(addr=A["handover"], eax=r.randrange(w.num_stars), edx=emp(w, r), ebx=emp(w, r), conv=lambda x: None)
    R["handover"] = (lambda w, k: EG.star_handover(w.end, k["eax"], k["edx"], k["ebx"]), hand_case)
    return R


def run_all(exe, save, n, seed, only, verbose) -> "Check":
    """Runs the chosen checks and returns the counts and failures."""
    chk = Check(exe, save, False)
    chk.verbose = verbose
    R = checks(chk)
    rng = Gen(seed)
    for name, (fn, call) in R.items():
        if only and name not in only:
            continue
        chk.run(name, fn, call, rng, n)
    return chk


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("save", type=Path)
    ap.add_argument("--exe", type=Path, default=CE.default_exe())
    ap.add_argument("-n", type=int, default=600)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true")
    ap.add_argument("--verbose", action="store_true")
    a = ap.parse_args()
    save = a.save.read_bytes()
    only = [x for x in a.only.split(",") if x]
    if not a.control:
        chk = run_all(a.exe, save, a.n, a.seed, only, a.verbose)
        for k, v in chk.counts.items():
            print(f"{k}: {v} cases")
        for b in chk.bad[:40]:
            print("MISMATCH", b)
        print("MISMATCHES:", len(chk.bad))
        return 1 if chk.bad else 0
    # negative control: each wrong rule value must make at least one check fail
    escaped = []
    for name, (attr, val) in MUTATIONS.items():
        old = getattr(EG, attr)
        setattr(EG, attr, val)
        try:
            chk = run_all(a.exe, save, max(a.n // 3, 100), a.seed, only, False)
        finally:
            setattr(EG, attr, old)
        print(f"control {name}: {len(chk.bad)} mismatches")
        if not chk.bad:
            escaped.append(name)
    print("ESCAPED:", escaped)
    return 1 if escaped else 0


if __name__ == "__main__":
    sys.exit(main())
