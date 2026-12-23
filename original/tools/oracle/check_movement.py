# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the fleet movement model: original/tools/movement.py against the original's routines (issue #132).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_movement.py [--exe PATH] [-n 1500] [--seed 1]
                                                                                       [--only NAME[,NAME]] [--control]

Per case a random world is poked into the emulator (the player, ship, star, leader, colony and planet tables, the
nebula pictures, the counts and mode bytes), one routine runs, and the whole tables, the registers or result bytes,
the effect lists (recorded by stand-ins for the routines that leave the movement code: the first-visit effect of the
special star, the fleet list refresh and the icon update) and the random state are
compared with the model. `--control` changes rule values of the model on purpose; the check must then fail.
Exit code 0 = no mismatch.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
import movement as M  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402

PLAYERS_PTR, SHIPS_PTR, STARS_PTR, LEADERS_PTR = 0x18FF98, 0x18FF9C, 0x18B06C, 0x18B0DC
COLONIES_PTR, PLANETS_PTR, NEB_PTR, NEB_COUNT, GRID_TBL = 0x18AB18, 0x18B0D4, 0x18B068, 0x191F0D, 0x1882A4
N_SHIPS, N_COL, N_PL, N_STARS = 0x191994, 0x191996, 0x191998, 0x19199A
GAME_MODE, RESTRICT, MOVED, RNG_STATE = 0x191F3A, 0x192BF6, 0x1A3124, 0x1B1E34
ADDR = dict(step=0xEBB0C, arrive=0xFFDDA, mpass=0xFFEEA, plan=0xFF799, setdest=0xFFD08, etas=0x10041C,
            empires=0x10038C, srange=0xFF496, near=0xFF4E9, supplied=0xFF593, rangeok=0xFF5F8, nearest=0xE6BCD,
            parsecs=0xEBE79, nebula=0xEBA3A, zone=0xEBAC3, isqrt=0x134C92, star_at=0x7A3E3, range_upd=0x10034D,
            speed=0x57597, bhpath=0xEB7FD, retreat=0xE6E52, recall=0xED8BF)
STUBS = dict(icons=0x8A4C4, special=0x233B8, refresh=0xA1C0D, post=0xE2D72, monster=0x6485F, left=0xF9711,
             message=0xEF629)
NSHIPS, NSTARS, NCOL, NPLANET = 14, 12, 8, 6      # star table holds NSTARS real stars + the extra point record
NLEAD = 67


def default_exe() -> Path:
    """The installed EXE of the own copy."""
    for base in HERE.parents:
        p = base / "original" / "install" / "1.31-en" / "ORION2.EXE"
        if p.is_file():
            return p
    return HERE.parents[1] / "install" / "1.31-en" / "ORION2.EXE"


