# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Oracle checks of the ground fight model (original/tools/ground.py, boarding in combat.py, issue #105).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ground.py [--exe PATH] [-n 3000]
        [--seed 1] [--only NAME[,NAME...]] [--control]

Checks: `troops` (0xec15c with the best-technology lookups 0xdc323, 0xdc416, 0xdc449), `setup` (0xec3ce), `round`
(0xec4fe), `board` (0xec767) and `capture` (0xec767 + 0xec4fe + the boarding routine 0x37da8 with its fleet bonuses), `raid` (0x37308; texts,
sounds and the hand-over of the ship are stand-ins). Every check compares all written bytes, the result and the random
state. `--control` plants one deliberate model error per check and must therefore exit 1.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
import combat as C  # noqa: E402
import ground as G  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle import check_combat as K  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402

F_TROOPS, F_SETUP, F_ROUND, F_BOARD = 0xEC15C, 0xEC3CE, 0xEC4FE, 0xEC767
G_LEVEL = 0x191CB0
G_AB10, G_AB12, G_AUTO = 0x18AB10, 0x18AB12, 0x191900
F_TEXT_COPY, F_TEXT_BOX, F_TEXT_BOX_TIMED, F_PARAGRAPH = 0x58F1E, 0xA5EB2, 0xA5EBC, 0x103C5B
F_SOUND, F_FADE, F_REFRESH, F_TAKE = 0x147D7, 0x112C96, 0x2C601, 0x38312
F_ITOA = 0x1288C0
T_ARMOUR_RAW, T_RIFLE_RAW, T_SHIELD_RAW = 0x17763E, 0x14A88, 0x14A9A


def ground_rules_from(o: Oracle) -> G.GroundRules:
    """The ground fight rule tables read from the EXE."""
    r = G.GroundRules()
    for k in range(7):
        r.armour_tech[k] = G.s16(o.r16(T_ARMOUR_RAW + 0xF * k))
        r.armour_a[k] = o.r8(T_ARMOUR_RAW + 0xF * k)
        r.armour_b[k] = o.r8(T_ARMOUR_RAW + 3 + 0xF * k)
    for k in range(6):
        r.rifle_tech[k] = G.s16(o.r16(T_RIFLE_RAW + 3 * k))
        r.rifle_a[k] = o.r8(T_RIFLE_RAW + 3 * k)
        r.rifle_b[k] = o.r8(T_RIFLE_RAW + 2 + 3 * k)
    for k in range(2):
        r.shield_tech[k] = G.s16(o.r16(T_SHIELD_RAW + 3 * k))
        r.shield_a[k] = o.r8(T_SHIELD_RAW + 3 * k)
        r.shield_b[k] = o.r8(T_SHIELD_RAW + 2 + 3 * k)
    r.other_armour_a, r.other_armour_b = o.r8(0x177698), o.r8(0x17769B)
    r.other_rifle_a, r.other_rifle_b = o.r8(0x14A97), o.r8(0x14A99)
    r.other_shield_a, r.other_shield_b = o.r8(0x14A9D), o.r8(0x14A9F)
    return r


def random_players(rules: G.GroundRules, rng: random.Random) -> bytes:
    """Eight random player records; the technology bytes the best-item lookups read are mostly 0 or 3."""
    buf = bytearray(rng.randbytes(8 * C.PLAYER_REC))
    tech = set()
    for k in range(1, 7):
        tech.add(rules.armour_tech[k])
    for k in range(1, 6):
        tech.add(rules.rifle_tech[k])
    tech.add(rules.shield_tech[1])
    for p in range(8):
        base = p * C.PLAYER_REC
        for t in tech:
            buf[base + 0x117 + t] = rng.choice([0, 3, 3, 1, 2])
        for off in (0x120, 0x12F, 0x1A7):
            buf[base + off] = rng.choice([3, 3, 0, rng.randrange(256)])
        for off in (0x8A7, 0x8A9, 0x8AA, 0x8AC):
            buf[base + off] = rng.choice([0, 0, 1, 7, rng.randrange(256)])
        buf[base + 0x28] = rng.choice([0x64, 0x64, 0, rng.randrange(256)])
    return bytes(buf)


class Ground:
    """A bare emulator: player table plus two side blocks."""

    def __init__(self, exe: str) -> None:
        self.o = Oracle.from_exe(exe)
        self.players = self.o.alloc(8 * C.PLAYER_REC)
        self.o.w32(K.P_PLAYERS, self.players)
        self.a = self.o.alloc(0x40)
        self.b = self.o.alloc(0x40)
        self.rules = ground_rules_from(self.o)

    def random_players(self, rng: random.Random) -> bytes:
        return random_players(self.rules, rng)


