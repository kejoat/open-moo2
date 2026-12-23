# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the ship design model: original/tools/ship_design.py against the original's routines (issue #131).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ship_design.py [--exe PATH] [-n 2000]
                                                           [--seed 1] [--only NAME[,NAME]] [--control]

Per case a random world is poked into the emulator (eight 0xEA9-byte player records with random technology / research
states, governments and design slots, the current player, the global flags), one routine runs, and the result, the
touched memory (template, design, player table) and the random state are compared with the model. The component
tables are read from the program itself on the original side and from data/rules/classic-1.31/design.rules on the model
side, so the rule file is checked too. `--control` changes rule values of the model on purpose; the check must then
fail. Exit code 0 = no mismatch.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
import ship_design as S  # noqa: E402
from diplomacy import s16  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

PLAYERS_PTR, G_COUNT, G_CUR, G_TEMPLATE, G_SPEED_FLAG = 0x18FF98, 0x191998, 0x19199C, 0x18A7A8, 0x1939B8
G_STARDATE, RNG_STATE = 0x18AFD8, 0x1B1E34
SHIPS_PTR, G_NSHIPS, G_TACTICAL_OFF, HULL_NAMES = 0x18FF9C, 0x191994, 0x191CB4, 0x17803A
BSPEC = ((0x56E04, (1,), False), (0x56E72, (2, 7), False), (0x56EF0, (3, 6), False), (0x56F6E, (4, 6), False),
         (0x56FEC, (5, 7), True))
G_WEAPONS_FLAG, G_SPECIALS_FLAG, G_SPACE_LEFT, G_COST_SHOWN = 0x191EED, 0x191EF3, 0x1939A4, 0x193998
ADDR = dict(legal=0x5FD8C, aiclass=0x5FA87, aiavail=0x5F968, aispec=0x5F9A0, aidev=0x5F9EA, refresh=0x572AB, ships_prod=0x57197, dstruct=0x582BF, hstruct=0x58330, ahits=0x58425, bspec=0x56E04, sweap=0x57675, autostrat=0x57871, updstrat=0x574A1, strship=0x5794B, initial=0x6A7C8, update=0x6EA48, mini=0x6D048, level=0x6E70A, cat=0x6F11C, cost_m=0x6B519, space_m=0x6E60E, wcost=0x6EC74, wspace=0x6EE8E,
            smods=0x6A636, rmods=0x6A406, govt=0x6E1A0, fuel=0x5709F, design=0x6B577)
SIZE = 8 * S.PLAYER_REC


def default_exe() -> Path:
    """The installed EXE of the own copy."""
    for base in HERE.parents:
        p = base / "original" / "install" / "1.31-en" / "ORION2.EXE"
        if p.is_file():
            return p
    return HERE.parents[1] / "install" / "1.31-en" / "ORION2.EXE"


def rand_players(rng: random.Random) -> bytearray:
    """Random players and designs."""
    t = bytearray(SIZE)
    for p in range(8):
        b = p * S.PLAYER_REC
        mode = rng.choice(["none", "some", "most", "all"])
        for i in range(212):
            t[b + S.P_TECH_STATE + i] = {"none": 0, "some": rng.choice([0, 0, 1, 3]), "most": rng.choice([3, 3, 3, 1, 0]),
                                         "all": 3}[mode] if rng.random() < 0.97 else rng.randrange(4)
        for i in range(83):
            t[b + S.P_FIELD_STATE + i] = rng.choice([0, 1, 2, 3, 3, 3]) if mode != "all" else 3
        t[b + S.P_FIELD_STATE + 0x4A] = rng.choice([0, 1, 2])      # field 0x4A is a self-loop that nothing completes
        for i in range(8):
            t[b + S.P_REPEAT + i] = rng.choice([0, 0, 1, 2, 5, 40, rng.randrange(256)])
        t[b + S.P_HULL_SPACE_TECH] = rng.choice([0, 1, 3, 3])
        t[b + S.P_GOVERNMENT] = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, rng.randrange(256)])
        t[b + S.P_CONTROL] = rng.choice([100, 100, 0, 1, 2])
        t[b + S.P_THEME] = rng.choice([0, 1, 2, 3, 100, 100, 5, rng.randrange(256)])
        t[b + S.P_OFFICER_FTL] = rng.choice([0, 1])
        t[b + S.P_EMPIRE_FLAG] = rng.choice([0, 0, 0, 1])
        t[b + S.P_SHIELD_SPECIAL_TECH] = rng.choice([0, 3, 3])
    return t