class Check:
    """The emulator set up for the movement routines."""
    def __init__(self, exe: Path, control: bool) -> None:
        self.o = Oracle.from_exe(exe)
        o = self.o
        self.control = control
        self.players = o.alloc(8 * M.REC_PLAYER)
        self.ships = o.alloc(NSHIPS * M.REC_SHIP)
        self.stars = o.alloc((NSTARS + 1) * M.REC_STAR)
        self.leaders = o.alloc(NLEAD * M.REC_LEADER)
        self.colonies = o.alloc(NCOL * M.REC_COLONY)
        self.planets = o.alloc(NPLANET * M.REC_PLANET)
        self.nebtab = o.alloc(4 * 5)
        self.grids = [o.alloc(0x10 + 24 * 24) for _ in range(4)]
        self.scratch = o.alloc(0x400)
        for ptr, v in ((PLAYERS_PTR, self.players), (SHIPS_PTR, self.ships), (STARS_PTR, self.stars),
                       (LEADERS_PTR, self.leaders), (COLONIES_PTR, self.colonies), (PLANETS_PTR, self.planets),
                       (NEB_PTR, self.nebtab)):
            o.w32(ptr, v)
        for k in range(4):
            o.w32(GRID_TBL + 16 * k, self.grids[k])
        self.eff: list = []
        self.counts: dict = {}
        self.cover: dict = {}
        self.bad: list = []
        o.replace(STUBS["icons"], lambda o, r: None)
        o.replace(STUBS["special"], self._special)
        o.replace(STUBS["refresh"], self._refresh)
        o.replace(STUBS["post"], lambda o, r: self.eff.append(("leader_post_cleared",)))
        o.replace(STUBS["monster"], lambda o, r: self.eff.append(("monster_left", r["eax"] & 0xFF)))
        o.replace(STUBS["left"], lambda o, r: self.eff.append(("owner_left", M.s8(r["eax"]))))
        o.replace(STUBS["message"], self._message, ret_pop=0x18)
        if control:
            M.FUEL_RANGE = (0, 4, 6, 8, 12, 255)
            M.DRIVE_PARSECS = (0, 2, 3, 4, 5, 6, 8)
            M.ZONE_RADIUS_SQ = 0x1FA4
            M.NEBULA_SOLID = 4
            M.BLACK_HOLE_RADIUS = 40
            M.S_RETREAT_REASON_LOST = 3

    def _message(self, o, regs):
        """Records a message call."""
        sp = regs["esp"]
        self.eff.append(("message", o.r32(sp + 0x18) & 0xFF, o.r8(sp + 6), o.r8(sp + 7), o.r16(sp + 8), o.r8(sp + 10)))

    def _special(self, o, regs):
        self.eff.append(("special_star", M.s8(regs["eax"])))

    def _refresh(self, o, regs):
        self.eff.append(("ship_refresh",))

    # world generation ----------------------------------------------------------------------------------------------
    def gen(self, rng: random.Random) -> dict:
        npl = rng.choice([2, 3, 4, 5, 6, 7, 8])
        pl = bytearray(8 * M.REC_PLAYER)
        for p in range(8):
            r = p * M.REC_PLAYER
            for k in range(0x117, 0x117 + 260):
                pl[r + k] = rng.choice([0, 0, 1, 2, 3, 3])
            pl[r + M.P_CONTROL] = rng.choice([100, 0, 3])
            pl[r + M.P_RANGE:r + M.P_RANGE + 2] = rng.choice([0, 3, 4, 6, 9, 12, 255, rng.randrange(40),
                                                           rng.randrange(0x10000)]).to_bytes(2, "little")
            pl[r + M.P_SPEED] = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 9, rng.randrange(256)])
            pl[r + M.P_BEST_DRIVE] = rng.randrange(7)
            pl[r + M.P_FAST_SHIPS] = rng.choice([0, 0, 1])
            pl[r + M.P_FAMOUS] = rng.choice([0, 1])
            for j in range(8):
                pl[r + M.P_TREATY + j] = rng.choice([0, 1, 2, 2, 3, 5])
        ns = rng.choice([6, 8, 10, NSTARS])
        st = bytearray((NSTARS + 1) * M.REC_STAR)
        for i in range(ns + 1):
            r = i * M.REC_STAR
            x, y = rng.randrange(0, 420), rng.randrange(0, 330)
            if i > 0 and rng.random() < 0.08:
                x, y = M.s16(st[r - M.REC_STAR + M.T_X] | st[r - M.REC_STAR + M.T_X + 1] << 8) & 0xFFFF, y
            st[r + M.T_X:r + M.T_X + 2] = x.to_bytes(2, "little")
            st[r + M.T_Y:r + M.T_Y + 2] = y.to_bytes(2, "little")
            st[r + M.T_SPECIAL] = rng.choice([0, 0, 0, 11, 10, 3])
            st[r + M.T_WORMHOLE] = rng.choice([0xFF, 0xFF, 0xFF, rng.randrange(ns)])
            for k in range(9):
                st[r + M.T_LANE + k] = rng.choice([0, 0, 0, 0, 1 << rng.randrange(8), rng.randrange(256)])
            for off in (M.T_VISITED, M.T_ARRIVED, M.T_GUARD, M.T_HOLD, M.T_COLONIZED, M.T_ZONE_MASK, 0x3D, 0x3E, 0x40):
                st[r + off] = rng.choice([0, 0, 0, rng.randrange(256), 1 << rng.randrange(8)])
            st[r + M.T_FLAG66] = rng.randrange(256)
            st[r + M.T_COLOR] = rng.randrange(7)
        pls = bytearray(NPLANET * M.REC_PLANET)
        for k in range(NPLANET):
            pls[k * M.REC_PLANET + 2] = rng.randrange(ns)
        nc = rng.randrange(1, NCOL + 1)
        col = bytearray(NCOL * M.REC_COLONY)
        for k in range(NCOL):
            col[k * M.REC_COLONY] = rng.choice([0xFF, rng.randrange(npl), rng.randrange(npl), rng.randrange(8)])
            col[k * M.REC_COLONY + 2] = rng.randrange(NPLANET)
        ld = bytearray(NLEAD * M.REC_LEADER)
        for lid in range(NLEAD):
            r = lid * M.REC_LEADER
            ld[r + M.LD_EXP:r + M.LD_EXP + 2] = rng.choice([0, 59, 60, 149, 300, 500, 1000, 5000,
                                                           rng.randrange(0x10000)]).to_bytes(2, "little")
            ld[r + M.LD_SPECIAL + 1] = rng.choice([0, 0, 1, 2, 3, rng.randrange(256)])
            ld[r + M.LD_TIMER] = rng.choice([0, 0, 0, 1, 5])
            ld[r + M.LD_EMPLOYER] = rng.randrange(8)
        sh = bytearray(NSHIPS * M.REC_SHIP)
        for i in range(NSHIPS):
            r = i * M.REC_SHIP
            for k in range(M.REC_SHIP):
                sh[r + k] = rng.randrange(256)
            sh[r + M.S_OWNER] = rng.choice([rng.randrange(npl)] * 4 + [rng.randrange(8), 8, 9, 13])
            sh[r + M.S_KIND] = rng.choice([0, 0, 0, 1, 2, 4])
            sh[r + M.S_MODE] = rng.choice([0, 1, 1, 2, 2, 1, 5, 6, 3])
            dest = rng.randrange(ns + 1)
            m = sh[r + M.S_MODE]
            trip = {0: rng.randrange(ns), 1: 500 + dest, 2: 1000 + dest}.get(m, rng.randrange(1000))
            sh[r + M.S_TRIP:r + M.S_TRIP + 2] = trip.to_bytes(2, "little")
            if rng.random() < 0.5:
                k = rng.randrange(ns)
                x, y = int.from_bytes(st[k * M.REC_STAR + M.T_X:k * M.REC_STAR + M.T_X + 2], "little"), \
                    int.from_bytes(st[k * M.REC_STAR + M.T_Y:k * M.REC_STAR + M.T_Y + 2], "little")
            else:
                x, y = rng.randrange(0, 420), rng.randrange(0, 330)
            sh[r + M.S_X:r + M.S_X + 2] = x.to_bytes(2, "little")
            sh[r + M.S_Y:r + M.S_Y + 2] = y.to_bytes(2, "little")
            sh[r + M.S_SPEED] = rng.choice([0, 1, 2, 3, 4, 6, 9, 0xFF, 0xFF, rng.randrange(256)])
            sh[r + M.S_IGNORE_NEBULA] = rng.choice([0, 0, 1])
            sh[r + M.S_LEFT] = rng.choice([0, 1, 2, 3, rng.randrange(256)])
            sh[r + M.S_OFFICER:r + M.S_OFFICER + 2] = rng.choice([0xFFFF, 0xFFFF, rng.randrange(NLEAD),
                                                                 rng.randrange(NLEAD)]).to_bytes(2, "little")
        nn = rng.choice([0, 0, 1, 2, 3, 4])
        nebs = []
        for k in range(nn):
            w_, h_ = rng.randrange(3, 24), rng.randrange(3, 24)
            cells = bytes(rng.choice([0, 3, 6, 7, 9]) for _ in range(w_ * h_))
            nebs.append(M.Nebula(rng.randrange(0, 380), rng.randrange(0, 300), w_, h_, cells))
        return dict(pl=pl, st=st, ld=ld, sh=sh, col=col, pls=pls, ns=ns, npl=npl, nc=nc, nebs=nebs,
                    nsh=rng.choice([NSHIPS, NSHIPS, NSHIPS - 3]),
                    mode=rng.choice([0, 1, 2, 3, 4]), restrict=rng.choice([0, 1, 2, 4, 6]),
                    moved=bytearray(rng.choice([0, 1]) for _ in range(8)), state=rng.getrandbits(32))

    def world(self, s: dict) -> M.World:
        return M.World(bytearray(s["pl"]), bytearray(s["sh"]), bytearray(s["st"]), bytearray(s["ld"]),
                       bytearray(s["col"]), bytearray(s["pls"]), s["nsh"], s["ns"], s["npl"], s["nc"],
                       list(s["nebs"]), s["mode"], s["restrict"], bytearray(s["moved"]), [], Moo2Rng(s["state"]))

    def poke(self, s: dict) -> None:
        """Writes a case into the emulator."""
        o = self.o
        o.write(self.players, bytes(s["pl"]))
        o.write(self.ships, bytes(s["sh"]))
        o.write(self.stars, bytes(s["st"]))
        o.write(self.leaders, bytes(s["ld"]))
        o.write(self.colonies, bytes(s["col"]))
        o.write(self.planets, bytes(s["pls"]))
        o.w16(N_SHIPS, s["nsh"])
        o.w16(N_COL, s["nc"])
        o.w16(N_PL, s["npl"])
        o.w16(N_STARS, s["ns"])
        o.w8(GAME_MODE, s["mode"])
        o.w8(RESTRICT, s["restrict"])
        o.write(MOVED, bytes(s["moved"]))
        o.w8(NEB_COUNT, len(s["nebs"]))
        for k, n in enumerate(s["nebs"]):
            o.write(self.nebtab + 5 * k, n.x.to_bytes(2, "little") + n.y.to_bytes(2, "little") + b"\0")
            o.write(self.grids[k], n.w.to_bytes(2, "little") + n.h.to_bytes(2, "little") + bytes(12) + n.cells)
        o.w32(RNG_STATE, s["state"])
        self.eff = []

    def compare(self, name: str, case, w: M.World, got=None, want=None, extra=None) -> None:
        """Compares tables, effects and results after a routine."""
        o = self.o
        self.counts[name] = self.counts.get(name, 0) + 1
        s = self._s
        for key, now, before in (("ships", w.ships, s["sh"]), ("stars", w.stars, s["st"]), ("players", w.players, s["pl"])):
            if bytes(now) != bytes(before):
                self.cover[f"{name}:{key} changed"] = self.cover.get(f"{name}:{key} changed", 0) + 1
        for e in w.effects:
            self.cover[f"{name}:{e[0]}"] = self.cover.get(f"{name}:{e[0]}", 0) + 1
        mem = dict(sh=o.read(self.ships, NSHIPS * M.REC_SHIP), st=o.read(self.stars, (NSTARS + 1) * M.REC_STAR),
                   pl=o.read(self.players, 8 * M.REC_PLAYER), ld=o.read(self.leaders, NLEAD * M.REC_LEADER),
                   moved=o.read(MOVED, 8))
        ok = (mem["sh"] == bytes(w.ships) and mem["st"] == bytes(w.stars) and mem["pl"] == bytes(w.players)
              and mem["ld"] == bytes(w.leaders) and mem["moved"] == bytes(w.moved) and o.r32(RNG_STATE) == w.rng.state
              and self.eff == w.effects and got == want)
        if not ok:
            def first(a, b):
                return [(hex(i), a[i], b[i]) for i in range(len(a)) if a[i] != b[i]][:6]
            self.bad.append((name, case, first(mem["sh"], w.ships), first(mem["st"], w.stars), first(mem["pl"], w.players),
                             got, want, None if self.eff == w.effects else (self.eff[:3], w.effects[:3])))

    # one case ------------------------------------------------------------------------------------------------------
    def run_case(self, rng: random.Random, only: set | None) -> None:
        o = self.o
        s = self.gen(rng)
        self._s = s
        ns, npl = s["ns"], s["npl"]
        scr = self.scratch

        def want(n):
            return only is None or n in only

        def go(name, fn_orig, fn_model, *, case=None, ret=None, retmask=0xFFFFFFFF, outs=None):
            """Run the original and the model on the same world; `outs` = (address, size) of result bytes."""
            if not want(name):
                return
            w = self.world(s)
            self.poke(s)
            o.write(scr, bytes(0x400))
            try:
                r = fn_orig()
            except OracleError as e:
                self.bad.append((name, case, "oracle error", str(e)))
                return
            mr = fn_model(w)
            got = want_ = None
            if ret:
                got, want_ = r.eax & retmask, (mr[0] if isinstance(mr, tuple) else mr) & retmask
            if outs is not None:
                got = (got, o.read(outs[0], outs[1]))
                want_ = (want_, bytes(mr[1] if isinstance(mr, tuple) else mr))
            self.compare(name, case, w, got, want_)

        # single routines
        # the black hole path test: points between stars, near and far from the holes, some with start = end
        def pt():
            return rng.choice([rng.randrange(-40, 460), rng.randrange(-40, 460), rng.randrange(0, 420)]), \
                rng.choice([rng.randrange(-40, 380), rng.randrange(0, 330)])
        bx0, by0 = pt()
        if rng.random() < 0.7:
            k = rng.randrange(ns)
            bx1, by1 = int.from_bytes(s["st"][k * M.REC_STAR + M.T_X:][:2], "little"), \
                int.from_bytes(s["st"][k * M.REC_STAR + M.T_Y:][:2], "little")
        else:
            bx1, by1 = pt()
        if rng.random() < 0.05:
            bx1, by1 = bx0, by0
        go("bhpath", lambda: o.call(ADDR["bhpath"], eax=bx0 & 0xFFFFFFFF, edx=by0 & 0xFFFFFFFF, ebx=bx1 & 0xFFFFFFFF,
                                    ecx=by1 & 0xFFFFFFFF),
           lambda w: int(M.path_near_black_hole(w, bx0, by0, bx1, by1)), case=(bx0, by0, bx1, by1), ret=True, retmask=0xFF)
        if want("bhpath"):
            self.cover["bhpath:blocked"] = self.cover.get("bhpath:blocked", 0) + int(
                M.path_near_black_hole(self.world(s), bx0, by0, bx1, by1))
        x, y = rng.randrange(0, 420), rng.randrange(0, 330)
        dest = rng.randrange(ns + 1)
        owner = rng.randrange(8)
        steps = rng.choice([0, 1, 2, 3, 4, 6, 9, 12, 255, rng.randrange(65536)])
        check = rng.choice([0, 1])
        pa, pb = scr, scr + 4

        def f_step():
            return o.call(ADDR["step"], eax=owner, edx=x, ebx=y, ecx=dest, stack=(steps, scr + 8, scr + 12,
                                                                                     pa if check else 0, pb))

        def m_step(w):
            nx, ny, hit, zone = M.step_position(w, owner, x, y, dest, steps, bool(check))
            return (0, bytes([hit and check, 0, 0, 0, zone, 0, 0, 0]) + nx.to_bytes(2, "little") + bytes(2) + ny.to_bytes(2, "little"))
        if want("step"):
            w = self.world(s)
            self.poke(s)
            o.write(scr, bytes(0x40))
            o.w16(scr + 8, x)
            o.w16(scr + 12, y)
            try:
                f_step()
                nx, ny, hit, zone = M.step_position(w, owner, x, y, dest, steps, bool(check))
                got = (o.r16(scr + 8), o.r16(scr + 12), o.r8(scr) if check else 0, o.r8(scr + 4))
                self.compare("step", (x, y, dest, steps, check), w, got, (nx, ny, 1 if (hit and check) else 0, 1 if zone else 0))
            except OracleError as e:
                self.bad.append(("step", (x, y, dest, steps), "oracle error", str(e)))
        xx, yy = rng.randrange(0, 420), rng.randrange(0, 330)
        go("nebula", lambda: o.call(ADDR["nebula"], eax=xx, edx=yy), lambda w: int(M.in_nebula(w, xx, yy)), ret=True, retmask=0xFF,
           case=(xx, yy))
        zs = rng.randrange(ns + 1)
        go("zone", lambda: o.call(ADDR["zone"], eax=xx, edx=yy, ecx=self.stars + zs * M.REC_STAR, ebx=owner),
           lambda w: int(M.in_zone(w, owner, xx, yy, zs)), ret=True, retmask=0xFF, case=(xx, yy, zs, owner))
        a, b = rng.randrange(ns + 1), rng.randrange(ns + 1)
        go("parsecs", lambda: o.call(ADDR["parsecs"], eax=M.s16(xx), ebx=M.s16(x), edx=M.s16(yy), ecx=M.s16(y)),
           lambda w: M.parsecs_between(xx, yy, x, y), ret=True, case=(xx, yy, x, y))
        v = rng.choice([0, 1, 899, 900, 0xFFFF, 0x10000, 0xFFFE0000, 0xFFFE0001, 0xFFFFFFFF, rng.getrandbits(32),
                        rng.getrandbits(20)])
        go("isqrt", lambda: o.call(ADDR["isqrt"], eax=v), lambda w: M.isqrt32(v), ret=True, case=v)
        sh_i = rng.randrange(NSHIPS)
        go("srange", lambda: o.call(ADDR["srange"], eax=self.ships + sh_i * M.REC_SHIP), lambda w: M.ship_range(w, sh_i),
           ret=True, retmask=0xFFFF, case=sh_i)
        rr = rng.choice([0, 1, 3, 4, 6, 9, 12, 255, 40])
        go("near", lambda: o.call(ADDR["near"], eax=self.stars + a * M.REC_STAR, edx=owner, ebx=rr),
           lambda w: int(M.near_supply(w, a, owner, rr)), ret=True, retmask=0xFF, case=(a, owner, rr))
        go("supplied", lambda: o.call(ADDR["supplied"], eax=self.stars + a * M.REC_STAR, edx=owner, ebx=rr),
           lambda w: int(M.star_supplied(w, a, owner, rr)), ret=True, retmask=0xFF, case=(a, owner, rr))
        go("rangeok", lambda: o.call(ADDR["rangeok"], eax=self.stars + a * M.REC_STAR, edx=owner, ebx=rr),
           lambda w: int(M.range_ok(w, a, owner, rr)), ret=True, retmask=0xFF, case=(a, owner, rr))
        go("nearest", lambda: o.call(ADDR["nearest"], eax=owner, edx=a), lambda w: M.nearest_colony_star(w, owner, a),
           ret=True, retmask=0xFFFF, case=(owner, a))
        go("star_at", lambda: o.call(ADDR["star_at"], eax=xx, edx=yy), lambda w: M.star_at(w, xx, yy), ret=True,
           retmask=0xFFFFFFFF, case=(xx, yy))
        go("range_upd", lambda: o.call(ADDR["range_upd"], eax=self.players + owner * M.REC_PLAYER),
           lambda w: M.update_range(w, owner), case=owner)
        go("speed", lambda: o.call(ADDR["speed"], eax=owner), lambda w: M.empire_speed(w, owner), ret=True, retmask=0xFF,
           case=owner)
        go("empires", lambda: o.call(ADDR["empires"]), lambda w: M.update_empires(w), case=npl)

        # arrival: a ship that is on its way, at a star
        sh_a = rng.randrange(NSHIPS)
        go("arrive", lambda: o.call(ADDR["arrive"], eax=self.ships + sh_a * M.REC_SHIP, edx=dest),
           lambda w: M.arrive(w, sh_a, dest), case=(sh_a, dest))
        # the whole pass
        go("pass", lambda: o.call(ADDR["mpass"]), lambda w: M.movement_pass(w), case=s["nsh"])

        # the planner, with a list of up to three ships
        lst = [rng.randrange(s["nsh"]) for _ in range(rng.randrange(1, 4))]
        pdest = rng.choice([ns, rng.randrange(ns + 1), rng.randrange(ns)])
        if want("plan") or want("setdest"):
            for sh_ in lst:                      # officers must exist and belong to a valid empire
                pass
        lstb = b"".join(v.to_bytes(2, "little") for v in lst) + b"\xff\xff"

        def f_plan():
            o.write(scr + 0x40, lstb)
            return o.call(ADDR["plan"], eax=scr + 0x40, edx=pdest, ebx=scr + 0x20)

        if want("plan"):
            w = self.world(s)
            self.poke(s)
            o.write(scr, bytes(0x400))
            try:
                f_plan()
                tr = M.plan_trip(w, lst, pdest)
                self.compare("plan", (lst, pdest), w, o.read(scr + 0x20, 14), bytes(tr))
                trk = o.read(scr + 0x20, 14)
                for k, nm in ((2, "no drive"), (6, "out of range"), (0, "blocked"), (0xA, "wormhole"), (0xB, "lane b"),
                              (0xC, "gate"), (0xD, "refused"), (7, "officer flag")):
                    if trk[k]:
                        self.cover[f"plan:{nm}"] = self.cover.get(f"plan:{nm}", 0) + 1
                self.cover["plan:ok"] = self.cover.get("plan:ok", 0) + (1 if trk[5] else 0)
                self.cover["plan:eta > 1"] = self.cover.get("plan:eta > 1", 0) + (1 if 1 < trk[4] < 0xFF else 0)
            except OracleError as e:
                self.bad.append(("plan", (lst, pdest), "oracle error", str(e)))
        # the move order from a planned trip (the structure is made by the model so only 0xffd08 is under test)
        trip = bytearray(rng.randrange(256) for _ in range(14))
        trip[M.TR_ETA] = rng.choice([0, 1, 2, 5, 0xFF, rng.randrange(256)])

        def f_set():
            o.write(scr + 0x40, lstb)
            o.write(scr + 0x20, bytes(trip))
            return o.call(ADDR["setdest"], eax=scr + 0x40, edx=pdest, ebx=scr + 0x20)
        go("setdest", f_set, lambda w: M.set_destination(w, lst, pdest, bytes(trip)), case=(lst, pdest))
        skip = rng.randrange(8)
        go("etas", lambda: o.call(ADDR["etas"], eax=skip), lambda w: M.recompute_etas(w, skip), case=skip)
        self.run_retreat(rng, s, only)

    # retreat: ships in mode 9, ships on the extra map point, supply recall -----------------------------------------------
    def retreat_state(self, rng: random.Random, s: dict) -> dict:
        s2 = dict(s)
        ns = s["ns"]
        ld, sh = bytearray(s["ld"]), bytearray(s["sh"])
        for lid in range(NLEAD):
            r = lid * M.REC_LEADER
            kind = rng.choice([0, 0, 0, 1])
            ld[r + M.LD_KIND] = kind
            loc = rng.randrange(-1, NSHIPS) if kind == 0 else rng.randrange(-1, ns + 1)
            ld[r + M.LD_LOC:r + M.LD_LOC + 2] = (loc & 0xFFFF).to_bytes(2, "little")
            ld[r + M.LD_TIMER] = rng.choice([0, 0, 1, 5, 0xFF, 0x80])
            ld[r + M.LD_STATE] = rng.choice([0, 1, 5, 5, 0xFE])
        stars = [rng.randrange(ns) for _ in range(3)]
        for i in range(NSHIPS):
            r = i * M.REC_SHIP
            cat = rng.random()
            if cat < 0.35:
                sh[r + M.S_MODE] = 9
                sh[r + M.S_OWNER] = rng.randrange(8)
                sh[r + M.S_TRIP:r + M.S_TRIP + 2] = rng.choice(stars).to_bytes(2, "little")
            elif cat < 0.5:
                sh[r + M.S_OWNER] = rng.randrange(8)
                sh[r + M.S_MODE] = rng.choice([0, 0, 1, 5])
                sh[r + M.S_TRIP:r + M.S_TRIP + 2] = ns.to_bytes(2, "little")
            elif cat < 0.6:
                sh[r + M.S_OWNER] = rng.choice([8, 10, 11, 12, 14, 13, 9])
                sh[r + M.S_MODE] = rng.choice([0, 0, 0, 1])
                sh[r + 0x14] = rng.choice([0, 1, 5])
            elif cat < 0.75:
                sh[r + M.S_MODE] = 0
                sh[r + M.S_OWNER] = rng.randrange(8)
                sh[r + M.S_TRIP:r + M.S_TRIP + 2] = rng.choice(stars + [rng.randrange(ns)]).to_bytes(2, "little")
            trip = int.from_bytes(sh[r + M.S_TRIP:r + M.S_TRIP + 2], "little")
            if trip == ns and not (cat < 0.5 and cat >= 0.35):
                sh[r + M.S_TRIP:r + M.S_TRIP + 2] = (ns + 1).to_bytes(2, "little")
            if sh[r + M.S_MODE] == 5:
                sh[r + M.S_TRIP:r + M.S_TRIP + 2] = b"\xff\xff"
            if rng.random() < 0.4:
                sh[r + M.S_OFFICER:r + M.S_OFFICER + 2] = rng.randrange(NLEAD).to_bytes(2, "little")
                ld[sh[r + M.S_OFFICER] * M.REC_LEADER + M.LD_KIND] = 0
            else:
                sh[r + M.S_OFFICER:r + M.S_OFFICER + 2] = b"\xff\xff"
            if rng.random() < 0.3:                 # the extended-tank special
                sh[r + M.S_SPECIALS + 1] |= 0x08
        s2["ld"], s2["sh"] = ld, sh
        return s2

    def run_retreat(self, rng: random.Random, s: dict, only) -> None:
        """The retreat and recall passes."""
        o = self.o
        for name, addr, fn in (("retreat", ADDR["retreat"], lambda w: M.retreat_pass(w, w.rng)),
                               ("recall", ADDR["recall"], lambda w: M.recall_pass(w))):
            if only is not None and name not in only:
                continue
            s2 = self.retreat_state(rng, s)
            if name == "recall":                   # the original reads stack garbage for a ship in orbit at the extra point
                for i in range(NSHIPS):
                    r = i * M.REC_SHIP
                    if s2["sh"][r + M.S_MODE] == 0 and int.from_bytes(s2["sh"][r + M.S_TRIP:r + M.S_TRIP + 2], "little") >= s["ns"]:
                        s2["sh"][r + M.S_MODE] = 1
            self._s = s2
            w = self.world(s2)
            self.poke(s2)
            try:
                o.call(addr)
            except OracleError as e:
                self.bad.append((name, "oracle error", str(e)))
                continue
            fn(w)
            self.compare(name, None, w)
            n9 = sum(1 for i in range(s2["nsh"]) if s2["sh"][i * M.REC_SHIP + M.S_MODE] == 9)
            for i in range(s2["nsh"]):
                r = i * M.REC_SHIP
                before_m, before_t = s2["sh"][r + M.S_MODE], int.from_bytes(s2["sh"][r + M.S_TRIP:r + M.S_TRIP + 2], "little")
                after_m = w.ships[r + M.S_MODE]
                key = None
                if before_m == 9 and after_m == 1:
                    key = "ship sent to a colony star"
                elif before_m == 9 and after_m == 5:
                    key = "ship lost on retreat"
                elif before_t == s2["ns"] and after_m == 0 and w.l16(i, M.S_TRIP) < s2["ns"]:
                    key = "ship moved off the extra point"
                elif before_t == s2["ns"] and after_m == 5:
                    key = "ship on the extra point lost"
                if key:
                    self.cover[f"{name}:{key}"] = self.cover.get(f"{name}:{key}", 0) + 1
            self.cover[f"{name}:mode 9 ships"] = self.cover.get(f"{name}:mode 9 ships", 0) + n9
            for e in w.effects:
                self.cover[f"{name}:effect {e[0]}"] = self.cover.get(f"{name}:effect {e[0]}", 0) + 1
            if any(e[0] == "message" and e[5] > 0 for e in w.effects):
                self.cover[f"{name}:leaders lost"] = self.cover.get(f"{name}:leaders lost", 0) + 1
            if any(e[0] == "message" and e[3] == 2 for e in w.effects):
                self.cover[f"{name}:no target or not allowed"] = self.cover.get(f"{name}:no target or not allowed", 0) + 1
            if any(e[0] == "message" and e[3] == 1 for e in w.effects):
                self.cover[f"{name}:refused by flux"] = self.cover.get(f"{name}:refused by flux", 0) + 1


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
        print(f"{name:12s} {c.counts[name]:6d} cases")
    for name in sorted(c.cover):
        print(f"  reached {name:34s} {c.cover[name]:6d}")
    print(f"mismatches: {len(c.bad)}")
    for e in c.bad[:15]:
        print("  ", e)
    if a.control:
        print("control run: failing is the expected result" if c.bad else "CONTROL DID NOT FAIL")
        return 0 if c.bad else 1
    return 1 if c.bad else 0


if __name__ == "__main__":
    sys.exit(main())