def _pick_player(rng: random.Random) -> int:
    return rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 14, 255])


def _flip(control: bool, name: str, k: int = 0) -> int:
    """Planted model error (negative control)."""
    return 1 if control else 0


def _random_side(rng: random.Random, small: bool = True) -> bytearray:
    """A random fighting side record."""
    s = bytearray(rng.randbytes(G.BLOCK))
    cls = rng.choice([0, 1, 1, 2, 3, 4])
    s[0x16] = cls
    s[0x17] = rng.randrange(0, 3)
    for k in range(5):
        G._set_w(s, 0xA + 2 * k, rng.choice([0, 0, 1, 2, 3, rng.randrange(0, 8)]))
    for k in range(4):
        s[0x12 + k] = rng.choice([1, 1, 2, 3, 5])
    for k in range(4):
        G._set_w(s, 2 + 2 * k, rng.choice([0, 40, 100, rng.randrange(0, 400), 65500]))
    s[0x16] = cls                       # the hit-point bytes overlap the class byte slot (+0x16 itself is not one of them)
    return s


def check_troops(g: Ground, n: int, rng: random.Random, control: bool):
    """Troop blocks built from a player."""
    bad = []
    out = g.o.alloc(0x20)
    for _ in range(n):
        players = g.random_players(rng)
        g.o.write(g.players, players)
        level = rng.randrange(256)
        g.o.w8(G_LEVEL, level)
        p, flag = _pick_player(rng), rng.choice([0, 1, 2])
        init = rng.randbytes(0x20)
        g.o.write(out, init)
        r = G.GroundRules(**g.rules.__dict__)
        r.level = level + _flip(control, "level")
        want = bytearray(init)
        want[:G.TROOP] = G.troop_block(r, players, p, flag)
        g.o.call(F_TROOPS, eax=p, edx=out, ebx=flag)
        got = g.o.read(out, 0x20)
        if got != bytes(want):
            bad.append((p, flag, level, got.hex(), bytes(want).hex()))
    return n, bad


def check_setup(g: Ground, n: int, rng: random.Random, control: bool):
    """Setting up the two sides."""
    bad = []
    for _ in range(n):
        S = _random_side(rng)
        P = bytearray(rng.randbytes(0x13))
        Q = bytearray(rng.randbytes(0x13)) if rng.random() < 0.85 else None
        for blk in (P, Q):
            if blk is not None:
                for k in (0, 1, 3, 6, 8, 0xA, 0xC):
                    blk[k] = rng.choice([0, 1, 10, 20, rng.randrange(256)])
        S[0x24:0x37] = P
        g.o.write(g.a, bytes(S))
        g.o.write(g.b, bytes(Q) if Q is not None else bytes(0x13))
        want = bytearray(S)
        G.side_setup(want, bytes(S[0x24:0x37]), Q)
        if control:
            want[0x12] ^= 1
        g.o.call(F_SETUP, eax=g.a, edx=g.a + 0x24, ebx=(g.b if Q is not None else 0))
        got = g.o.read(g.a, G.BLOCK)
        if got != bytes(want):
            k = next(i for i in range(G.BLOCK) if got[i] != want[i])
            bad.append((S.hex(), None if Q is None else Q.hex(), k, got[k], want[k]))
    return n, bad


def check_round(g: Ground, n: int, rng: random.Random, control: bool):
    """One round of the ground fight."""
    bad = []
    for _ in range(n):
        A, B = _random_side(rng), _random_side(rng)
        st = rng.getrandbits(32)
        g.o.write(g.a, bytes(A))
        g.o.write(g.b, bytes(B))
        g.o.w32(K.G_RNG, st)
        rg = Moo2Rng(st)
        wa, wb = bytearray(A), bytearray(B)
        G.round_(rg.rnd if not control else (lambda m: rg.rnd(m) % m + 1), wa, wb)
        g.o.call(F_ROUND, eax=g.a, edx=g.b)
        ga, gb = g.o.read(g.a, G.BLOCK), g.o.read(g.b, G.BLOCK)
        if ga != bytes(wa) or gb != bytes(wb) or g.o.r32(K.G_RNG) != rg.state:
            bad.append((A.hex(), B.hex(), st))
    return n, bad


