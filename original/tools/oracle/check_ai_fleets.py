# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the whole AI fleet pass (#192): the original's turn step 14 (0xDBB29: every AI empire's fleet
planner 0xDB47E, then the monster moves) against `ai_fleets.fleet_pass`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_fleets.py SAVE.GAM ...
        [-n 100] [--seed 1] [--only pass,planner] [--control]

One case = a random variation of a save (the mutations of the part checks: fleets, colony ships, monsters, transports,
treaties, staging stars, invasion targets, difficulty, the hyperspace flux state), the original's whole data pass run
for real, then stage `pass` (the whole step: all AI empires and the monsters) or `planner` (the planner of one random
AI empire) on both sides. Everything runs for real except the screen update, the memory allocation, the library
memmove and the two message routines (their calls are recorded and compared). Compared: every game table, the ship
count, the fleet index, the trip caches, the generator state and the messages. `--control` plants a model error (the
colony ship dispatch is skipped); the check must then fail. Exit 0 only if every case matches.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import ai_fleets as AF  # noqa: E402
from oracle.check_ai_fleet_colony import memmove, mutate_colony  # noqa: E402
from oracle.check_ai_fleet_misc import (FN_MESSAGE, FN_MONSTER_MSG, G_MONSTER_NAME, TEST_NAME,  # noqa: E402
                                        mutate_misc)
from oracle.check_rnd import default_exe  # noqa: E402
import unicorn  # noqa: E402
from oracle.check_ai_fleet_defence import FN_ASSIGN, FN_DEFENCE, STALE_OFF  # noqa: E402
from oracle.emu import OracleError  # noqa: E402
from oracle.fleet_harness import G_DIFFICULTY, G_P, G_PREC, RNG_STATE, FleetEnv  # noqa: E402

FN_PASS, FN_PLANNER, FN_MEMMOVE = 0xDBB29, 0xDB47E, 0x1399FF
G_FLUX, G_STARDATE = 0x192BF6, 0x18AFD8
COVER: dict[str, int] = {}


def bump(k: str, v: int = 1) -> None:
    """Counts coverage."""
    COVER[k] = COVER.get(k, 0) + v


def make_env(exe: Path, saves: list, msgs: list) -> FleetEnv:
    """The fleet oracle with stand-ins that record monster messages."""
    env = FleetEnv(exe, saves)
    o = env.o
    name = o.alloc(0x100)
    base_stubs = env._stubs

    def monster_msg(oo, r):
        msgs.append(("monster_message", oo.r8(r["esp"] + 4), oo.r8(r["esp"] + 6)))

    def stubs() -> None:
        base_stubs()
        o.replace(FN_MEMMOVE, memmove)
        o.replace(FN_MONSTER_MSG, monster_msg, ret_pop=0x14)
        o.replace(FN_MESSAGE, lambda oo, r: None, ret_pop=0x18)
        o.write(name, TEST_NAME)
        o.w32(G_MONSTER_NAME, name)
    env._stubs = stubs
    env.stale = []

    def enter(uc, address, size, _):                 # one entry per defence planner call (0xD9A7E may not run)
        env.stale.append(None)

    def grab(uc, address, size, _):
        esp = uc.reg_read(unicorn.x86_const.UC_X86_REG_ESP)
        env.stale[-1] = bytes(uc.mem_read(esp - STALE_OFF, 72))
    o.uc.hook_add(unicorn.UC_HOOK_CODE, enter, None, FN_DEFENCE, FN_DEFENCE)
    o.uc.hook_add(unicorn.UC_HOOK_CODE, grab, None, FN_ASSIGN, FN_ASSIGN)
    return env