def rand_design(rng: random.Random, w: S.World) -> bytearray:
    d = bytearray(S.DESIGN_REC)
    name = bytes(rng.randrange(33, 127) for _ in range(rng.randrange(0, 15)))
    d[:len(name)] = name
    d[S.D_HULL] = rng.randrange(6)
    d[S.D_DRIVE] = rng.randrange(7)
    d[S.D_SHIELD] = rng.randrange(8)
    d[S.D_COMPUTER] = rng.randrange(6)
    d[S.D_ARMOUR] = rng.randrange(7)
    d[S.D_RANGE] = rng.randrange(6)
    bits = rng.choice([0, 1, 2, 3, 5, 8])
    for _ in range(bits):
        sid = rng.choice([rng.randrange(1, 39)] * 3 + [4, 7, 2, 14, 11, 27, 36])
        d[S.D_SPECIALS + (sid >> 3)] |= 1 << (sid & 7)
    for j in range(rng.choice([0, 1, 2, 3, 4, 8])):
        b = S.D_WEAPONS + 8 * j
        wid = rng.choice([rng.randrange(1, 46), rng.randrange(1, 14), rng.randrange(14, 46), 0, 0])
        d[b:b + 2] = wid.to_bytes(2, "little")
        d[b + 2] = rng.choice([1, 1, 2, 3, 4, 10, 0, rng.randrange(256)])
        d[b + 3] = d[b + 2]
        d[b + 4] = rng.choice([1, 2, 4, 8, 0x10, 0x11, rng.randrange(256)])
        mods = rng.choice([0, 0, 2, 4, 0x4000, 8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000,
                           rng.getrandbits(16), rng.getrandbits(16) & 0x7FFF, 6, 0x2002])
        d[b + 5:b + 7] = mods.to_bytes(2, "little")
        d[b + 7] = rng.choice([0, 0, 2, 5, 10, 15, 20, rng.randrange(256)])
    d[S.D_PICTURE] = rng.randrange(256)
    return d