def check_board(g: Ground, n: int, rng: random.Random, control: bool):
    """The set-up of both sides from the players."""
    bad = []
    for _ in range(n):
        players = g.random_players(rng)
        g.o.write(g.players, players)
        level = rng.randrange(256)
        g.o.w8(G_LEVEL, level)
        pa, pb = _pick_player(rng), _pick_player(rng)
        ca, cb = rng.randrange(-3, 40), rng.randrange(0, 40)
        ba, bb = rng.choice([0, 5, 10, 45, rng.randrange(-20, 100)]), rng.choice([0, 15, 20, 62, rng.randrange(-20, 100)])
        g.o.write(g.a, rng.randbytes(0x40))
        g.o.write(g.b, rng.randbytes(0x40))
        r = G.GroundRules(**g.rules.__dict__)
        r.level = level
        wa, wb = G.board_setup(r, players, pa, ca, ba, pb, cb, bb)
        if control:
            wb[0x13] = (wb[0x13] + 1) & 0xFF
        g.o.call(F_BOARD, eax=pa, edx=ca, ebx=ba, ecx=pb, stack=(cb, bb, g.a, g.b))
        ga, gb = g.o.read(g.a, G.BLOCK), g.o.read(g.b, G.BLOCK)
        if ga != bytes(wa) or gb != bytes(wb):
            bad.append((pa, pb, ca, cb, ba, bb, ga.hex(), bytes(wa).hex()))
    return n, bad


def _ui_standins(o: Oracle) -> None:
    """Texts, sounds and the screen: no-ops (text buffers get an empty string, number text "0")."""
    o.replace(F_TEXT_COPY, lambda o_, r: o_.w8(r["edx"], 0))
    o.replace(F_ITOA, lambda o_, r: (o_.w8(r["edx"], 0x30), o_.w8(r["edx"] + 1, 0)) and None)
    o.replace(F_TEXT_BOX, lambda o_, r: None)
    o.replace(F_TEXT_BOX_TIMED, lambda o_, r: None)
    o.replace(F_PARAGRAPH, lambda o_, r: None, ret_pop=0)
    o.replace(F_SOUND, lambda o_, r: 0)
    o.replace(F_FADE, lambda o_, r: None)
    o.replace(F_REFRESH, lambda o_, r: None)


def _boarding_prep(w: K.World, rng: random.Random, level: int, control: bool, a: int, t: int, n_models: list):
    """Random boarding state: players, leaders, ships with short names; the hand-over / destruction calls of the model
    are appended to `mlog`."""
    def prep(b):
        b.ground_rules = G.GroundRules(**w.ground.__dict__)
        b.ground_rules.level = level + (1 if control else 0)
        b.player_buf[:] = random_players(w.ground, rng)
        for lead in b.leaders:
            lead.skills_c = rng.choice([0, 4, 8, 12, 0x40, rng.randrange(256)])
            lead.skills_a = rng.choice([0, 1, 2, 3, 0x10, rng.randrange(256)])
            lead.skills_b = rng.choice([0, 0x10, 0x20, 0x30, 0x40, rng.randrange(256)])
        for s_ in b.ships:
            s_.owner = rng.choice([0, 0, 1, 2, 8, 9])
            s_.marines = rng.choice([0, 1, 2, 3, 5, 8, 15, rng.randrange(256)])
            s_.leader = rng.choice([-1, -1, rng.randrange(K.N_LEADERS)])
            s_.removed = rng.choice([0, 0, 0, 1])
            s_.departed = rng.choice([0, 0, 0, 1])
            s_.crew_level = rng.randrange(5)
            for k in range(5):
                s_.specials[k] = rng.getrandbits(8)
                s_.damaged_specials[k] = rng.getrandbits(8) & rng.getrandbits(8)
            s_.drive_hp = rng.choice([0, rng.randrange(0, 20)])
            s_.computer_hp = rng.choice([0, rng.randrange(0, 20)])
            s_.shield_hp = rng.choice([0, rng.randrange(0, 20)])
            for k in range(8):
                s_.weapon_hp[k] = rng.choice([0, 0, rng.randrange(0, 40)])
                s_.special_hp[k] = rng.choice([0, 0, rng.randrange(0, 40)])
                s_.weapon_unit_hp[k] = rng.randrange(1, 10)
            s_.armour = rng.choice([0, rng.randrange(0, 80)])
            s_.structure_max = rng.randrange(1, 300)
            s_.structure_damage = rng.randrange(0, s_.structure_max)
        for q in b.players:
            q.control = rng.choice([0x64, 0x64, 0, rng.randrange(256)])
        for k in range(K.N_SHIPS):          # short, terminated ship names (the text routines copy them)
            b.buf[k * C.SHIP_REC:k * C.SHIP_REC + 0x1E] = (b"ship" + bytes([65 + k])).ljust(0x1E, b"\0")
        b.attacker_player = rng.choice([0, 1, 2, 8])
        b.extra = {G_AB10: (2, rng.choice([0, 0, 1])), G_AB12: (2, rng.choice([0, 0, 1])),
                   G_AUTO: (2, rng.choice([0, 0, 1])), K.G_DRAW_EFFECTS: (2, 0)}
    return prep


