# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the event model: original/tools/events.py against the original's routines (issue #109).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_events.py SAVE.GAM [--exe PATH] [-n 2000]
                                                                                      [--seed 1] [--only NAME[,NAME]] [--control]

Per case a random world (colonies on random planets, owners, planet types, ships, empires, 36 random event slots,
difficulty, options, stardate, random state) built from the save is put into the emulator and into the model, one
routine runs on both, and the whole colony / planet / star / ship / player tables, the event slots, the event
globals, the random state and the list of calls into other subsystems are compared. Callees outside the event code
(colony recalculation, tech gain, damage to a colony, relation changes, picking a fleet or tech list, max population)
are replaced by stand-ins in the emulator only, and the model records the same calls. `--control` changes one rule value
of the model on purpose; the check must then fail. Exit code 0 = no mismatch.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import events as EV  # noqa: E402
from economy import Game, s16  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402
from oracle.save_state import SaveState  # noqa: E402

RNG = 0x1B1E34
G_STARDATE, G_DIFF, G_OPT_EVENTS, G_OPT_INV, G_MODE = 0x18AFD8, 0x191CB0, 0x191BDE, 0x191CAF, 0x1920E2
G_LAST, G_DELAY = 0x192CE8, 0x192CEC
SLOTS = 0x192BA4
A = dict(  # routine addresses
    event_luck_tick=0x245C4, event_luck_roll=0x24511, victim=0x22D57, bad_event=0x230B6, slot9=0x233FA, colony_event=0x23E60,
    star_event=0x242FC, clear_colony=0x2401F, colony_any=0x23D44, colony_free=0x23DA0, habitable=0x2310C,
    not_barren=0x231B4, rich=0x2325E, poor=0x232BB, contact=0x23B7D, star_owned=0x23BEC, ship=0x23CED,
    leader=0x23CA1, star_col=0x23A5F, orbit=0x23B28, research=0x23B64, pirate=0x2448F, tally=0x23563,
    monster=0x2332C, reset=0x201A4, periodic=0x201F9, determine=0x2230A, turn=0x206A2,
    dmg_impact=0x23780, dmg_accident=0x23833, dmg_quake=0x238A8)
S = dict(recalc=0xE2A70, planet_changed=0xB206F, gain_tech=0xE4204, relation=0x4E3B5, research_complete=0xE4410,
         leader_lost=0x941C6, ship_lost=0xA163A, spawn=0xA16BF, colony_dies=0xDCDAC, ship_lost_of=0x100618,
         damage=0xDD2F2, tech_choices=0x58853, fleet=0x100519, max_pop=0xE0B4F)
SETTERS = (0x233AB, 0x233B8, 0x233C5, 0x233D2, 0x233E6)


def default_exe() -> Path:
    """The installed EXE of the own copy."""
    for base in HERE.parents:
        p = base / "original" / "install" / "1.31-en" / "ORION2.EXE"
        if p.is_file():
            return p
    return HERE.parents[1] / "install" / "1.31-en" / "ORION2.EXE"


class CaseHooks(EV.Hooks):
    """Deterministic stand-ins for the routines the model does not cover (same object feeds emulator and model)."""

    def __init__(self, salt: int) -> None:
        self.salt = salt

    def tech_choices(self, player):
        """Stand-in answers derived from the case's salt."""
        n = (self.salt >> (player & 7)) % 3
        return [((self.salt >> 3) + 7 * i + player) % 80 + 1 for i in range(n)]

    def fleet_pick(self, player):
        if (self.salt >> (player & 7)) & 1:
            return (1, (self.salt + player) % 9 + 1, (self.salt >> 4) % 40)
        return (0, 0, 0)

    def max_pop(self, colony, player):
        return ((self.salt >> 2) + colony * 5 + player) % 12

    def damage(self, req):
        out = bytearray(0x49)
        r = random.Random(self.salt ^ sum(req))
        struct.pack_into("<I", out, 0x0C, r.choice((0, 1, 2, 5, 40000, r.getrandbits(32))))
        for i in range(0x31):
            out[0x0E + i] = r.choice((0, 0, 1, 1, 2))
        return bytes(out)


class LogRng(Moo2Rng):
    """A generator that logs what was drawn from it."""
    def __init__(self, state, log):
        super().__init__(state)
        self.log = log

    def rnd(self, n):
        self.log.append(n)
        return super().rnd(n)