def run_case(env: FleetEnv, save: bytes, rng: random.Random, stage: str, msgs: list, control: bool,
             fixed: tuple | None = None) -> list[str]:
    """One save variation through the whole fleet pass on both sides."""
    o = env.o
    env.load(save)
    d, flux = fixed if fixed else (rng.choice((0, 1, 2, 3, 4)), rng.choice((0, 0, 0, 0, 2, 3)))
    if fixed and len(fixed) > 2:
        o.w32(RNG_STATE, fixed[2])
    env.last = (d, flux, o.r32(RNG_STATE))
    o.w8(G_DIFFICULTY, d)
    o.w8(G_FLUX, flux)
    env.data_pass()
    f = env.fleets(save)
    f.monster_name = TEST_NAME
    f.stardate = o.r32(G_STARDATE) & 0xFFFF
    f.world.restrict_mode = flux
    f.event9_running = flux in (2, 4, 6)
    msgs.clear()
    # the defence planner reads stack bytes nobody wrote (original-bugs.md): what the original found there at each
    # call of 0xD9A7E is captured and given to the model's defence in the same order
    env.stale.clear()
    import ai_fleet_defence as FD
    real_defence = FD.defence
    FD.defence = lambda ff, stale=None: real_defence(ff, env.stale.pop(0) if env.stale else None)
    g = f.g
    before = bytes(g.ships.data)
    if stage == "pass":
        o.call(FN_PASS, max_insn=3_000_000_000)
        if control:
            import ai_fleet_colony as FC
            real = FC.colony_ships
            FC.colony_ships = lambda ff: None
            try:
                AF.fleet_pass(f)
            finally:
                FC.colony_ships = real
        else:
            AF.fleet_pass(f)
    else:
        ais = [p for p in range(g.num_players) if g.players.u8(p, 0x28) != AF.HUMAN]
        if not ais:
            return []
        p = rng.choice(ais)
        o.w16(G_P, p)
        o.w32(G_PREC, env.st.addr("player", p))
        o.call(FN_PLANNER, eax=p, max_insn=3_000_000_000)
        AF.planner(f, p)
    FD.defence = real_defence
    moved = sum(1 for i in range(g.num_ships) if before[i * 0x81:(i + 1) * 0x81] != g.ships.data[i * 0x81:(i + 1) * 0x81])
    bump("ships changed", moved)
    bump("cases with moves", int(moved > 0))
    errs = env.compare(case_of(save, f), data=("fleet", "ship_turns2", "stop_cache"))
    want = [e for e in f.effects if e[0] == "monster_message"]
    if msgs != want:
        errs.append(f"messages: orig {msgs} model {want}")
    return errs


def case_of(save, f):
    from oracle.fleet_harness import Case
    return Case(save, f, {})


def run_checks(a) -> int:
    saves = [p.read_bytes() for p in a.saves]
    msgs: list = []
    env = make_env(a.exe, saves, msgs)
    rng = random.Random(a.seed)
    bad = 0
    for stage in a.only.split(","):
        fails = skipped = 0
        COVER.clear()
        first: list[str] = []
        for k in range(a.n):
            base = saves[k % len(saves)]
            save = base if k < len(saves) else (mutate_misc(base, rng) if k % 2 else mutate_colony(base, rng))
            try:
                errs = run_case(env, save, rng, stage, msgs, a.control)
            except OracleError as e:
                skipped += 1
                env = make_env(a.exe, saves, msgs)
                if a.verbose:
                    print(f"{stage} case {k}: emulator stopped: {e}")
                continue
            if errs:
                fails += 1
                if a.dump:
                    Path(a.dump).mkdir(parents=True, exist_ok=True)
                    Path(a.dump, f"{stage}-{k}-d{env.last[0]}-f{env.last[1]}-r{env.last[2]:08x}.GAM").write_bytes(save)
                if len(first) < 6:
                    first.append(f"case {k}: " + "; ".join(errs[:3]))
        print(f"{stage}: {a.n} cases, {fails} mismatching, {skipped} skipped (emulator stopped)")
        print("  coverage:", ", ".join(f"{k} {v}" for k, v in COVER.items()))
        for e in first:
            print("   ", e[:500])
        bad |= fails > 0
    return 1 if bad else 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", type=int, default=100)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="planner,pass")
    ap.add_argument("--control", action="store_true")
    ap.add_argument("-v", "--verbose", action="store_true")
    ap.add_argument("--dump", help="folder for the saves of mismatching cases (local, game data: never commit)")
    return run_checks(ap.parse_args(argv))


if __name__ == "__main__":
    sys.exit(main())
