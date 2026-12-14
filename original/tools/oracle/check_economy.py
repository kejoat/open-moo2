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
BASE_CACHES = (0x17B568, 0x17B56D, 0x17B572)   # colony keys of the per-race base value caches
log = logging.getLogger("check_economy")

APPS = (E.APP_FOOD_ON_BARREN, E.APP_RESEARCH_PLUS1, E.APP_INDUSTRY_PLUS1, E.APP_POLLUTION_X2, E.APP_TAX_HALF,
        E.APP_MORALE_LOW_GOV, E.APP_MORALE_PLUS4, E.APP_POP_PLUS5, E.APP_GROWTH_50, E.APP_GROWTH_25)
PICK_FLAGS = (E.P_LOW_G, E.P_HIGH_G, E.P_AQUATIC, E.P_HALF_UPKEEP, E.P_NO_FOOD, E.P_TOLERANT, E.P_TRADE_PICK,
              E.P_FAMOUS, E.P_SUBTERRANEAN)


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
        for a in APPS:
            b[po + E.P_TECH_APP + a] = rng.choice((0, 1, 3, 3))
        b[po + E.P_GROWTH_PICK] = rng.choice((-50, 0, 0, 50, 100)) & 0xFF
        put(b, po + 0x36, "H", rng.choice((0, 3, 10, 40, 200)))
        put(b, po + 0x40, "h", rng.choice((0, 0, 1, 3)))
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
        else:
            b[st + 0x42 + owner] = 0xFF
    ev = E.EVENT_OFF + E.EVENT_BLACKOUT * E.EVENT_SIZE
    if rng.random() < 0.2:
        b[ev + 1] = rng.randrange(8)
        put(b, ev + 3, "H", g.star_of(rng.choice(live)))
    for rec in (E.EVENT_PLAGUE, E.EVENT_BOOM):
        ev = E.EVENT_OFF + rec * E.EVENT_SIZE
        if rng.random() < 0.3:
            b[ev + 1] = rng.randrange(8)
            put(b, ev + 3, "H", rng.choice(live))
    return bytes(b)


def diff_table(name: str, size: int, a: bytes, b: bytes, limit=12) -> list[str]:
    out = []
    for i in range(0, len(a), size):
        ra, rb = a[i:i + size], b[i:i + size]
        if ra != rb:
            offs = [o for o in range(size) if ra[o] != rb[o]]
            out.append(f"{name} {i // size}: " + ", ".join(f"+{o:#x} orig {ra[o]} model {rb[o]}" for o in offs[:limit]))
    return out


def run_case(o: Oracle, st: SaveState, save: bytes, stage: str) -> list[str]:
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
    elif stage == "all":
        o.call(COLONY_PASS, max_insn=50_000_000)
        E.all_colony_calculations(g)
    errs = diff_table("colony", E.COLONY_SIZE, st.read_table("colony"), bytes(g.colonies.data))
    errs += diff_table("player", E.PLAYER_SIZE, st.read_table("player"), bytes(g.players.data))
    return errs


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("--cases", type=int, default=300, help="random variations per save")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--stage", choices=("colony", "growth", "all"), default="colony")
    ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.INFO if a.verbose else logging.WARNING, format="%(message)s")
    o = Oracle.from_exe(str(a.exe))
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
            save = base if k == 0 else mutate(base, rng)
            total += 1
            try:
                errs = run_case(o, st, save, a.stage)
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
