# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Shared set-up of the fleet planner checks (#192): a save variation in the emulator, the original's whole AI data pass
run for real (only the screen update and the memory allocation are stand-ins), and the model state built from the
emulator's memory afterwards, so a check can run one planner routine on both sides and compare every table.

    env = FleetEnv(exe, saves)
    case = env.case(save_bytes, rng)            # loads, runs the real data pass, returns a model `Fleets`
    env.o.call(0xDB47E, eax=p)                  # the original's routine
    AF.planner(case.f, p)                       # the model
    errs = env.compare(case)                    # every game table, the planner globals, the generator state

Nothing of the game leaves the process (results are numbers and table offsets).
"""
from __future__ import annotations

import random
import struct
import sys
from dataclasses import dataclass
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import ai_fleets as AF  # noqa: E402
import ai_power as PW  # noqa: E402
import combat_rules  # noqa: E402
import economy as E  # noqa: E402
import ship_design as S  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.check_ai_colonies import patch_segment_ops  # noqa: E402
from oracle.emu import Oracle  # noqa: E402
from oracle.save_state import TABLES, SaveState  # noqa: E402

FN_DATA_PASS, FN_PLANNER, FN_FLEET_PASS = 0xD3D34, 0xDB47E, 0xDBB29
FN_ALLOC, FN_FRAME, FN_FRAME2, FN_HEAP_RESET, FN_SURRENDER = 0x110D3C, 0xFE8BE, 0xFE8BD, 0x1112EC, 0xE4AB3
RNG_STATE = 0x1B1E34
G_DIFFICULTY, G_TACTICAL, G_PLANETS, G_STARDATE, G_NEB_COUNT = 0x191CB0, 0x191CB4, 0x1919A2, 0x18AFD8, 0x191F0D
G_BASE_WORTH, G_WORTH = 0x17B554, 0x17B558
G_P, G_PREC, G_COLONISABLE, G_COLONISABLE_N, G_MARKS, G_MONSTERS = 0x1A224C, 0x1A2248, 0x1A2244, 0x1A224E, 0x1A2240, 0x1A223C
FILE_OFF = {"colony": E.COLONY_OFF, "planet": E.PLANET_OFF, "star": E.STAR_OFF, "leader": E.LEADER_OFF,
            "player": E.PLAYER_OFF, "ship": E.SHIP_OFF}
# the segment register moves of the library memmove (0x1399FF, used by the planner's list removals): the emulator's flat
# segments need none of them
MEMMOVE_SEGMENT_OPS = ((0x139A17, 2), (0x139A1A, 1), (0x139A1B, 2), (0x139A2C, 1), (0x139A36, 2), (0x139A38, 1),
                       (0x139A39, 2), (0x139A47, 1))
COUNT_OFF = {"colony": E.COUNT_COLONIES, "player": E.COUNT_PLAYERS, "ship": E.COUNT_SHIPS, "star": E.COUNT_STARS}


def put(b: bytearray, off: int, fmt: str, v: int) -> None:
    struct.pack_into("<" + fmt, b, off, v)


@dataclass
class Case:
    """One prepared case: the save, the model's fleet state and the stand-in call counts."""
    save: bytes
    f: "AF.Fleets"
    calls: dict