def rpick(rng, *vals):
    return rng.choice(vals)


class Check:
    """The event routines in the emulator with stand-ins."""
    trace_rnd = False

    def __init__(self, exe: Path, save: bytes, control: bool) -> None:
        self.o = Oracle.from_exe(exe)
        self.st = SaveState(self.o, save)
        self.save = save
        self.control = control
        self.log: list = []
        self.hooks = CaseHooks(0)
        self.counts: dict = {}
        self.cover: dict = {}
        self.verbose = False
        self.bad: list = []
        self._stubs()
        self.rnd_log: list = []
        self.model_rnd: list = []

    # --- stand-ins ---------------------------------------------------------------------------------------------------
    def _stubs(self) -> None:
        o, st = self.o, self.st

        def s16r(v):
            return s16(v & 0xFFFF)

        def player_of(ptr):
            return (ptr - st.base["player"]) // 0xEA9

        def rec(name, *vals):
            self.log.append((name,) + tuple(vals))

        def rnd(o, r):
            m = Moo2Rng(o.r32(RNG))
            v = m.rnd(r["eax"])
            o.w32(RNG, m.state)
            self.rnd_log.append(r["eax"])
            return v
        if self.trace_rnd:
            o.replace(0x1247A0, rnd)

        o.replace(S["recalc"], lambda o, r: rec("recalc", s16r(r["eax"])))
        o.replace(S["planet_changed"], lambda o, r: rec("planet_changed", s16r(r["eax"]), r["edx"] & 0xFFFF))
        o.replace(S["gain_tech"], lambda o, r: rec("gain_tech", player_of(r["eax"]), s16r(r["edx"])))
        o.replace(S["relation"], lambda o, r: rec("relation", s16r(r["eax"]), s16r(r["edx"]), s16r(r["ebx"]),
                                                   r["ecx"] & 0xFFFF), ret_pop=8)
        o.replace(S["research_complete"], lambda o, r: rec("research_complete", player_of(r["eax"]), s16r(r["edx"]),
                                                            r["ebx"] & 0xFFFF))
        o.replace(S["leader_lost"], lambda o, r: rec("leader_lost", s16r(r["eax"])))
        o.replace(S["ship_lost"], lambda o, r: rec("ship_lost", s16r(r["eax"])))
        o.replace(S["spawn"], lambda o, r: rec("spawn_monster", s16r(r["eax"]), s16r(r["edx"]), r["ebx"] & 0xFFFF))
        o.replace(S["colony_dies"], lambda o, r: rec("colony_dies", (r["eax"] - st.base["colony"]) // 0x169,
                                                      s16r(r["edx"])))
        o.replace(S["ship_lost_of"], lambda o, r: rec("ship_lost_of", s16r(r["eax"])))

        def damage(o, r):
            req = o.read(r["eax"], 0x49)
            rec("damage", bytes(req))
            resp = self.hooks.damage(bytes(req))
            o.write(r["eax"] + 0x0C, resp[0x0C:0x3F])

        o.replace(S["damage"], damage)

        def tech_choices(o, r):
            p = s16r(r["eax"])
            lst = self.hooks.tech_choices(p)
            rec("tech_choices", p, tuple(lst))
            for i, t in enumerate(lst):
                o.w16(r["edx"] + 2 * i, t)
            o.w16(r["ebx"], len(lst))

        o.replace(S["tech_choices"], tech_choices)

        def fleet(o, r):
            p = s16r(r["eax"])
            f = self.hooks.fleet_pick(p)
            rec("fleet_pick", p, f)
            o.write(r["edx"], bytes(0x10))
            if f[0]:
                o.w8(r["edx"], 1)
                o.w32(r["edx"] + 1, f[1])
                o.w32(r["edx"] + 5, f[2])

        o.replace(S["fleet"], fleet)

        def max_pop(o, r):
            col = s16r(o.r16(r["eax"]))
            mp = self.hooks.max_pop(col, s16r(r["edx"]))
            rec("max_pop", col, s16r(r["edx"]), mp)
            return mp

        o.replace(S["max_pop"], max_pop)

    # --- world generation ------------------------------------------------------------------------------------------
    def world(self, rng: random.Random, kinds: bool = True) -> EV.Ev:
        g = Game.from_save(self.save)
        n = g.num_players
        nstars = struct.unpack_from("<H", self.save, 0x17AD1)[0]
        w = EV.Ev(g)
        w.num_stars = nstars
        w.hooks = CaseHooks(rng.getrandbits(32))
        w.stardate = 35000 + rng.choice([0, 30, 49, 50, 51, 99, 100, 149, 150, 199, 200, 249, 250, 299, 300, 301,
                                         rng.randrange(0, 1200)])
        w.difficulty = rng.choice([0, 1, 2, 3, 4, 4, 2, 5])
        w.opt_events = rng.choice([0, 1, 1, 1])
        w.opt_invaders = rng.choice([0, 1])
        w.mode = rng.choice([0, 0, 0, 1])
        w.last_event = w.stardate - rng.choice([0, 3, 10, 30, 80, 200, 800, -5])
        w.delay = rng.choice([0, 1, 4, 5, 5, 9])
        pl, co, pn, sr, sh = g.players, g.colonies, g.planets, g.stars, g.ships
        for p in range(n):
            pl.w8(p, EV.P_ELIM, rng.choice([0, 0, 0, 0, 1]))
            pl.w8(p, EV.P_CTL, rng.choice([100, 0, 3]))
            pl.data[pl.off(p, EV.P_TREASURY):pl.off(p, EV.P_TREASURY) + 4] = struct.pack(
                "<i", rng.choice([0, 50, 99, 100, 101, 3000, -50, rng.randrange(-5000, 90000)]))
            pl.w16(p, EV.P_THREAT, rng.choice([0, 1, 3, 4, 5, 20]))
            pl.w16(p, EV.P_STRENGTH, rng.choice([0, 1, 2, 5, 7, 40, 300, 0xFFF0, rng.randrange(0, 0x10000)]))
            # real populations are 1 .. 31999 (the victim picks read a stale local when no empire beats the start value)
            pl.w16(p, EV.P_POP, rng.choice([1, 5, 17, 100, 250, 400, 31999, 1000, rng.randrange(1, 1000),
                                            rng.randrange(1, 1000), rng.randrange(1, 32000)])
                   if pl.u8(p, EV.P_ELIM) == 0 else rng.choice([0, 1, 0x8001, 0xFFF0]))
            pl.data[pl.off(p, EV.P_RESEARCH_ACC):pl.off(p, EV.P_RESEARCH_ACC) + 4] = struct.pack(
                "<i", rng.choice([0, 9, 10, 11, 49, 50, 99, 100, 5000, -7, rng.randrange(0, 3000)]))
            pl.w8(p, EV.P_RESEARCH_TARGET, rng.randrange(0, 80))
            for k in range(8):
                pl.w8(p, EV.P_CONTACT + k, rng.choice([0, 0xFF, rng.randrange(256), rng.randrange(256)]))
                pl.w8(p, EV.P_TREATY + k, rng.choice([0, 1, 2, 3, 4, 5, 6, 3]))
            pl.w8(p, EV.P_POLLUTION_PROOF, rng.choice([0, 0, 1]))
            pl.w8(p, EV.P_EVENT_LUCK_PICK, rng.choice([0, 0, 1]))
            pl.w16(p, EV.P_EVENT_LUCK_COUNT, rng.choice([0, 3, 50, 700, 6000, 0x7FFF, 0xFFF0, rng.randrange(0, 20000)]))
        if all(pl.u8(p, EV.P_ELIM) for p in range(n)):
            pl.w8(0, EV.P_ELIM, 0)
        # colonies on random distinct planets
        nc = g.num_colonies
        for i in range(pn.count):
            pn.w16(i, EV.PL_COLONY, 0xFFFF)
        planets = rng.sample(range(pn.count), nc)
        for c in range(nc):
            p = planets[c]
            co.w16(c, EV.COL_PLANET, p)
            pn.w16(p, EV.PL_COLONY, c)
            co.w8(c, EV.COL_OWNER, rng.randrange(n))
            co.w8(c, EV.COL_DEAD, rng.choice([0, 0, 0, 0, 1]))
            co.w8(c, EV.COL_FLAG13F, rng.choice([0, 0, 0, 1]))
            co.w8(c, EV.COL_POP, rng.choice([0, 3, 10, 20, rng.randrange(256)]))
            co.w16(c, EV.COL_RESEARCH, rng.choice([0, 1, 5, 30, 200, 0x7FFF, 0x8000, 0xFFF0, rng.randrange(0, 300)]))
            for b in range(0x31):
                co.w8(c, EV.COL_BUILDINGS + b, rng.choice([0, 0, 1, 1, 2, rng.randrange(256)]))
        for p in range(pn.count):
            pn.w8(p, EV.PL_TYPE, rng.choice([0, 1, 2, 3, 5, 7, 8, 9]))
            pn.w8(p, EV.PL_RICH, rng.choice([0, 1, 2, 3, 4, 4]))
            pn.w8(p, EV.PL_FOOD, rng.randrange(256))
        for s in range(nstars):
            pls = [sr.i16(s, EV.STAR_ORBIT + 2 * k) for k in range(5)]
            owners = [co.i8(pn.i16(x, EV.PL_COLONY), 0) for x in pls if x != -1 and pn.i16(x, EV.PL_COLONY) != -1]
            sr.w8(s, EV.STAR_OWNER, rng.choice(owners) if owners and rng.random() < 0.7 else rng.choice([0xFF, rng.randrange(n)]))
            sr.w8(s, EV.STAR_MASK, rng.choice([0, 1, 2, 4, 8, 16, 32, 64, 128, 3, 5, 0x11, 0xFF, rng.randrange(256)]))
        sc = {pn.u8(planets[c], EV.PL_STAR) for c in range(nc)}
        for i in range(g.num_ships):
            sh.w8(i, EV.SH_OWNER, rng.randrange(n))
            sh.w8(i, EV.SH_MODE, rng.choice([0, 0, 1, 2, 3]))
            sh.w16(i, EV.SH_STAR, rng.choice(list(sc) + [rng.randrange(nstars)]))
            sh.w8(i, EV.SH_COUNT, rng.choice([0, 1, 4, 20, rng.randrange(256)]))
            sh.w16(i, EV.SH_LEADER, rng.choice([0xFFFF, rng.randrange(67)]))
        for i in range(67):
            g.leaders.w8(i, 0x3A, rng.choice([0xFF, rng.randrange(n)]))
            g.leaders.w8(i, 0x39, rng.choice([0, 1, 5, 0xFF]))
        self._slots(rng, w, kinds)
        w.g.events.w16(30, 5, rng.choice([0, 1, 2, 3, 0, 1, 2, 0x103]))
        w.rng = Moo2Rng(rng.getrandbits(32))
        return w

    def _slots(self, rng, w: EV.Ev, kinds: bool) -> None:
        """Fills the event records with random running events."""
        g = w.g
        nc, ns, nsh = g.num_colonies, w.num_stars, g.num_ships
        ev = g.events
        w.reserved = next(p for p in range(g.num_players) if g.players.u8(p, EV.P_ELIM) == 0)
        for k in range(EV.KINDS):
            st = rng.choice([0, 0, 1, 2, 2, 2, 3, 4, 5, 6])
            ev.w8(k, 1, st)
            ev.w8(k, 0, rng.choice([0xFF] + list(range(g.num_players)) * 2))
            ev.w8(k, 2, rng.choice([0xFF, 0, 1, 3, 4, 5, 6, 10, 20, 21, 22, rng.randrange(256)]))
            if k in (2, 7, 16, 17):
                t = rng.randrange(nc)
            elif k in (1, 10, 11, 12):
                t = rng.randrange(g.planets.count)
            elif k in (14, 24, 25) or 19 <= k <= 23 or k == 15:
                t = rng.randrange(ns)
            elif k == 8:
                t = rng.randrange(nsh)
            elif k in (4, 5):
                t = rng.randrange(g.num_players)
            elif k == 6:
                t = rng.choice([100, 300, 1000, -50])
            elif k == 0:
                t = rng.randrange(1, 80)
            else:
                t = rng.choice([-1, 5, rng.randrange(nc)])
            ev.w16(k, 3, t)
            a = rng.choice([-1, 0, 1, 5, 30, 100, 300, rng.randrange(-5, 500)])
            b = rng.choice([a, a, 0, -1, 100, 400])
            if k == 0:
                a = rng.choice([0, 0, rng.randrange(1, 80)])
            if k == 8:
                a = -1
            ev.w16(k, 5, a)
            ev.w16(k, 7, b)
            if k in (2, 7, 16, 17, 14, 24, 25, 0x13, 0x14, 0x15, 0x16, 0x17) and rng.random() < 0.3:
                ev.w8(k, 1, rng.choice([2, 4, 6]))
            if k == 14 and ev.i16(k, 7) <= 0:
                ev.w16(k, 7, rng.choice([1, 40, 100]))
            if ev.u8(k, 1) in (1, 2, 4, 6) and ev.u8(k, 0) == 0xFF:
                ev.w8(k, 0, rng.randrange(g.num_players))
            if ev.u8(k, 0) == w.reserved:
                ev.w8(k, 0, 0xFF if ev.u8(k, 1) not in (1, 2, 4, 6) else (w.reserved + 1) % g.num_players)

    # --- running ----------------------------------------------------------------------------------------------------
    def poke(self, w: EV.Ev) -> None:
        o, st, g = self.o, self.st, w.g
        for name, tab in (("colony", g.colonies), ("planet", g.planets), ("star", g.stars), ("leader", g.leaders),
                          ("player", g.players), ("ship", g.ships)):
            st.write_table(name, bytes(tab.data))
        o.write(SLOTS, bytes(g.events.data))
        o.w32(G_STARDATE, w.stardate)
        o.w8(G_DIFF, w.difficulty)
        o.w8(G_OPT_EVENTS, w.opt_events)
        o.w8(G_OPT_INV, w.opt_invaders)
        o.w16(G_MODE, w.mode)
        o.w32(G_LAST, w.last_event & 0xFFFFFFFF)
        o.w16(G_DELAY, w.delay)
        o.w16(0x19199A, w.num_stars)
        o.w32(RNG, w.rng.state)
        self.hooks = w.hooks
        self.log.clear()

    def compare(self, w: EV.Ev, tag: str, res=None, want=None, extra=()) -> list[str]:
        """Differences of all tables and the result."""
        o, st, g = self.o, self.st, w.g
        errs = []
        if res is not None and res != want:
            errs.append(f"{tag}: result orig {res} model {want}")
        for name, tab in (("colony", g.colonies), ("planet", g.planets), ("star", g.stars), ("leader", g.leaders),
                          ("player", g.players), ("ship", g.ships)):
            a, b = st.read_table(name), bytes(tab.data)
            if a != b:
                i = next(i for i in range(len(a)) if a[i] != b[i])
                errs.append(f"{tag}: {name} differs at byte {i} (record {i // tab.size} +{i % tab.size:#x}) "
                            f"orig {a[i]} model {b[i]}")
        a = o.read(SLOTS, EV.KINDS * 9)
        if a != bytes(g.events.data):
            i = next(i for i in range(len(a)) if a[i] != g.events.data[i])
            errs.append(f"{tag}: event slot {i // 9} +{i % 9} orig {a[i]} model {g.events.data[i]}"
                        f" (orig slot {a[i // 9 * 9:i // 9 * 9 + 9].hex()} model {bytes(g.events.data[i // 9 * 9:i // 9 * 9 + 9]).hex()})")
        for nm, addr, size, val in (("last_event", G_LAST, 4, w.last_event & 0xFFFFFFFF), ("delay", G_DELAY, 2, w.delay)):
            got = int.from_bytes(o.read(addr, size), "little")
            if got != val:
                errs.append(f"{tag}: {nm} orig {got} model {val}")
        if o.r32(RNG) != w.rng.state:
            errs.append(f"{tag}: rng orig {o.r32(RNG):#x} model {w.rng.state:#x}")
        if self.log != w.effects:
            errs.append(f"{tag}: calls orig {self.log} model {w.effects}")
        return errs

    def run(self, name: str, fn, call, rng, n: int) -> None:
        """Runs n random cases of one routine."""
        errs_total = 0
        for i in range(n):
            w = self.world(rng)
            case = call(w, rng)
            if case is None:
                continue
            self.poke(w)
            self.rnd_log.clear()
            if self.trace_rnd:
                w.rng = LogRng(w.rng.state, self.model_rnd)
                self.model_rnd.clear()
            try:
                res = self.o.call(A[case["addr"]] if isinstance(case["addr"], str) else case["addr"],
                                  eax=case.get("eax", 0), edx=case.get("edx", 0), ebx=case.get("ebx", 0),
                                  ecx=case.get("ecx", 0))
            except OracleError as e:
                self.bad.append(f"{name} case {i}: oracle error {e}")
                continue
            want = fn(w, case)
            for key, v in w.stats.items():
                self.cover[(name,) + key] = self.cover.get((name,) + key, 0) + v
            got = case["conv"](res) if "conv" in case else None
            errs = self.compare(w, f"{name} case {i}", got, want if got is not None else None)
            if errs and self.verbose:
                errs.append(f"  rnd orig {self.rnd_log} model {self.model_rnd}")
                errs.append(f"  pops {[(w.g.players.u16(p, EV.P_POP), w.g.players.u8(p, EV.P_ELIM), EV.player_has_bad_event(w, p)) for p in range(w.g.num_players)]} slots {[(k, w.st(k), w.subj(k)) for k in range(36) if w.st(k) not in (0, 3)]}")
                errs.append(f"  trace {w.trace} event_luck-picks {[(p, w.g.players.u8(p, EV.P_EVENT_LUCK_PICK), w.g.players.u16(p, EV.P_EVENT_LUCK_COUNT)) for p in range(w.g.num_players)]} stardate {w.stardate - 35000} diff {w.difficulty} opt {w.opt_events} {w.opt_invaders}")
            self.counts[name] = self.counts.get(name, 0) + 1
            if errs:
                errs_total += 1
                self.bad.extend(errs if self.verbose else errs[:3])
        if errs_total:
            self.bad.append(f"{name}: {errs_total} of {self.counts.get(name, 0)} cases differ")