def check_capture(w: K.World, n: int, rng: random.Random, control: bool):
    """0x37da8: the boarding fight with the real fleet bonus routines 0x35fda / 0x360aa, the special lookup 0x4b0d3, the
    ground routines and the random number routine; the hand-over of the ship 0x38312, texts, sounds and the screen are
    stand-ins (the call 0x38312 is compared)."""
    bad = []
    o = w.o
    log: list = []
    mlog: list = []
    w.ground = ground_rules_from(o)
    _ui_standins(o)
    o.replace(F_TAKE, lambda o_, r: log.append(("take", C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"]))))
    for _ in range(n):
        a, t = rng.randrange(1, K.N_SHIPS), rng.randrange(1, K.N_SHIPS)
        boarders = rng.choice([0, 1, 2, 3, 5, rng.randrange(-2, 30)])
        x, y = rng.randrange(0, 20), rng.randrange(0, 20)
        level = rng.randrange(256)
        base = _boarding_prep(w, rng, level, control, a, t, [])

        def prep(b):
            log.clear()
            mlog.clear()
            base(b)
            b.take_ship = lambda t_, x_, y_, flag: mlog.append(("take", t_, x_, y_, flag))

        def model(b):
            b.resolve_capture(a, t, boarders, x, y)
            return tuple(mlog)

        def emu(b):
            o.w8(G_LEVEL, level)
            o.call(K.F_CAPTURE, eax=a, edx=t, ebx=boarders, ecx=x, stack=(y,))
            return tuple(log)
        r = K._state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((a, t, boarders, x, y, level, r))
    return n, bad


def check_raid(w: K.World, n: int, rng: random.Random, control: bool):
    """0x37308: a raid with the real ground routines, fleet bonuses, crew bonus 0x35cad, part choice 0x384a8, weighted
    choice, internal damage 0x35251 and the death test 0x3897a; texts, sounds and the destruction call 0x39e15 are
    stand-ins (the destruction call is compared)."""
    bad = []
    o = w.o
    log: list = []
    mlog: list = []
    w.ground = ground_rules_from(o)
    _ui_standins(o)
    ptr = o.alloc(8)

    def destroy_emu(o_, r):
        t_ = C.s16(r["eax"])
        s_ = w.ships + t_ * C.SHIP_REC
        log.append(("destroy", t_, C.s16(r["edx"]) == o_.r8(s_ + 0x21) * 20, C.s16(r["ebx"]) == o_.r8(s_ + 0x22) * 20,
                    C.s16(r["ecx"])))
    o.replace(K.F_DESTROY_SHIP, destroy_emu)
    for _ in range(n):
        a, t = rng.randrange(1, K.N_SHIPS), rng.randrange(1, K.N_SHIPS)
        raiders = rng.choice([0, 1, 2, 3, 5, 8, rng.randrange(-2, 30)])
        level = rng.randrange(256)
        base = _boarding_prep(w, rng, level, control, a, t, [])
        result = {}

        def prep(b):
            log.clear()
            mlog.clear()
            base(b)
            b.destroy_ship = lambda t_, how: mlog.append(("destroy", t_, True, True, how))

        def model(b):
            result["m"] = b.resolve_raid(a, t, raiders)
            return tuple(mlog), result["m"] & 0xFFFF

        def emu(b):
            o.w8(G_LEVEL, level)
            o.w16(ptr, raiders)
            o.call(K.F_RAID, eax=a, edx=t, ebx=ptr)
            return tuple(log), o.r16(ptr)
        r = K._state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((a, t, raiders, level, r))
    return n, bad


CHECKS = {"troops": ("g", check_troops), "setup": ("g", check_setup), "round": ("g", check_round),
          "board": ("g", check_board), "capture": ("w", check_capture), "raid": ("w", check_raid)}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", default=str(default_exe()))
    ap.add_argument("-n", "--count", type=int, default=3000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true", help="plant a model error: every check must fail")
    a = ap.parse_args(argv)
    names = [x for x in a.only.split(",") if x] or list(CHECKS)
    failed = 0
    for name in names:
        kind, fn = CHECKS[name]
        env = Ground(a.exe) if kind == "g" else K.World(a.exe)
        rng = random.Random(f"{a.seed}:{name}")
        try:
            total, bad = fn(env, a.count, rng, a.control)
        except OracleError as e:
            total, bad = 0, [("original faulted", str(e))]
        failed += len(bad)
        print(f"{name:10s} {total:6d} cases, {len(bad)} mismatches")
        for x in bad[:3]:
            print("   MISMATCH", x)
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