class FleetEnv:
    """The oracle set up once for many fleet planner cases."""
    def __init__(self, exe: str, saves: list[bytes], tactical_off: int | None = None):
        self.o = Oracle.from_exe(str(exe))
        patch_segment_ops(self.o)
        for addr, n in MEMMOVE_SEGMENT_OPS:
            self.o.write(addr, b"\x90" * n)
        self.saves = saves
        self.st = SaveState(self.o, saves[0])
        self.o._heap = self.st.nebula + 0x10000
        self.pool = [self.o.alloc(0x30000) for _ in range(30)]
        self.rules = S.read_rules()
        self.crew = [list(r) for r in combat_rules.parse_tables()["combat.crew"]]
        self.tactical_off = tactical_off
        self.calls: dict = {}

    # ---- the emulator side ----
    def _stubs(self) -> None:
        o, allocs = self.o, []

        def alloc(oo, r):
            a = self.pool[len(allocs)]
            allocs.append(a)
            oo.write(a, bytes(0x30000))
            return a

        def count(name):
            def fn(oo, r):
                self.calls[name] = self.calls.get(name, 0) + 1
            return fn
        o.replace(FN_ALLOC, alloc)
        for a in (FN_FRAME, FN_FRAME2, FN_HEAP_RESET):
            o.replace(a, lambda oo, r: None)
        o.replace(FN_SURRENDER, count("surrender"))

    def load(self, save: bytes) -> None:
        """Loads a save and resets what a save does not hold."""
        o = self.o
        self.st.load(save)
        o.w8(G_NEB_COUNT, 0)                      # no nebula pictures (they are not in a save)
        if self.tactical_off is not None:
            o.w8(G_TACTICAL, self.tactical_off)
        self.calls = {}
        self._stubs()

    def data_pass(self) -> None:
        """Runs the original's whole AI data pass."""
        self.o.call(FN_DATA_PASS, max_insn=3_000_000_000)

    def read_data(self) -> "AF.FleetData":
        """The AI data tables the original built, as the model's object."""
        o = self.o
        fd = AF.FleetData()
        for name, gaddr, size in AF.DATA_TABLES:
            if o.r32(gaddr):                      # 0 before the first data pass (the model's zero table stays)
                fd.t[name] = bytearray(o.read(o.r32(gaddr), size))
        fd.ship_list_count = o.r16(AF.G_SHIP_LIST_COUNT)
        return fd

    def game(self, save: bytes) -> "E.Game":
        """The model's game from the emulator's current tables (the save's other parts unchanged)."""
        b = bytearray(save)
        for name in FILE_OFF:
            b[FILE_OFF[name]:FILE_OFF[name] + TABLES[name][1] * TABLES[name][2]] = self.st.read_table(name)
        for name, off in COUNT_OFF.items():
            put(b, off, "H", self.o.r16(TABLES[name][4]))
        g = E.Game.from_save(bytes(b))
        g.rng = Moo2Rng(self.o.r32(RNG_STATE))
        return g

    def fleets(self, save: bytes) -> "AF.Fleets":
        """The model's fleet planner state from the emulated memory."""
        o = self.o
        g = self.game(save)
        fd = self.read_data()
        tac = o.r8(G_TACTICAL)
        pw = PW.PowerWorld(g, self.rules, self.crew, tac)
        def table(gaddr: int) -> bytes:
            return o.read(o.r32(gaddr), 8 * 0x2D0) if o.r32(gaddr) else bytes(8 * 0x2D0)
        f = AF.Fleets(g, fd, pw, difficulty=o.r8(G_DIFFICULTY), num_planets=o.r16(G_PLANETS),
                      base_worth=table(G_BASE_WORTH), worth=table(G_WORTH))
        return f

    def case(self, save: bytes) -> Case:
        """Loads the save, runs the data pass and returns the case."""
        self.load(save)
        self.data_pass()
        return Case(save, self.fleets(save), dict(self.calls))

    # ---- comparison ----
    def compare(self, case: Case, tables=("ship", "player", "star", "colony", "planet", "leader"),
                data=("fleet",)) -> list[str]:
        g, o, errs = case.f.g, self.o, []
        mine = {"ship": g.ships, "player": g.players, "star": g.stars, "colony": g.colonies, "planet": g.planets,
                "leader": g.leaders}
        for name in tables:
            got, want = self.st.read_table(name), bytes(mine[name].data)
            size = TABLES[name][1]
            if got != want[:len(got)]:
                i = next(k for k in range(len(got)) if got[k] != want[k])
                errs.append(f"{name} {i // size} +{i % size:#x}: orig {got[i]:#x} model {want[i]:#x}")
        cnt = o.r16(TABLES["ship"][4])
        if cnt != g.num_ships:
            errs.append(f"ship count: orig {cnt} model {g.num_ships}")
        fd = case.f.fd
        for name, gaddr, size in AF.DATA_TABLES:
            if name not in data:
                continue
            got = o.read(o.r32(gaddr), size)
            if got != bytes(fd.t[name]):
                i = next(k for k in range(size) if got[k] != fd.t[name][k])
                errs.append(f"data {name} at {i:#x}: orig {got[i]:#x} model {fd.t[name][i]:#x}")
        if o.r32(RNG_STATE) != g.rng.state:
            errs.append(f"generator: orig {o.r32(RNG_STATE):#x} model {g.rng.state:#x}")
        return errs


def mutate_fleets(save: bytes, rng: random.Random) -> bytes:
    """Random variation of what the fleet planner reads: treaties and contacts, war flags, ship places, modes and
    missions (+0x7F), colony ships, the staging star, the invasion target."""
    b = bytearray(save)
    g = E.Game.from_save(save)
    n, ns, nst = g.num_players, g.num_ships, g.num_stars
    for p in range(n):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        for r in range(n):
            if r == p:
                continue
            b[po + 0x584 + r] = rng.random() < 0.7
            b[po + 0x627 + r] = rng.choice((0, 1, 2, 3, 4, 4, 5, 6))
            b[po + 0x80E + r] = rng.random() < 0.15
            b[po + 0x62F + r] = rng.random() < 0.1
            b[po + 0x637 + r] = rng.random() < 0.1
        if rng.random() < 0.3:
            b[po + 0x59E] = rng.randrange(nst)
        if rng.random() < 0.3:
            put(b, po + 0x7C7, "h", rng.choice((-1, rng.randrange(max(1, struct.unpack_from("<H", save, 0x162E7)[0])))))
            b[po + 0x7CA] = rng.randrange(n)
    for i in range(ns):
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        if b[so + 0x64] >= 3:                      # only living ships move
            continue
        r = rng.random()
        if r < 0.1:
            b[so + 0x64] = 1
            put(b, so + 0x65, "h", 500 + rng.randrange(nst))
            b[so + 0x6D] = rng.choice((1, 2, 3, 5, 9, 12))
        elif r < 0.3:
            b[so + 0x64] = 0
            s = rng.randrange(nst)
            put(b, so + 0x65, "h", s)
            put(b, so + 0x67, "h", struct.unpack_from("<h", b, E.STAR_OFF + s * E.STAR_SIZE + 0xF)[0])
            put(b, so + 0x69, "h", struct.unpack_from("<h", b, E.STAR_OFF + s * E.STAR_SIZE + 0x11)[0])
        if rng.random() < 0.2:
            b[so + 0x7F] = rng.choice((0, 1, 2, 4, 5, 6))
    return bytes(b)