class Check:
    """The emulator set up for the design routines."""
    def __init__(self, exe: Path, control: bool) -> None:
        self.o = Oracle.from_exe(exe)
        o = self.o
        self.control = control
        self.player = o.alloc(SIZE + 0x2000)
        o.w32(PLAYERS_PTR, self.player)
        self.scratch = o.alloc(0x400)
        self.tbuf = o.alloc(0x200)
        self.nships = 16
        self.ships = o.alloc(self.nships * S.SHIP_REC)
        o.w32(SHIPS_PTR, self.ships)
        o.w16(G_NSHIPS, self.nships)
        self.hull_names = []
        for k in range(9):
            nm = bytes(97 + (k * 3 + i) % 26 for i in range(3 + k)) + b"\0"
            a = o.alloc(32)
            o.write(a, nm)
            o.w32(HULL_NAMES + 36 * k, a)
            self.hull_names.append(nm[:-1])
        self.dbuf = o.alloc(0x100)
        self.rules = S.read_rules()
        # the program assigns every technology's type byte (record +12) at game start; the file image holds zeros
        for tech, typ in enumerate(S.tech_types(self.rules)):
            o.w8(0x176085 + 13 * tech, typ)
        r = self.rules
        self.techs = sorted({row[0] for n in ("design.weapon", "design.special", "design.shield", "design.computer",
                                              "design.drive", "design.armour") for row in r[n] if row[0] > 0})
        if control:
            self.rules.t["design.weapon_mod"][3][1] += 1
            self.rules.t["design.hull"][2][1] += 1
            S.SPACE_PCT = ((1000, 800, 650, 500, 350, 251), (1000, 800, 700, 600, 500, 400))
            S.NO_MINI_SPECIALS = (2, 11, 14, 27)
        self.counts: dict = {}
        self.bad: list = []

    def world(self, t: bytearray, cur: int, flag: int) -> S.World:
        """The model's world for the same records."""
        return S.World(self.rules, bytearray(t), cur, 8, flag)

    def poke(self, t: bytearray, cur: int, flag: int) -> None:
        """Writes a case into the emulator."""
        o = self.o
        o.write(self.player, bytes(t))
        o.w16(G_COUNT, 8)
        o.w16(G_CUR, cur)
        o.w8(G_SPEED_FLAG, flag)

    def note(self, name: str, ok: bool, case, got, want) -> None:
        """Counts a comparison and keeps a failure."""
        self.counts[name] = self.counts.get(name, 0) + 1
        if not ok:
            self.bad.append((name, case, got, want))

    def run_case(self, rng: random.Random, only: set | None) -> None:
        """One random case through every design routine."""
        o = self.o
        t = rand_players(rng)
        for q in range(8):
            for sl in range(6):
                dd = rand_design(rng, None)
                if rng.random() < 0.5:
                    dd[S.D_SPECIALS + 3] &= 0x0F
                t[S.slot_off(q, sl):S.slot_off(q, sl) + S.DESIGN_REC] = dd
        cur = rng.randrange(8)
        flag = rng.choice([0, 1])
        p = rng.choice([cur, cur, rng.randrange(8)])
        w = self.world(t, cur, flag)

        def want(n):
            return only is None or n in only

        self.poke(t, cur, flag)
        tech = rng.choice(self.techs)
        if want("mini"):
            self.note("mini", o.call(ADDR["mini"], eax=p, edx=tech).eax == S.mini_level(w, p, tech), (p, tech), 0, 0)
        if want("level"):
            self.note("level", o.call(ADDR["level"], eax=p, edx=tech).eax & 0xFFFF == S.tech_level(w, p, tech) & 0xFFFF,
                      (p, tech), 0, 0)
        if want("cat"):
            r = o.call(ADDR["cat"], eax=tech).eax & 0xFF
            self.note("cat", r == S.mini_category(w, tech), tech, r, S.mini_category(w, tech))
        v = rng.choice([0, 1, 2, 3, 5, 7, 10, 25, 40, 100, 1000, -1, -7, -100, rng.randrange(-300, 3000)])
        lv = rng.choice([0, 1, 2, 3, 4, 5, 6, 9, 30])
        if want("cost_m"):
            r = o.call(ADDR["cost_m"], eax=v & 0xFFFF, edx=lv).eax
            m = S.cost_given_m(v, lv)
            self.note("cost_m", r == m & 0xFFFFFFFF, (v, lv), r, m)
        if want("space_m"):
            cat = rng.choice([0, 1, 2, 3])
            r = o.call(ADDR["space_m"], eax=v & 0xFFFF, edx=lv, ebx=cat).eax
            m = S.space_given_m(v, lv, cat)
            self.note("space_m", r == m & 0xFFFFFFFF, (v, lv, cat), r, m)
        wid = rng.randrange(1, 46)
        cnt = rng.choice([1, 2, 3, 5, 9, 0, 200, 255])
        arc = rng.choice([1, 2, 4, 8, 0x10, 0x11, 0x12, rng.randrange(256)])
        ammo = rng.choice([0, 2, 5, 10, 15, 20, rng.randrange(256)])
        mods = rng.choice([0, 2, 4, 6, 0x4000, 8, 0x2002, rng.getrandbits(16), rng.getrandbits(15)])
        if want("smods"):
            o.call(ADDR["smods"], eax=mods, edx=self.scratch, ebx=self.scratch + 4)
            got = (s16(o.r16(self.scratch)), s16(o.r16(self.scratch + 4)))
            self.note("smods", got == S.special_mods(w, mods), mods, got, S.special_mods(w, mods))
        if want("rmods"):
            o.call(ADDR["rmods"], eax=mods, edx=self.scratch, ebx=self.scratch + 4)
            got = (s16(o.r16(self.scratch)), s16(o.r16(self.scratch + 4)))
            self.note("rmods", got == S.regular_mods(w, mods), mods, got, S.regular_mods(w, mods))
        if want("wcost"):
            r = s16(o.call(ADDR["wcost"], eax=wid, edx=cnt, ebx=arc, ecx=ammo, stack=(mods,)).eax)
            m = S.weapon_cost(w, wid, cnt, arc, ammo, mods)
            self.note("wcost", r == m, (cur, wid, cnt, arc, ammo, mods), r, m)
        if want("wspace"):
            r = o.call(ADDR["wspace"], eax=p, edx=wid, ebx=cnt, ecx=arc, stack=(ammo, mods)).eax
            m = S.weapon_space(w, p, wid, cnt, arc, ammo, mods)
            self.note("wspace", r == m & 0xFFFFFFFF, (p, wid, cnt, arc, ammo, mods), r, m)
        if want("govt"):
            val = rng.choice([0, 1, 2, 100, 1000, -5, 99999])
            o.w32(self.scratch, val & 0xFFFFFFFF)
            o.call(ADDR["govt"], eax=p, edx=self.scratch)
            got = o.r32(self.scratch)
            m = S.govt_discount(w, p, val) & 0xFFFFFFFF
            self.note("govt", got == m, (p, val), got, m)
        if want("fuel"):
            r = o.call(ADDR["fuel"], eax=p).eax & 0xFFFF
            self.note("fuel", r == S.best_fuel(w, p), p, r, S.best_fuel(w, p))
        self.o.w32(G_TEMPLATE, self.tbuf)
        slot = rng.randrange(6)
        if want("initial") or want("update"):
            self.poke(t, cur, flag)
            o.w32(G_STARDATE, 35000 + rng.randrange(3000))
            w.stardate = o.r32(G_STARDATE)
            try:
                o.call(ADDR["initial"], eax=p, edx=slot)
            except OracleError as e:
                self.bad.append(("initial", "oracle error", str(e), 0))
                return
            got_t = o.read(self.tbuf, S.TEMPLATE)
            mt = S.initial_template(w, p, slot)
            gl = (o.r8(G_WEAPONS_FLAG), o.r8(G_SPECIALS_FLAG), o.r32(G_SPACE_LEFT), o.r32(G_COST_SHOWN))
            wg = (w.globals["weapons_flag"], w.globals["specials_flag"], w.globals["space_left"], w.globals["cost_shown"])
            first = [(hex(i), got_t[i], mt[i]) for i in range(S.TEMPLATE) if got_t[i] != mt[i]][:8]
            self.note("initial", got_t == bytes(mt) and gl == wg, (p, cur, slot), (gl, first), wg)
            if want("update"):
                if rng.random() < 0.3:
                    nm = bytes(rng.choice(b" ab") for _ in range(rng.randrange(0, 6)))
                    got_t = bytearray(got_t)
                    got_t[:len(nm) + 1] = nm + b"\0"
                    o.write(self.tbuf, bytes(got_t))
                    mt = bytearray(got_t)
                slot2 = rng.randrange(6)
                try:
                    o.call(ADDR["update"], eax=p, edx=slot2)
                except OracleError as e:
                    self.bad.append(("update", "oracle error", str(e), 0))
                    return
                S.update_player_design(w, p, slot2, mt)
                got_p = o.read(self.player, SIZE)
                first = [(hex(i), got_p[i], w.p[i]) for i in range(SIZE) if got_p[i] != w.p[i]][:8]
                self.note("update", got_p == bytes(w.p) and o.r8(G_SPEED_FLAG) == 0, (p, cur, slot2), first, 0)
            self.poke(t, cur, flag)
        w = self.world(t, cur, flag)
        if want("dstruct") or want("hstruct") or want("ahits"):
            tact = rng.choice([0, 1])
            o.w8(G_TACTICAL_OFF, tact)
            if want("dstruct"):
                d = rand_design(rng, w)
                d[S.D_SPECIALS + 3] |= rng.choice([0, 8])
                dd = bytes(d) + b"\0"
                r = o.call(ADDR["dstruct"], stack=tuple(int.from_bytes(dd[4 * k:4 * k + 4], "little") for k in range(25))).eax
                m = S.design_structure(w, d, tact)
                self.note("dstruct", r == m & 0xFFFFFFFF, (tact, bytes(d).hex()), r, m)
            if want("hstruct"):
                hull = rng.randrange(6)
                fl = rng.choice([0, 1, 5])
                r = o.call(ADDR["hstruct"], eax=hull, edx=fl, ebx=p).eax
                m = S.hull_structure(w, hull, fl, p)
                self.note("hstruct", r == m & 0xFFFFFFFF, (hull, fl, p), r, m)
            if want("ahits"):
                ships = bytearray(rng.randrange(256) for _ in range(self.nships * S.SHIP_REC))
                for i in range(self.nships):
                    ships[i * S.SHIP_REC + S.D_HULL] = rng.randrange(6)
                    ships[i * S.SHIP_REC + S.D_ARMOUR] = rng.randrange(7)
                    ships[i * S.SHIP_REC + S.D_SPECIALS + 1] |= rng.choice([0, 0x40])
                o.write(self.ships, bytes(ships))
                i = rng.randrange(self.nships)
                r = o.call(ADDR["ahits"], eax=i).eax
                m = S.ship_armour_hits(w, ships, i)
                self.note("ahits", r == m & 0xFFFFFFFF, i, r, m)
        w = self.world(t, cur, flag)
        if want("refresh") or want("ships_prod"):
            o.w8(G_TACTICAL_OFF, 0)
            w.globals["tactical_off"] = 0
            self.poke(t, cur, flag)
            if want("refresh"):
                o.w32(G_TEMPLATE, self.tbuf)
                try:
                    o.call(ADDR["refresh"], eax=p)
                except OracleError as e:
                    self.bad.append(("refresh", "oracle error", str(e), 0))
                    return
                S.refresh_player_designs(w, p)
                got = o.read(self.player, SIZE)
                self.note("refresh", got == bytes(w.p), p, [(hex(i), got[i], w.p[i]) for i in range(SIZE) if got[i] != w.p[i]][:6], 0)
                w.p[:] = t
                self.poke(t, cur, flag)
            if want("ships_prod"):
                ships = bytearray(rng.randrange(256) for _ in range(self.nships * S.SHIP_REC))
                for i in range(self.nships):
                    ships[i * S.SHIP_REC + S.S_OWNER] = rng.choice([p, p, rng.randrange(8)])
                    ships[i * S.SHIP_REC + 0x64] = rng.choice([4, 6, 6, 0, 1, 2, 5])
                    ships[i * S.SHIP_REC + S.D_HULL] = rng.randrange(6)
                    ships[i * S.SHIP_REC + S.D_DRIVE] = rng.randrange(7)
                o.write(self.ships, bytes(ships))
                S.refresh_ships_in_production(w, ships, self.nships, p)
                o.call(ADDR["ships_prod"], eax=p)
                got = o.read(self.ships, self.nships * S.SHIP_REC)
                self.note("ships_prod", got == bytes(ships), p, [(hex(k), got[k], ships[k]) for k in range(len(got)) if got[k] != ships[k]][:6], 0)
        w = self.world(t, cur, flag)
        w = self.world(t, cur, flag)
        if want("aiclass") or want("aiavail"):
            self.poke(t, cur, flag)
            if want("aiavail"):
                for name, fn in (("aiavail", S.ai_fighters_available), ("aispec", S.ai_special_weapons_available),
                                 ("aidev", S.ai_devices_available)):
                    r = o.call(ADDR[name], eax=p).eax & 0xFF
                    self.note("aiavail", r == int(fn(w, p)), (name, p), r, int(fn(w, p)))
            if want("aiclass"):
                state = rng.getrandbits(32)
                g = rng.choice([-1000, 0, 5, 100, -999])
                o.w16(0x1918F0, g & 0xFFFF)
                o.w32(RNG_STATE, state)
                r = o.call(ADDR["aiclass"], eax=p).eax & 0xFFFF
                rg = Moo2Rng(state)
                m = S.ai_design_class(w, rg, p, g)
                self.note("aiclass", r == m and o.r32(RNG_STATE) == rg.state, (p, g, state, t[p * S.PLAYER_REC + S.P_THEME]),
                          (r, hex(o.r32(RNG_STATE))), (m, hex(rg.state)))
        if want("legal"):
            d = rand_design(rng, w)
            d[0x12] = rng.choice([0, 0, 1, 5])
            o.write(self.dbuf, bytes(d))
            sid = rng.choice([rng.randrange(1, 39), 13, 20, 30, 7, 9, 21, 38, 6, 23])
            r = o.call(ADDR["legal"], eax=self.dbuf, edx=sid).eax & 0xFFFF
            m = int(S.special_legal(w, d, sid))
            self.note("legal", r == m, (bytes(d).hex(), sid), r, m)
        if want("bspec") or want("sweap") or want("autostrat") or want("updstrat") or want("strship"):
            self.strategic(rng, t, cur, flag, p, w, want)
        w = self.world(t, cur, flag)
        self.poke(t, cur, flag)
        self.o.w32(G_TEMPLATE, self.tbuf)
        if want("design"):
            d = rand_design(rng, w)
            o.write(self.dbuf, bytes(d))
            for g in (G_WEAPONS_FLAG, G_SPECIALS_FLAG):
                o.w8(g, 0xEE)
            o.w32(G_SPACE_LEFT, 0x12345678)
            o.w32(G_COST_SHOWN, 0x12345678)
            try:
                r = o.call(ADDR["design"], eax=p, edx=self.dbuf)
            except OracleError as e:
                self.bad.append(("design", "oracle error", str(e), 0))
                return
            tp = o.r32(G_TEMPLATE)
            got_t = o.read(tp, S.TEMPLATE)
            cost, mt = S.cost_of_design(w, p, d)
            gl = (o.r8(G_WEAPONS_FLAG), o.r8(G_SPECIALS_FLAG), o.r32(G_SPACE_LEFT), o.r32(G_COST_SHOWN))
            wg = (w.globals["weapons_flag"], w.globals["specials_flag"], w.globals["space_left"], w.globals["cost_shown"])
            ok = got_t == bytes(mt) and r.eax == cost & 0xFFFFFFFF and gl == wg and o.read(self.dbuf, S.DESIGN_REC) == bytes(d) \
                and o.read(self.player, SIZE) == bytes(w.p)
            first = [(hex(i), got_t[i], mt[i]) for i in range(S.TEMPLATE) if got_t[i] != mt[i]][:8]
            self.note("design", ok, (p, cur, bytes(d).hex()), (r.eax, gl, first), (cost, wg))