def s16c(r):
    return s16(r.eax & 0xFFFF)


def checks(c: Check, ctl: bool) -> dict:
    """name -> (model function(w, case), case builder(w, rng) -> dict or None)."""
    def plr(w, rng):
        return rng.randrange(w.g.num_players)

    def col(w, rng):
        return rng.randrange(w.g.num_colonies)

    def star(w, rng):
        return rng.randrange(w.num_stars)

    def case(addr, conv=s16c, **kw):
        return dict(addr=addr, conv=conv, **kw)

    nonelim = lambda w: [p for p in range(w.g.num_players) if w.g.players.u8(p, EV.P_ELIM) == 0]
    R = {}
    R["event_luck_tick"] = (lambda w, k: EV.event_luck_tick(w), lambda w, r: case("event_luck_tick", conv=lambda x: None))
    R["event_luck_roll"] = (lambda w, k: EV.event_luck_roll(w), lambda w, r: case("event_luck_roll"))
    R["bad_event"] = (lambda w, k: int(EV.player_has_bad_event(w, k["eax"])),
                      lambda w, r: case("bad_event", eax=plr(w, r)))
    R["slot9"] = (lambda w, k: int(EV.slot9_running(w)), lambda w, r: case("slot9"))

    def victim_case(w, r):
        good = r.choice([0, 1])
        ne = nonelim(w)
        if good == 0:
            if not [p for p in ne if not EV.player_has_bad_event(w, p)]:
                return None
        return case("victim", eax=good)
    R["victim"] = (lambda w, k: EV.pick_victim(w, k["eax"]), victim_case)
    R["colony_event"] = (lambda w, k: EV.colony_event(w, k["eax"]), lambda w, r: case("colony_event", eax=col(w, r)))
    R["star_event"] = (lambda w, k: EV.star_event(w, k["eax"]), lambda w, r: case("star_event", eax=star(w, r)))
    R["clear_colony"] = (lambda w, k: EV.clear_events_of_colony(w, k["eax"]),
                         lambda w, r: case("clear_colony", eax=col(w, r), conv=lambda x: None))
    for nm, fn in (("colony_any", lambda w, p: EV.pick_colony(w, p, False)), ("colony_free", lambda w, p: EV.pick_colony(w, p, True)),
                   ("habitable", EV.pick_colony_habitable), ("not_barren", EV.pick_colony_not_barren),
                   ("rich", EV.pick_colony_rich), ("poor", EV.pick_colony_poor), ("contact", EV.pick_contact),
                   ("star_owned", EV.pick_star_owned), ("ship", EV.pick_ship), ("leader", EV.pick_leader)):
        R[nm] = ((lambda f: lambda w, k: f(w, k["eax"]))(fn), (lambda a: lambda w, r: case(a, eax=plr(w, r)))(nm))
    R["star_col"] = (lambda w, k: EV.pick_star_colonized(w), lambda w, r: case("star_col"))
    R["orbit"] = (lambda w, k: EV.ships_in_orbit(w, k["eax"]), lambda w, r: case("orbit", eax=star(w, r), conv=lambda x: x.eax & 0xFFFF))
    R["research"] = (lambda w, k: EV.colony_research(w, k["eax"]), lambda w, r: case("research", eax=col(w, r), conv=lambda x: x.eax & 0xFFFF))
    R["pirate"] = (lambda w, k: EV.pirate_strength(w, k["eax"]), lambda w, r: case("pirate", eax=star(w, r)))
    R["tally"] = (lambda w, k: EV.domination_tally(w), lambda w, r: case("tally", conv=lambda x: None))
    R["reset"] = (lambda w, k: EV.reset_slots(w), lambda w, r: case("reset", conv=lambda x: None))
    R["periodic"] = (lambda w, k: EV.periodic_reset(w), lambda w, r: case("periodic", conv=lambda x: None))
    R["monster"] = (lambda w, k: EV.monster_event(w, k["eax"], s16(k["edx"]), s16(k["ebx"])),
                    lambda w, r: case("monster", eax=r.randrange(10, 15), edx=r.choice([0xFFFFFFFF, r.randrange(w.num_stars)]),
                                      ebx=r.choice([0xFFFFFFFF, r.randrange(w.g.num_players)]), conv=lambda x: None))
    def determine_case(w, r):
        """Mostly free slots, a long time since the last event, so that most cases start an event."""
        if r.random() < 0.8:
            w.last_event = w.stardate - r.choice([1100, 2000, 5000])
            w.opt_events = 1
            w.delay = 5
        for k in range(EV.KINDS):
            if k not in (30, 31) and r.random() < 0.75:
                w.g.events.w8(k, 1, 0)
        if r.random() < 0.15:
            p = r.randrange(w.g.num_players)
            w.g.players.w8(p, EV.P_EVENT_LUCK_PICK, 1)
            w.g.players.w16(p, EV.P_EVENT_LUCK_COUNT, 30000)
        w.stardate = 35000 + r.choice([60, 99, 120, 160, 210, 260, 310, 500, 1000])
        w.last_event = min(w.last_event, w.stardate - 1100) if r.random() < 0.8 else w.last_event
        return case("determine", conv=lambda x: None)
    R["determine"] = (lambda w, k: EV.determine_event(w), determine_case)
    R["turn"] = (lambda w, k: EV.turn_effects(w), lambda w, r: case("turn", conv=lambda x: None))
    return R


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("save", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", type=int, default=300)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true")
    ap.add_argument("--verbose", action="store_true")
    a = ap.parse_args()
    if a.control:
        EV.PLANET_FOOD = (0, 0, 0, 1, 1, 2, 2, 1, 3, 3)    # rule values changed on purpose: type change, good kinds
        EV.GOOD = EV.GOOD[:12] + (0,) + EV.GOOD[13:]
    Check.trace_rnd = False
    chk = Check(a.exe, a.save.read_bytes(), a.control)
    chk.verbose = a.verbose
    Check.trace_rnd = False
    rng = random.Random(a.seed)
    R = checks(chk, a.control)
    only = [x for x in a.only.split(",") if x]
    for name, (fn, call) in R.items():
        if only and name not in only:
            continue
        chk.run(name, fn, call, rng, a.n)
    for k, v in chk.counts.items():
        print(f"{k}: {v} cases")
    for nm in ("turn", "determine"):
        row = {k[1:]: v for k, v in sorted(chk.cover.items()) if k[0] == nm}
        if row:
            print(nm, "coverage (what, kind): count ->", row)
    for b in chk.bad[:40]:
        print("MISMATCH", b)
    print("MISMATCHES:", len(chk.bad))
    return 1 if chk.bad else 0


if __name__ == "__main__":
    sys.exit(main())
