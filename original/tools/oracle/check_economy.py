# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the colony economy (#68): the original's colony pass against economy.py.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_economy.py SAVE.GAM [SAVE ...]
        [--cases 300] [--seed 1] [--exe PATH] [--stage colony|all] [-v]

For every save: load it into the emulated original (save_state.py), run the original's per-colony step (stage
"colony") or the whole colony pass (stage "all") and the Python model on the same input, and compare every byte of
the colony and player tables. Then repeat with `--cases` random variations of the save (buildings, jobs and races of
the pops, planet values, race picks, government, tax rate, tech applications, leaders and their skills, blockades,
difficulty, events, capital, production queue), so every branch of the formulas is exercised. Exit code 0 only if
all cases match. Mismatches print the colony, the field offsets and both values.
"""
from __future__ import annotations

import argparse
import logging
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import economy as E  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402
from oracle.save_state import SaveState  # noqa: E402

COLONY_STEP = 0xE1D59     # per-colony step before imports
COLONY_PASS = 0xE2B31     # the whole colony pass (all colonies, imports, growth, player sums)
FOOD_SHIPPING, GROWTH, SPECIALTY = 0xDF8F0, 0xE1839, 0xE1E1F
OFFICER_UPKEEP, OFFICER_COST, FAMOUS_BONUS = 0x94A9D, 0x97A2D, 0x9488F   # leader upkeep, hire cost, famous bonus
APPLY_COLONY, APPLY_PRODUCTION = 0xE3F6E, 0xE36DF   # one colony's turn application, its production part
ADD_MSG, REMOVE_BUILDING, DESTROY_COLONY = 0xEF629, 0x145EA, 0xDCDAC   # effect routines (stubbed in the oracle)
ADD_BUILDING, FIX_QUEUE, DELETE_PROD, AUTOBUILD, DELETE_OBSOLETE = 0x13FD9, 0xBAA3B, 0xB206F, 0xD2783, 0xE116F
CAN_BUILD, ADD_SPY, SPY_FLAG = 0xE11BC, 0x10294B, 0x6000000
RNG_STATE = 0x1B1E34
BASE_CACHES = (0x17B568, 0x17B56D, 0x17B572)   # colony keys of the per-race base value caches
log = logging.getLogger("check_economy")

TECHS = (E.TECH_FOOD_ON_BARREN, E.TECH_RESEARCH_PLUS1, E.TECH_INDUSTRY_PLUS1, E.TECH_POLLUTION_X2, E.TECH_TAX_HALF,
        E.TECH_MORALE_LOW_GOV, E.TECH_MORALE_PLUS4, E.TECH_POP_PLUS5, E.TECH_GROWTH_50, E.TECH_GROWTH_25)
PICK_FLAGS = (E.P_LOW_G, E.P_HIGH_G, E.P_WATER_DWELLER, E.P_HALF_UPKEEP, E.P_NO_FOOD, E.P_POLLUTION_PROOF, E.P_TRADE_PICK,
              E.P_FAMOUS, E.P_UNDERGROUND)


def put(buf: bytearray, off: int, fmt: str, v: int) -> None:
    struct.pack_into("<" + fmt, buf, off, v)


def mutate(save: bytes, rng: random.Random) -> bytes:
    """A random but consistent variation of the save (only values the economy reads)."""
    b = bytearray(save)
    g = E.Game.from_save(save)
    nplayers = g.num_players
    live = [c for c in range(g.num_colonies) if g.colonies.u8(c, 0) != 0xFF]
    b[E.DIFFICULTY_OFF] = rng.randrange(5)
    for p in range(nplayers):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        b[po + E.P_GOVERNMENT] = rng.randrange(8)
        b[po + E.P_TAX_PERCENT] = rng.choice((0, 10, 20, 30, 40, 50))
        b[po + E.P_KIND] = rng.choice((100, 100, 0, 1, 2))
        for o in (E.P_FOOD_PICK, E.P_INDUSTRY_PICK, E.P_RESEARCH_PICK, E.P_TAX_PICK):
            b[po + o] = rng.choice((-1, 0, 0, 1, 2, 3)) & 0xFF
        for o in PICK_FLAGS:
            b[po + o] = rng.random() < 0.3
        for a in TECHS:
            b[po + E.P_TECH + a] = rng.choice((0, 1, 3, 3))
        b[po + E.P_GROWTH_PICK] = rng.choice((-50, 0, 0, 50, 100)) & 0xFF
        put(b, po + 0x36, "H", rng.choice((0, 3, 10, 40, 200)))
        put(b, po + 0x40, "h", rng.choice((0, 0, 1, 3)))
        for t in (E.TECH_COMMAND_3, E.TECH_COMMAND_2, E.TECH_COMMAND_1):
            b[po + E.P_TECH + t] = rng.choice((0, 3))
        for r in range(nplayers):
            b[po + 0x62F + r] = rng.random() < 0.3
            b[po + 0x637 + r] = rng.random() < 0.3
            put(b, po + 0x5A4 + 2 * r, "h", rng.randrange(-20, 40))
            put(b, po + 0x5C6 + 2 * r, "h", rng.randrange(-20, 40))
            put(b, po + 0x63F + 2 * r, "h", rng.choice((0, 0, 0, 1, 2, 4)))
            b[po + 0xE57 + r] = rng.randrange(256) if rng.random() < 0.3 else 0
        put(b, po + 0xAE, "h", rng.randrange(-50, 300))
        put(b, po + 0xE78, "I", rng.choice((0, 0, 5, 40)))
        cap = rng.choice(live + [-1])
        put(b, po + E.P_CAPITAL_PLANET, "h", -1 if cap == -1 else g.planet_of(cap))
    for c in live:
        co = E.COLONY_OFF + c * E.COLONY_SIZE
        pl = E.PLANET_OFF + g.planet_of(c) * E.PLANET_SIZE
        st = E.STAR_OFF + g.star_of(c) * E.STAR_SIZE
        owner = b[co]
        if rng.random() < 0.8:
            for bid in range(49):
                b[co + 0x136 + bid] = rng.random() < 0.25
        npop = rng.choice((0, 1, 2, rng.randrange(1, 43), rng.randrange(1, 20)))
        b[co + 0x0A] = npop
        for k in range(42):
            if k >= npop:
                continue
            race = owner if rng.random() < 0.6 else rng.choice(list(range(nplayers)) + [8, 9, 8, 9])
            job = rng.randrange(3)
            flags = (2 if rng.random() < 0.9 else 0) | (4 if rng.random() < 0.2 else 0)
            v = race | (job & 1) << 7 | (job >> 1) << 8 | flags << 8
            put(b, co + 0x0C + 4 * k, "I", v)
        put(b, co + 0x115, "H", rng.choice((0xFFFF, 0xFFFE, 0xFFDB, 0xFFFD, 0xFFDC, 0xFFF9, 5, 0xFF88)))
        b[pl + 5] = rng.randrange(5)
        b[pl + 6] = rng.randrange(3)
        b[pl + 8] = rng.randrange(10)
        b[pl + 0x0A] = rng.randrange(5)
        b[pl + 0x0B] = rng.randrange(4)
        b[pl + 0x0F] = rng.choice((0, 0, 4, 5, 6, 10, 11))
        b[st + 0x2A] = rng.randrange(256) if rng.random() < 0.3 else 0
        b[co + 0x12F] = rng.random() < 0.3
        if rng.random() < 0.5:
            lid = rng.randrange(67)
            b[st + 0x42 + owner] = lid
            lo = E.LEADER_OFF + lid * E.LEADER_SIZE
            b[lo + 0x2A] = rng.randrange(256)
            b[lo + 0x2B] = rng.randrange(256)
            put(b, lo + 0x24, "H", rng.choice((0, 59, 60, 149, 150, 299, 300, 499, 500, 999, 1000, 5000)))
            b[lo + 0x37] = rng.random() < 0.2
            b[lo + 0x3A] = rng.randrange(nplayers)
            b[lo + 0x39] = rng.randrange(4)
            b[lo + 0x27] = rng.randrange(256)
            b[lo + 0x23] = rng.random() < 0.5
            put(b, lo + 0x35, "h", g.star_of(rng.choice(live)))
        else:
            b[st + 0x42 + owner] = 0xFF
    ev = E.EVENT_OFF + E.EVENT_BLACKOUT * E.EVENT_SIZE
    if rng.random() < 0.2:
        b[ev + 1] = rng.randrange(8)
        put(b, ev + 3, "H", g.star_of(rng.choice(live)))
    for k in range(min(g.num_ships, 500)):
        so = E.SHIP_OFF + k * E.SHIP_SIZE
        if rng.random() < 0.1:
            b[so + 0x63] = rng.randrange(nplayers)
            b[so + 0x64] = rng.choice((0, 1, 2, 3, 4, 5, 6))
            b[so + 0x10] = rng.randrange(9)
            b[so + 0x11] = rng.random() < 0.2
            b[so + 0x1A] = rng.randrange(256)
            b[so + 0x80] = rng.random() < 0.2
    for lid in range(E.LEADER_SLOTS):               # officer upkeep inputs (hire value, cost skills, employer)
        lo = E.LEADER_OFF + lid * E.LEADER_SIZE
        if rng.random() < 0.5:
            put(b, lo + 0x32, "H", rng.choice((0, 5, 90, 400, 3000, rng.randrange(65536))))
            put(b, lo + 0x26, "I", rng.choice((0, 0x40, 0x80, 0x100, 0x200, 0x1C0, rng.getrandbits(32))))
            put(b, lo + 0x24, "H", rng.choice((0, 59, 60, 300, 1000, 5000, rng.randrange(65536))))
            if rng.random() < 0.7:
                b[lo + 0x3A] = rng.randrange(nplayers)
                b[lo + 0x39] = rng.randrange(4)
    for rec in (E.EVENT_PLAGUE, E.EVENT_BOOM, 24):
        ev = E.EVENT_OFF + rec * E.EVENT_SIZE
        if rng.random() < 0.3:
            b[ev + 1] = rng.randrange(8)
            put(b, ev + 3, "H", rng.choice(live) if rec != 24 else g.star_of(rng.choice(live)))
    return bytes(b)


def mutate_apply(save: bytes, rng: random.Random) -> bytes:
    """Variation of the inputs of the turn application (growth numbers, accumulators, pops, ground forces ...)."""
    b = bytearray(mutate(save, rng))
    g = E.Game.from_save(bytes(b))
    live = [c for c in range(g.num_colonies) if g.colonies.u8(c, 0) != 0xFF]
    for p in range(g.num_players):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        put(b, po + 0xB0, "h", rng.choice((-30, -1, 0, 0, 1, 40)))
        for o in (0x8B2, 0x8B3):
            b[po + o] = rng.random() < 0.3
        put(b, po + 0x40, "h", rng.choice((0, 0, 1, 2, 5, -1)))
        for n in range(1, 6):
            put(b, po + 0x3E + 4 * n, "I", rng.choice((0, rng.randrange(1 << 32), g.planet_of(rng.choice(live)) << 8)))
    for c in live:
        co = E.COLONY_OFF + c * E.COLONY_SIZE
        npop = b[co + 0x0A]
        owner = b[co]
        for k in range(42):     # random garbage in the unused pop slots (the original leaves them as they are)
            if k >= npop:
                put(b, co + 0x0C + 4 * k, "I", rng.getrandbits(32))
            elif rng.random() < 0.3:    # origin bits, flagged bit, kind 8 / 9 and foreign races
                v = struct.unpack_from("<I", b, co + 0x0C + 4 * k)[0]
                v = v & ~0x470 | rng.randrange(8) << 4 | (0x400 if rng.random() < 0.4 else 0)
                put(b, co + 0x0C + 4 * k, "I", v)
        for r in range(10):
            put(b, co + 0xC8 + 2 * r, "h", rng.choice((0, 0, 0, -1, -400, -1500, 200, 900, 1000, 2500, rng.randrange(-3000, 3000))))
            put(b, co + 0xB4 + 2 * r, "h", rng.choice((0, 0, 100, 999, 1000, -300, -999, rng.randrange(-32768, 32768))))
        b[co + 0x12F] = rng.choice((0, 3, 3, 4, 1))
        b[co + 0x12E] = rng.choice((0, 100, 200, 239, 255, rng.randrange(256)))
        b[co + 0xDC] = rng.choice((0, 5, 255))
        for o in (0x130, 0x132):
            put(b, co + o, "h", rng.choice((0, 1, 2, 3, 8, 20, -1)))
        b[co + 0x134], b[co + 0x135] = rng.randrange(6), rng.randrange(6)
        for o in (0xDD, 0xFC, 0xFD, 0xFE, 0xFF, 0x100, 0x101, 0x102, 0x103, 0xF0):
            b[co + o] = rng.choice((0, 1, 2, 3, 4, 8, 20, rng.randrange(256)))
        put(b, co + 0xE7, "h", rng.choice((-3, 0, 2, 5, 10, 30)))
        put(b, co + 0xE9, "h", rng.choice((-3, 0, 2, 5, 10, 30)))
        put(b, co + 0x115, "H", rng.choice((0xFFFF, 0xFFFD, 0xFFFE, 5, 0xFFF1, 0xFFF9, 0xFFFA, 0xFFFB, 0xFFFC, 0xFFEF,
                                            0xFFF4, 0xFFF5, 0xFFF6, 0xFF9D, 0, rng.randrange(1, 0x31), rng.randrange(1, 0x31),
                                            rng.randrange(1, 0x31))))
        q0 = struct.unpack_from("<H", b, co + 0x115)[0]
        put(b, co + 0x117, "H", rng.choice((0xFFFF, 0xFFFF, 0xFFF6, 7, 0xFFFE) if 0xFFFA <= q0 <= 0xFFFC else
                                           (0xFFFF, 0xFFFF, 7, 0xFFFE)))
        put(b, co + 0x125, "h", rng.choice((0, 10, 100, 500, 1000, 2400, 32767, -50, rng.randrange(-300, 3000))))
        put(b, co + 0x12C, "h", rng.choice((0, 0, 5, 300, -20)))
        b[co + 0x129] = rng.random() < 0.2
        b[co + 0x6] = 0 if rng.random() < 0.9 else 1
        if rng.random() < 0.15:
            b[co + 0x0A] = 0
        if rng.random() < 0.1:
            b[co + 0x0A] = rng.choice((38, 40, 41, 42))
            for k in range(b[co + 0x0A]):
                put(b, co + 0x0C + 4 * k, "I", rng.randrange(8) | 0x200 | rng.randrange(3) << 7 | rng.randrange(8) << 4)
    return bytes(b)


def stub_effects(o: Oracle, production: bool) -> None:
    """Replace routines whose effects lie outside the tables by a bare return (the model lists them in effects)."""
    o.write(ADD_MSG, b"\xC2\x18\x00")
    for a in (REMOVE_BUILDING, DESTROY_COLONY) + ((ADD_BUILDING, FIX_QUEUE, DELETE_PROD, AUTOBUILD, DELETE_OBSOLETE)
                                                 if production else (APPLY_PRODUCTION,)):
        o.write(a, b"\xC3")
    if production:
        o.write(CAN_BUILD, b"\xB0\x01\xC3")
        o.map(SPY_FLAG, b"", 0x1000)       # the spy stub returns this byte (code written later would not be seen
        o.write(ADD_SPY, b"\x0F\xB6\x05" + struct.pack("<I", SPY_FLAG) + b"\xC3")   # by Unicorn's block cache)


def diff_table(name: str, size: int, a: bytes, b: bytes, limit=12) -> list[str]:
    """The records that differ, with their offsets."""
    out = []
    for i in range(0, len(a), size):
        ra, rb = a[i:i + size], b[i:i + size]
        if ra != rb:
            offs = [o for o in range(size) if ra[o] != rb[o]]
            out.append(f"{name} {i // size}: " + ", ".join(f"+{o:#x} orig {ra[o]} model {rb[o]}" for o in offs[:limit]))
    return out


def mutate_leaders(g: "E.Game", rng: random.Random) -> bytes:
    """Random leader records for the officer checks (owner, state, experience, skills, hire value)."""
    ld = g.leaders
    for lid in range(E.LEADER_SLOTS):
        ld.w8(lid, 0x3A, rng.choice([0xFF] + list(range(g.num_players)) * 3))
        ld.w8(lid, 0x39, rng.randrange(4))
        ld.w16(lid, 0x24, rng.choice((0, 59, 60, 149, 150, 299, 300, 499, 500, 999, 1000, 4000, 0xFFF0, rng.randrange(65536))))
        mask = rng.getrandbits(32) if rng.random() < 0.5 else (rng.choice((0x40, 0x80, 0x100, 0x200, 0x1C0, 0)) |
                                                                  rng.getrandbits(32) & rng.choice((0, 0xFFFFFFFF)))
        for k in range(4):
            ld.w8(lid, 0x26 + k, mask >> (8 * k))
        ld.w16(lid, 0x32, rng.choice((0, 1, 7, 50, 120, 400, 900, 3000, 32767, 0x8000, 0xFFFF, rng.randrange(65536))))
    for p in range(g.num_players):
        g.players.w8(p, E.P_FAMOUS, rng.random() < 0.5)
    return bytes(g.leaders.data)


def officer_cases(o: Oracle, st: SaveState, g: "E.Game", rng: random.Random) -> list[str]:
    """Officer hire cost and upkeep of every (player, leader) pair: original routines against the model."""
    st.write_table("leader", mutate_leaders(g, rng))
    st.write_table("player", bytes(g.players.data))
    errs = []
    for p in range(g.num_players):
        for lid in range(E.LEADER_SLOTS):
            for name, addr, fn in (("cost", OFFICER_COST, E.officer_cost), ("upkeep", OFFICER_UPKEEP, E.officer_upkeep)):
                want, got = fn(g, p, lid), E.s16(o.call(addr, eax=p, edx=lid).eax)
                if want != got:
                    errs.append(f"officer {name} player {p} leader {lid}: orig {got} model {want}")
    for p in range(g.num_players):
        want, got = E.famous_bonus(g, p), E.s16(o.call(FAMOUS_BONUS, eax=p).eax)
        if want != got:
            errs.append(f"famous bonus player {p}: orig {got} model {want}")
    return errs


def run_case(o: Oracle, st: SaveState, save: bytes, stage: str, rng: random.Random) -> list[str]:
    """One stage on a save in the original and the model; returns the differences."""
    st.load(save)
    for a in BASE_CACHES:
        o.w32(a, 0)
    g = E.Game.from_save(save)
    if stage in ("colony", "growth"):
        for c in E.live_colonies(g):
            o.call(COLONY_STEP, eax=st.addr("colony", c))
            E.colony_pass(g, c)
    if stage == "growth":
        for p in range(g.num_players):
            o.call(FOOD_SHIPPING, eax=p, edx=0)
            E.food_shipping(g, p)
        for c in E.live_colonies(g):
            o.call(GROWTH, eax=st.addr("colony", c))
            o.call(SPECIALTY, eax=st.addr("colony", c))
            E.population_growth(g, c)
            E.specialty(g, c)
    elif stage in ("apply", "production"):
        seed = rng.getrandbits(32)
        spy = stage == "production" and rng.random() < 0.5
        if stage == "production":     # the spy routine succeeds or fails in this case
            o.write(SPY_FLAG, bytes([spy]))
        g.rng.state = seed
        o.w32(RNG_STATE, seed)
        for c in range(g.num_colonies):
            if g.colonies.i8(c, 0) != -1 and g.colonies.u8(c, 6) == 0:
                o.call(APPLY_COLONY, eax=st.addr("colony", c))
                E.apply_colony_changes(g, c, production=stage == "production", spy_added=spy)
        if o.r32(RNG_STATE) != g.rng.state:
            return [f"rng state orig {o.r32(RNG_STATE):#x} model {g.rng.state:#x}"] + diff_apply(o, st, g)
        return diff_apply(o, st, g)
    elif stage == "officer":
        return officer_cases(o, st, g, rng)
    elif stage == "all":
        o.call(COLONY_PASS, max_insn=50_000_000)
        E.all_colony_calculations(g)
    return diff_apply(o, st, g)


def diff_apply(o: Oracle, st: SaveState, g: "E.Game") -> list[str]:
    """Differences of the colony and player tables."""
    errs = diff_table("colony", E.COLONY_SIZE, st.read_table("colony"), bytes(g.colonies.data))
    errs += diff_table("player", E.PLAYER_SIZE, st.read_table("player"), bytes(g.players.data))
    return errs


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("--cases", type=int, default=300, help="random variations per save")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--stage", choices=("colony", "growth", "all", "officer", "apply", "production"), default="colony")
    ap.add_argument("--control", action="store_true",
                    help="negative control: change one model constant per stage, the check must then fail")
    ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args(argv)
    if a.control:
        E.ASSIMILATION_RATE = (31,) + E.ASSIMILATION_RATE[1:]
        E.FAMOUS_BONUS = {E.SKILL_FAMOUS_A: 610, E.SKILL_FAMOUS_B: 900}
        E.PLANET_MAX_POP_TABLE = (6,) + E.PLANET_MAX_POP_TABLE[1:]
        E.BUILDING_COST = E.BUILDING_COST[:5] + (151,) + E.BUILDING_COST[6:]
    logging.basicConfig(level=logging.INFO if a.verbose else logging.WARNING, format="%(message)s")
    o = Oracle.from_exe(str(a.exe))
    if a.stage in ("apply", "production"):
        stub_effects(o, a.stage == "production")
    st = None
    rng = random.Random(a.seed)
    total = bad = faults = 0
    for path in a.saves:
        base = path.read_bytes()
        if len(base) != E.SAVE_SIZE:
            print(f"skip {path}: {len(base)} bytes")
            continue
        if st is None:
            st = SaveState(o, base)
        for k in range(a.cases + 1):
            save = base if k == 0 else (mutate_apply if a.stage in ("apply", "production") else mutate)(base, rng)
            total += 1
            try:
                errs = run_case(o, st, save, a.stage, rng)
            except OracleError as e:
                faults += 1
                log.warning("%s case %d: original faulted: %s", path.name, k, e)
                continue
            if errs:
                bad += 1
                if bad <= 10:
                    print(f"{path.name} case {k}:")
                    for line in errs[:6]:
                        print("   ", line)
    print(f"stage {a.stage}: {total} cases, {bad} mismatching, {faults} faulted in the original")
    return 1 if bad or faults else 0


if __name__ == "__main__":
    sys.exit(main())