def _strategic(self, rng, t, cur, flag, p, w, want) -> None:
    """The strategic design update."""
    o = self.o
    self.poke(t, cur, flag)
    o.w32(G_STARDATE, 35000 + rng.randrange(3000))
    w.stardate = o.r32(G_STARDATE)
    tact = rng.choice([0, 1, 1])
    o.w8(G_TACTICAL_OFF, tact)
    w.globals["tactical_off"] = tact
    for name, fn in (("bspec", None),):
        pass
    if want("bspec"):
        for addr, kinds, skip in BSPEC:
            r = o.call(addr, eax=p).eax & 0xFFFF
            m = S.best_special(w, p, kinds, skip)
            self.note("bspec", r == m, (hex(addr), p), r, m)
    hull = rng.randrange(6)
    if want("sweap"):
        d = rand_design(rng, w)
        d[S.D_SPECIALS:S.D_SPECIALS + 5] = bytes(rng.choice([0, 0, 1, 0x10, 0xFF]) for _ in range(5))
        o.write(self.dbuf, bytes(d))
        o.call(ADDR["sweap"], eax=self.dbuf, edx=p, ebx=hull)
        m = bytearray(d)
        S.strategic_weapons(w, m, p, hull)
        got = o.read(self.dbuf, S.DESIGN_REC)
        self.note("sweap", got == bytes(m), (p, hull), [(hex(i), got[i], m[i]) for i in range(99) if got[i] != m[i]][:6], 0)
    if want("autostrat"):
        slot = rng.randrange(6)
        o.call(ADDR["autostrat"], eax=p, edx=slot, ebx=self.player + S.slot_off(p, slot))
        S.auto_strategic_design(w, p, slot, self.hull_names)
        got = o.read(self.player, SIZE)
        self.note("autostrat", got == bytes(w.p), (p, slot), [(hex(i), got[i], w.p[i]) for i in range(SIZE) if got[i] != w.p[i]][:6], 0)
        self.poke(t, cur, flag)
        w.p[:] = t
    if want("updstrat"):
        o.call(ADDR["updstrat"], eax=p)
        S.update_strategic_designs(w, p, self.hull_names)
        got = o.read(self.player, SIZE)
        self.note("updstrat", got == bytes(w.p), p, [(hex(i), got[i], w.p[i]) for i in range(SIZE) if got[i] != w.p[i]][:6], 0)
    if want("strship"):
        ships = bytearray(rng.randrange(256) for _ in range(self.nships * S.SHIP_REC))
        for i in range(self.nships):
            ships[i * S.SHIP_REC + S.S_OWNER] = rng.choice([p, p, rng.randrange(8), rng.randrange(15)])
            ships[i * S.SHIP_REC + S.D_HULL] = rng.randrange(6)
        o.write(self.ships, bytes(ships))
        self.poke(t, cur, flag)
        i = rng.randrange(self.nships)
        o.call(ADDR["strship"], eax=i)
        S.update_strategic_ship(w, ships, i)
        got = o.read(self.ships, self.nships * S.SHIP_REC)
        self.note("strship", got == bytes(ships), (p, i), [(hex(k), got[k], ships[k]) for k in range(len(got)) if got[k] != ships[k]][:6], 0)


Check._strategic = _strategic
Check.strategic = _strategic


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", "--count", type=int, default=1500)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true", help="change rule values in the model: the check must fail")
    a = ap.parse_args()
    only = set(a.only.split(",")) if a.only else None
    c = Check(a.exe, a.control)
    rng = random.Random(a.seed)
    for _ in range(a.count):
        c.run_case(rng, only)
    for name in sorted(c.counts):
        print(f"{name:14s} {c.counts[name]:6d} cases")
    print(f"mismatches: {len(c.bad)}")
    for e in c.bad[:15]:
        print("  ", e)
    if a.control:
        print("control run: failing is the expected result" if c.bad else "CONTROL DID NOT FAIL")
        return 0 if c.bad else 1
    return 1 if c.bad else 0


if __name__ == "__main__":
    sys.exit(main())
