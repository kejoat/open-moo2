# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the AI's design routines: original/tools/ship_design_ai.py against the original (issue #131).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ship_design_ai.py [--exe PATH] [-n 1000]
                                                           [--seed 1] [--only NAME[,NAME]] [--control]

Per case a random world is poked into the emulator (eight player records with random technology states and flags, the
rival's bytes, the difficulty global), one routine runs and the whole design record, the weapon slot counter, the
return value and the random state are compared with the model. The routines that only fetch a name from the game's text
archives are replaced by empty stubs (names are not modelled). `--control` changes constants of the model on purpose;
the check must then fail. Exit code 0 = no mismatch.
"""
from __future__ import annotations

import argparse
import random
import sys
import types
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
import ai_planner as AP  # noqa: E402
import check_ship_design as C  # noqa: E402
import ship_design as S  # noqa: E402
import ship_design_ai as A  # noqa: E402
from diplomacy import s16  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import OracleError  # noqa: E402

G_DIFFICULTY, G_NO_DESIGN = 0x191CB0, 0x1918F0
WISH_ADDR = ((0x179128, 5), (0x17913C, 5), (0x179150, 3), (0x17915C, 4), (0x17916C, 8), (0x17918C, 3), (0x179198, 3),
             (0x1791A4, 7), (0x1791C0, 2), (0x1791C8, 5), (0x17920C, 19), (0x179258, 19))
AD = dict(tier=0x5F8D1, wishes=0x5FE14, theme=0x600BF, fighters=0x601AC, bombchoice=0x608AF, bombs=0x60A5D, mchoice=0x60362,
          missiles=0x60779, beamchoice=0x60B59, beams=0x6147F, fav=0x56A78, design=0x616A5, doom=0x56460)
REC = 0x63


def post_world(rng: random.Random, t: bytearray) -> None:
    """Extra bytes the AI routines read (rival flags, themes, accuracy bytes)."""
    zero = rng.randrange(8)
    for p in range(8):
        b = p * S.PLAYER_REC
        if p == zero:
            t[b + S.P_EMPIRE_FLAG] = 0
        t[b + A.P_THEME2] = rng.choice([0, 1, 2, 3, 4, 5, 6, 100, 7, rng.randrange(256)])
        t[b + A.P_ACC1] = rng.choice([0, 1, 5, 0xF0, rng.randrange(256)])
        t[b + A.P_ACC2] = rng.choice([0, 10, 0xF0, rng.randrange(256)])
        t[b + A.P_SPECIAL_BLOCK] = rng.choice([0, 0, 1])
        t[b + 0x205] = rng.choice([0, 1, 2, 3, 100])


class AICheck(C.Check):
    """The design check extended for the AI's design routine."""
    def __init__(self, exe: Path, control: bool) -> None:
        super().__init__(exe, False)
        o = self.o
        o.replace(0x6C897, lambda oo, r: 0)                     # name from the text archives
        o.replace(0x1399FF, lambda oo, r: oo.write(r["eax"], oo.read(r["edx"], r["ebx"])))   # memmove (segment loads)
        o.replace(0x58F1E, lambda oo, r: (oo.w8(r["edx"], 0), 0)[1])     # leader text: empty
        self.design = o.alloc(0x200)
        self.ctr = o.alloc(16)
        self.out = o.alloc(64)
        self.ammo = o.alloc(16)
        self.control = control
        if control:
            A.ROUND_SHARE = 49
            A.BOMB_CUTOFF_ADD = 1
            A.REFIT_SAFE_TURNS = 2
            A.PREVIEW_FLAGS = 14
            A.REFIT_POP_MIN = 7

    def world_case(self, rng: random.Random):
        """Random players and settings."""
        t = C.rand_players(rng)
        post_world(rng, t)
        cur = rng.randrange(8)
        flag = rng.choice([0, 1])
        w = self.world(t, cur, flag)
        w.stardate = 35000 + rng.randrange(3000)
        self.poke(t, cur, flag)
        o = self.o
        o.w32(C.G_STARDATE, w.stardate)
        o.w32(C.G_TEMPLATE, self.tbuf)
        diff = rng.choice([0, 1, 2, 3, 4])
        o.w8(G_DIFFICULTY, diff)
        o.w8(C.G_TACTICAL_OFF, 0)
        return t, cur, flag, w, diff

    def rand_record(self, rng: random.Random, w: S.World, p: int) -> bytearray:
        """A random design record."""
        d = C.rand_design(rng, w)
        d += bytes(0x100 - len(d))
        d[0x10] = rng.randrange(6)
        d[0x12] = rng.choice([0, 0, 1, 3])
        # a part filled slot list: counter chosen below
        return d

    def run_case(self, rng: random.Random, only: set | None) -> None:
        """One random case through the AI routines."""
        o = self.o
        t, cur, flag, w, diff = self.world_case(rng)
        p = rng.randrange(8)
        p = rng.choice([p, cur])
        w.cur = cur

        def want(n):
            return only is None or n in only

        self.o.w32(C.RNG_STATE, 0)
        state = rng.getrandbits(32)

        def run(name, call, model, cmp_ret=True, mask=0xFFFFFFFF):
            """call() runs the original, model(rng) the Python model; both must agree on result, record and counter."""
            d0 = self.rand_record(rng, w, p)
            ctr0 = rng.choice([0, 0, 1, 2, 5, 7, 8, 9])
            o.write(self.design, bytes(d0))
            o.w16(self.ctr, ctr0)
            o.w32(C.RNG_STATE, state)
            try:
                got = call()
            except OracleError as e:
                self.bad.append((name, "oracle error", str(e), 0))
                return
            gd = o.read(self.design, 0x100)
            gc = s16(o.r16(self.ctr))
            gr = o.r32(C.RNG_STATE)
            md = bytearray(d0)
            mc = [ctr0]
            rg = Moo2Rng(state)
            mret = model(md, mc, rg)
            ok = gd == bytes(md) and gc == mc[0] and gr == rg.state and (not cmp_ret or (got & mask) == (mret & mask))
            first = [(hex(i), gd[i], md[i]) for i in range(0x100) if gd[i] != md[i]][:6]
            self.note(name, ok, (p, cur, diff, bytes(d0[:0x63]).hex(), ctr0), (got, gc, hex(gr), first), (mret, mc[0], hex(rg.state)))

        budget = rng.choice([0, 1, 5, 20, 100, 400, 1000, 3000, -5, rng.randrange(-100, 5000)])
        if want("tier"):
            k = rng.choice([0x12, 0x15, 0x1A, 0x21, 0xA, 0x1C, rng.randrange(42)])
            r = o.call(AD["tier"], eax=p, edx=k).eax & 0xFFFF
            self.note("tier", r == A.tier_known(w, p, k), (p, k), r, A.tier_known(w, p, k))
        if want("wishes"):
            li = rng.randrange(12)
            addr, n = WISH_ADDR[li]
            ents = A.wish_list(w, li)
            run("wishes", lambda: o.call(AD["wishes"], eax=addr, edx=n, ebx=p, ecx=self.design, stack=(budget & 0xFFFFFFFF, self.ctr)).eax,
                lambda d, c, rg: A.add_wishes(w, p, d, c, ents, budget))
        if want("devices"):
            ents = [tuple(r) for r in w.r["design.ai_devices"]]
            run("devices", lambda: o.call(AD["wishes"], eax=0x1791DC, edx=12, ebx=p, ecx=self.design, stack=(budget & 0xFFFFFFFF, self.ctr)).eax,
                lambda d, c, rg: A.add_wishes(w, p, d, c, ents, budget))
        if want("theme"):
            run("theme", lambda: o.call(AD["theme"], eax=p, edx=self.design, ebx=budget & 0xFFFFFFFF, ecx=self.ctr).eax,
                lambda d, c, rg: A.add_theme_specials(w, p, d, c, budget))
        if want("fighters"):
            run("fighters", lambda: o.call(AD["fighters"], eax=p, edx=self.design, ebx=self.ctr, ecx=budget & 0xFFFFFFFF).eax,
                lambda d, c, rg: A.add_fighters(w, p, d, c, budget))
        if want("bombchoice"):
            o.w16(self.out, 0x7777)
            o.call(AD["bombchoice"], eax=p, edx=self.out)
            got = s16(o.r16(self.out))
            self.note("bombchoice", got == A.bomb_choice(w, p), p, got, A.bomb_choice(w, p))
        if want("bombs"):
            run("bombs", lambda: o.call(AD["bombs"], eax=p, edx=self.design, ebx=self.ctr, ecx=budget & 0xFFFFFFFF).eax,
                lambda d, c, rg: A.add_bombs(w, p, d, c, budget))
        if want("mchoice"):
            hull = rng.randrange(6)
            ammo = rng.choice([2, 5, 10, 15, 20])
            o.w16(self.out, 0x1111)
            o.w16(self.out + 2, 0x2222)
            o.w16(self.ammo, ammo)
            o.call(AD["mchoice"], eax=p, edx=self.out, ebx=self.out + 2, ecx=hull, stack=(budget & 0xFFFFFFFF, self.ammo))
            got = (s16(o.r16(self.out)), o.r16(self.out + 2), s16(o.r16(self.ammo)))
            am = [ammo]
            wid, m = A.missile_choice(w, p, hull, budget, am, diff)
            want_ = (wid, m, am[0])
            # on an empty list the original leaves its outputs: the id word becomes 0, the mods word is untouched
            if wid == 0 and got[0] == 0 and want_[1] == 0:
                got = (0, 0, got[2])
            self.note("mchoice", got == want_ or (wid == 0 and got[0] == 0 and got[2] == am[0]), (p, hull, ammo, budget, diff), got, want_)
        if want("missiles"):
            ammo = rng.choice([2, 5, 10])
            run("missiles", lambda: o.call(AD["missiles"], eax=p, edx=self.design, ebx=self.ctr, ecx=budget & 0xFFFFFFFF, stack=(ammo,)).eax,
                lambda d, c, rg: A.add_missiles(w, p, d, c, budget, ammo, diff))
        if want("fav"):
            r = s16(o.call(AD["fav"], eax=p).eax)
            self.note("fav", r == A.beam_favourite(w, p), p, r, A.beam_favourite(w, p))
        if want("beamchoice"):
            hull = rng.randrange(6)
            for k in range(9):
                o.w16(self.out + 2 * k, 0)
            o.w32(C.RNG_STATE, state)
            o.call(AD["beamchoice"], eax=p, edx=hull, ebx=self.out + 0, ecx=self.out + 6,
                   stack=(self.out + 12, self.out + 2, self.out + 8, self.out + 14, self.out + 4, self.out + 10, self.out + 16))
            got = [o.r16(self.out + 2 * k) for k in range(9)]
            rg = Moo2Rng(state)
            ids, mods, arcs = A.beam_choice(w, rg, p, hull, diff)
            want_ = list(ids) + list(mods) + list(arcs)
            ok = got == want_ and o.r32(C.RNG_STATE) == rg.state
            self.note("beamchoice", ok, (p, hull, diff), (got, hex(o.r32(C.RNG_STATE))), (want_, hex(rg.state)))
        if want("beams"):
            code = rng.randrange(3)
            run("beams", lambda: o.call(AD["beams"], eax=p, edx=self.design, ebx=self.ctr, ecx=budget & 0xFFFFFFFF, stack=(code,)).eax,
                lambda d, c, rg: A.add_beams(w, rg, p, d, c, budget, code, diff), mask=0xFFFF)   # upper half: stack leftovers
        if want("modbit"):
            arr = self.out + 0x20
            ids = [rng.randrange(0, 46) for _ in range(8)]
            for k in range(8):
                o.w16(arr + 6 * k, ids[k])
            o.w32(0x18A694, arr)
            sel = rng.choice([-1, 0, 1, 3, 7])
            o.w16(0x193972, sel & 0xFFFF)
            bit = rng.randrange(0, 16)
            r = o.call(0x6678C, eax=bit).eax & 0xFF
            m = int(A.mod_bit_allowed(w, None if sel < 0 else ids[sel], bit))
            self.note("modbit", r == m, (sel, ids, bit), r, m)
        if want("preview"):
            self.preview_case(rng, t, cur, flag, w)
        if want("cheat"):
            self.cheat_case(rng, t, cur, flag, w, p, diff)
        if want("refit"):
            self.refit_case(rng, t, cur, flag, w)
        if want("airefresh"):
            self.refresh_case(rng, t, cur, flag, w, p, diff)
        if want("design"):
            hull = rng.randrange(6)
            g = rng.choice([0, 0, 0, -1000, 5])
            o.w16(G_NO_DESIGN, g & 0xFFFF)
            o.w32(C.G_TEMPLATE, self.tbuf)
            d0 = bytearray(rng.randrange(256) for _ in range(0x100))
            o.write(self.design, bytes(d0))
            o.w32(C.RNG_STATE, state)
            try:
                o.call(AD["design"], eax=p, edx=self.design, ebx=hull)
            except OracleError as e:
                self.bad.append(("design", "oracle error", str(e), 0))
                return
            gd = o.read(self.design, 0x100)
            rg = Moo2Rng(state)
            md = bytearray(d0)
            A.ai_design_ship(w, rg, p, md, hull, g, diff, self.hull_names)
            first = [(hex(i), gd[i], md[i]) for i in range(0x100) if gd[i] != md[i]][:8]
            self.note("design", gd == bytes(md) and o.r32(C.RNG_STATE) == rg.state, (p, hull, g, diff, hex(state)),
                      (first, hex(o.r32(C.RNG_STATE))), hex(rg.state))
        if want("doom"):
            # the top hull class loader of the planner (0x56460) against ai_planner.top_class_design_loader
            gl = rng.choice([0, 0, 0, -1000, 5])
            o.w16(G_NO_DESIGN, gl & 0xFFFF)
            o.w32(C.G_TEMPLATE, self.tbuf)
            d0 = bytearray(rng.randrange(256) for _ in range(0x100))
            o.write(self.design, bytes(d0))
            o.w32(C.RNG_STATE, state)
            try:
                o.call(AD["doom"], eax=p, edx=self.design)
            except OracleError as e:
                self.bad.append(("doom", "oracle error", str(e), 0))
                return
            gd = o.read(self.design, 0x100)
            rg = Moo2Rng(state)
            md = bytearray(d0)
            shim = types.SimpleNamespace(players=types.SimpleNamespace(data=bytearray(w.p)), rng=rg, num_players=8)
            ctx = AP.DesignContext(self.rules, self.hull_names, diff, gl, cur, w.speed_flag, w.stardate)
            AP.top_class_design_loader(shim, ctx)(p, md)
            first = [(hex(i), gd[i], md[i]) for i in range(0x100) if gd[i] != md[i]][:8]
            self.note("doom", gd == bytes(md) and o.r32(C.RNG_STATE) == rg.state, (p, gl, diff, hex(state)),
                      (first, hex(o.r32(C.RNG_STATE))), hex(rg.state))


def _refit_case(self, rng, t, cur, flag, w) -> None:
    """The routine behind the build list's REFIT button: the ship takes the design of slot 5 and gets its refit price."""
    o = self.o
    owner = rng.randrange(8)
    idx = rng.randrange(self.nships)
    colonies = o.alloc(0x169 * 4)
    o.w32(0x18AB18, colonies)
    o.write(colonies + 0x169 * 2, bytes([owner]))
    o.w32(0x1977A8, 2)
    o.w16(0x195EA8, idx)
    o.replace(0xB1715, lambda oo, r: 1)
    ships = bytearray(rng.randrange(256) for _ in range(self.nships * S.SHIP_REC))
    old = rng.choice([0, 5, 40, 300, 3000, rng.randrange(65536)])
    ships[idx * S.SHIP_REC + 0x5E:idx * S.SHIP_REC + 0x60] = old.to_bytes(2, "little")
    o.write(self.ships, bytes(ships))
    w2 = self.world(t, cur, flag)
    slot5 = bytes(w2.p[S.slot_off(owner, 5):S.slot_off(owner, 5) + S.DESIGN_REC])
    self.poke(t, cur, flag)
    o.w32(C.G_TEMPLATE, self.tbuf)
    try:
        o.run(0xB2190, 0xB2303)
    except OracleError as e:
        self.bad.append(("refit", "oracle error", str(e), 0))
        return
    got = o.read(self.ships + idx * S.SHIP_REC, S.SHIP_REC)
    want = bytearray(ships[idx * S.SHIP_REC:(idx + 1) * S.SHIP_REC])
    want[:S.DESIGN_REC] = slot5
    want[0x64] = 4
    cost, _ = S.cost_of_design(w2, owner, slot5)
    want[0x5E:0x60] = A.refit_price(w2, slot5[0x10], cost, old).to_bytes(2, "little")
    self.note("refit", got == bytes(want), (owner, old, slot5[0x10]), [(hex(i), got[i], want[i]) for i in range(S.SHIP_REC) if got[i] != want[i]][:6], 0)


AICheck.refit_case = _refit_case


def _refresh_case(self, rng, t, cur, flag, w, p, diff) -> None:
    """0x57112 for an AI empire with Tactical Combat on: ships in production, then five new designs."""
    o = self.o
    t0, t = t, bytearray(t)
    t[p * S.PLAYER_REC + S.P_CONTROL] = rng.choice([0, 1, 2, 7])
    t[p * S.PLAYER_REC + S.P_EMPIRE_FLAG] = rng.choice([0, 0, 1])
    self.poke(t, cur, flag)
    o.w8(C.G_TACTICAL_OFF, 0)
    g = rng.choice([0, 0, -1000, 5])
    o.w16(G_NO_DESIGN, g & 0xFFFF)
    ships = bytearray(rng.randrange(256) for _ in range(self.nships * S.SHIP_REC))
    for i in range(self.nships):
        ships[i * S.SHIP_REC + S.S_OWNER] = rng.choice([p, p, rng.randrange(8)])
        ships[i * S.SHIP_REC + 0x64] = rng.choice([4, 6, 6, 0, 1])
        ships[i * S.SHIP_REC + S.D_HULL] = rng.randrange(6)
        ships[i * S.SHIP_REC + S.D_DRIVE] = rng.randrange(7)
    o.write(self.ships, bytes(ships))
    state = rng.getrandbits(32)
    o.w32(C.RNG_STATE, state)
    w2 = self.world(t, cur, flag)
    w2.stardate = o.r32(C.G_STARDATE)
    try:
        o.call(0x57112, eax=p)
    except OracleError as e:
        self.bad.append(("airefresh", "oracle error", str(e), 0))
        return
    rg = Moo2Rng(state)
    A.refresh_ai_designs(w2, rg, p, ships, self.nships, self.hull_names, diff, g)
    got = o.read(self.player, C.SIZE)
    gs = o.read(self.ships, self.nships * S.SHIP_REC)
    ok = got == bytes(w2.p) and gs == bytes(ships) and o.r32(C.RNG_STATE) == rg.state
    self.note("airefresh", ok, (p, g, diff, t[p * S.PLAYER_REC + S.P_CONTROL]),
              ([(hex(i), got[i], w2.p[i]) for i in range(C.SIZE) if got[i] != w2.p[i]][:6], hex(o.r32(C.RNG_STATE))), hex(rg.state))
    self.poke(t0, cur, flag)                 # the later checks of the case run on the unchanged world


AICheck.refresh_case = _refresh_case


def _preview_case(self, rng, t, cur, flag, w) -> None:
    """0x66810 / 0x66870: the design screen's preview of the selected weapon with one more arc bit or modifier bit."""
    o = self.o
    arr = self.out + 0x20
    ids = [rng.randrange(0, 46) for _ in range(8)]
    for k in range(8):
        o.w16(arr + 6 * k, ids[k])
    o.w32(0x18A694, arr)
    sel = rng.choice([-1, 0, 1, 3, 7])
    o.w16(0x193972, sel & 0xFFFF)
    arc = rng.choice([0, 1, 2, 4, 8, 0x10, 0x11, 0x15, rng.randrange(0, 0x20), 0xFFFF])
    ammo = rng.choice([0, 2, 5, 10, 15, 20, 3, rng.randrange(0, 40)])
    mods = rng.choice([0, 2, 4, 0x4000, 8, 0x2002, 0x7FFF, rng.getrandbits(15), rng.getrandbits(16)])
    flags = [rng.choice([0, 1, 1, 2, 0xFFFF]) for _ in range(15)]
    o.w16(0x193976, arc)
    o.w16(0x193978, ammo)
    o.w16(0x193966, mods)
    for i in range(15):
        o.w16(0x1911B6 + 2 * i, flags[i])
    bit = rng.randrange(0, 16)
    wid = None if sel < 0 else ids[sel]
    r1 = s16(o.call(0x66810, eax=bit).eax & 0xFFFF)
    m1 = A.preview_arc_space(w, wid, bit, s16(ammo), s16(mods))
    r2 = s16(o.call(0x66870, eax=bit).eax & 0xFFFF)
    m2 = A.preview_mod_space(w, wid, bit, flags, s16(arc), s16(ammo))
    self.note("preview", r1 == s16(m1) and r2 == s16(m2), (sel, ids, bit, arc, ammo, mods, flags), (r1, r2), (m1, m2))


AICheck.preview_case = _preview_case


def _cheat_case(self, rng, t, cur, flag, w, p, diff) -> None:
    """0xd5e19: the late-game refit of one waiting ship of AI empire `p` (queue, ships, stars, en-route table, RNG)."""
    o = self.o
    nst = 6
    t = bytearray(t)
    t[p * S.PLAYER_REC + 0xA6:p * S.PLAYER_REC + 0xA8] = (rng.choice([1, 2, 8, 9, 10, 30, 400, 0x7FF0, rng.randrange(1, 32768)])
                                                          ).to_bytes(2, "little")
    for q in range(8):                                   # designs of every empire: random records
        for sl in range(6):
            dd = C.rand_design(rng, None)
            t[S.slot_off(q, sl):S.slot_off(q, sl) + S.DESIGN_REC] = dd
    self.poke(t, cur, flag)
    if not hasattr(self, "queue_base"):                  # allocated once (the emulator's heap is small)
        self.queue_base = o.alloc(8 * A.REFIT_QUEUE_BYTES)
        self.cstars, self.chuman, self.cstat = o.alloc(nst * 0x71), o.alloc(nst * 10), o.alloc(8 * 0x3A)
    queue_base, stars, human, stat = self.queue_base, self.cstars, self.chuman, self.cstat
    o.w32(0x1A21C4, queue_base)
    o.w32(0x18B06C, stars)
    o.w32(0x1A21D8, human)
    o.w32(0x1A2204, stat)
    o.w16(0x1A2234, p)
    o.w32(0x1A221C, self.player + p * S.PLAYER_REC)
    queue = bytearray(rng.randrange(256) for _ in range(8 * A.REFIT_QUEUE_BYTES))
    cnt = rng.choice([0, 1, 1, 2, 3, 5, 8, 12])
    queue[p * A.REFIT_QUEUE_BYTES:p * A.REFIT_QUEUE_BYTES + 2] = cnt.to_bytes(2, "little")
    for k in range(cnt):
        e = p * A.REFIT_QUEUE_BYTES + 2 + 6 * k
        queue[e:e + 2] = rng.randrange(self.nships).to_bytes(2, "little")
        queue[e + 2:e + 4] = rng.choice([0, 0, 1, 20, 100, 450, rng.randrange(65536)]).to_bytes(2, "little")
        queue[e + 4:e + 6] = rng.choice([0, 0, 0, 1, rng.randrange(65536)]).to_bytes(2, "little")
    o.write(queue_base, bytes(queue))
    sbuf = bytearray(rng.randrange(256) for _ in range(nst * 0x71))
    for s in range(nst):
        sbuf[s * 0x71 + 0x38] = rng.choice([0, 0, 1 << p, 1 << p, 1 << ((p + 1) % 8), 0xFF, rng.randrange(256)])
    o.write(stars, bytes(sbuf))
    hbuf = bytearray(nst * 10)
    for k in range(nst * 10):
        hbuf[k] = 1 if rng.random() < 0.2 else 0
    o.write(human, bytes(hbuf))
    sb = bytearray(8 * 0x3A)
    sb[p * 0x3A:p * 0x3A + 2] = rng.choice([0, 1, 2, 3, 40, 0xFFFF]).to_bytes(2, "little")
    o.write(stat, bytes(sb))
    ships = bytearray(rng.randrange(256) for _ in range(self.nships * S.SHIP_REC))
    for i in range(self.nships):
        b = i * S.SHIP_REC
        ships[b + S.D_HULL] = rng.choice([0, 1, 2, 3, 4, 5, 5, 6, 7])
        ships[b + 0x65:b + 0x67] = rng.randrange(nst).to_bytes(2, "little")
    o.write(self.ships, bytes(ships))
    old_sd = o.r32(C.G_STARDATE)
    sd = rng.choice([0x88DB, 0x88DC, 0x88DB + 5000, 100, 40000, 60000])
    o.w32(C.G_STARDATE, sd)
    o.w8(G_DIFFICULTY, diff)
    g = rng.choice([0, 0, -1000, 5])
    o.w16(G_NO_DESIGN, g & 0xFFFF)
    o.w32(C.G_TEMPLATE, self.tbuf)
    state = rng.getrandbits(32)
    o.w32(C.RNG_STATE, state)
    w2 = self.world(t, cur, flag)
    w2.stardate = sd
    try:
        o.call(0xD5E19)
    except OracleError as e:
        self.bad.append(("cheat", "oracle error", str(e), 0))
        return
    rg = Moo2Rng(state)
    mq = bytearray(queue[p * A.REFIT_QUEUE_BYTES:(p + 1) * A.REFIT_QUEUE_BYTES])
    mships = bytearray(ships)
    n = A.ai_ship_upgrade_cheat(w2, rg, p, mq, mships, bytearray(sbuf), hbuf, s16(int.from_bytes(sb[p * 0x3A:p * 0x3A + 2], "little")),
                                diff, sd, g, self.hull_names)
    o.w32(C.G_STARDATE, old_sd)                          # the later checks of the case use the world's stardate
    gq = o.read(queue_base, 8 * A.REFIT_QUEUE_BYTES)
    wq = bytearray(queue)
    wq[p * A.REFIT_QUEUE_BYTES:(p + 1) * A.REFIT_QUEUE_BYTES] = mq
    gs = o.read(self.ships, self.nships * S.SHIP_REC)
    ok = gq == bytes(wq) and gs == bytes(mships) and o.r32(C.RNG_STATE) == rg.state and o.read(self.player, C.SIZE) == bytes(w2.p)
    self.note("cheat" if n == 0 else "cheat+", ok, (p, diff, cnt, hex(sd), g),
              ([(hex(i), gs[i], mships[i]) for i in range(len(gs)) if gs[i] != mships[i]][:6],
               [(hex(i), gq[i], wq[i]) for i in range(len(gq)) if gq[i] != wq[i]][:6], hex(o.r32(C.RNG_STATE))), hex(rg.state))


AICheck.cheat_case = _cheat_case


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--exe", type=Path, default=C.default_exe())
    ap.add_argument("-n", "--count", type=int, default=800)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true", help="change constants of the model: the check must fail")
    a = ap.parse_args()
    only = set(a.only.split(",")) if a.only else None
    c = AICheck(a.exe, a.control)
    rng = random.Random(a.seed)
    for _ in range(a.count):
        c.run_case(rng, only)
    for name in sorted(c.counts):
        print(f"{name:12s} {c.counts[name]:6d} cases")
    print(f"mismatches: {len(c.bad)}")
    for e in c.bad[:12]:
        print("  ", e)
    if a.control:
        print("control run: failing is the expected result" if c.bad else "CONTROL DID NOT FAIL")
        return 0 if c.bad else 1
    return 1 if c.bad else 0


if __name__ == "__main__":
    sys.exit(main())
