# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Oracle checks of the stack routines of the combat model (original/tools/combat.py, issue #105 part 4b).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_stacks.py [--exe PATH] [-n 3000]
        [--seed 1] [--only NAME[,NAME...]] [--control]

Checks: `launch` (0x3c892: a ship launches a missile, torpedo or fighter stack: record fill, merge with an equal stack),
`move` (0x3ceb7: flight of a stack, followers, clamp, fuel death), `kill` (0x3bc80 with the retarget routine 0x3ddd8 for
real), `retarget` (0x3ddd8 alone) and `coords` (0x3bf72: the formation points of a launch). Every check compares all
written bytes (ship, stack, player and leader tables), the result, the random state and the call lists of the
stand-ins (resolve 0x3d2df, launch animation, facing atan2 0x3f5f1, ship centre 0x49ed1, legal-target 0x389e8, defence mask 0x3a142,
range 0x28836). The 300-record stack table of the original is mapped in full. `--control` plants one model error per
check and must exit 1.
"""
from __future__ import annotations

import argparse
import logging
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
import combat as C  # noqa: E402
from oracle import check_combat as K  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import OracleError  # noqa: E402

N_STACKS = 300
F_LAUNCH, F_MOVE, F_RETARGET, F_KILL, F_COORDS = 0x3C892, 0x3CEB7, 0x3DDD8, 0x3BC80, 0x3BF72
F_FACING16, F_FX, F_LEGAL, F_DEFENCES, F_RANGE_STACK, F_CENTER = 0x3F5F1, 0xAF37E, 0x389E8, 0x3A142, 0x28836, 0x49ED1
T_HIT_RADIUS, T_FORMATION = 0x175881, 0x3B83D
G_COMBAT_INIT, G_SUPER_FAST, G_STARDATE = 0x175853, 0x1918E0, 0x18AFD8
CONTROL = {"on": False}


def facing16(x1, y1, x2, y2) -> int:
    """Stand-in for the atan2 facing: any fixed function of the four coordinates (the real one needs no check here)."""
    return (C.s16(x1) * 3 + C.s16(y1) * 5 + C.s16(x2) * 7 + C.s16(y2) * 11) % 16


def center(i: int) -> tuple[int, int]:
    return (i * 3) % 7 - 2, (i * 5) % 11 - 3


def legal(weapon: int, t: int) -> int:
    return int((weapon * 5 + t * 3) % 4 != 0)


def band(j: int, m: int) -> int:
    return (j * 7 + m * 3) % 9


def band_model(j: int, m: int) -> int:
    return band(j, m) - (1 if CONTROL["on"] and j == 3 else 0)


def setup_world(w: K.World) -> None:
    """Takes the geometry tables of the rules from the EXE."""
    o = w.o
    w.rules.hit_radius = [C.s16(o.r16(T_HIT_RADIUS + 2 * k)) for k in range(9)]
    w.rules.formation = [[(C.s16(o.r16(T_FORMATION + 32 * r + 4 * k)), C.s16(o.r16(T_FORMATION + 32 * r + 4 * k + 2)))
                          for k in range(8)] for r in range(16)]


def emu_standins(w: K.World, log: list, *, kill_real: bool = False, resolve_real: bool = False) -> None:
    """Stand-ins for the screen and geometry calls, on the original's side."""
    o = w.o
    o.replace(F_FACING16, lambda o_, r: facing16(C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"])))
    o.replace(F_CENTER, lambda o_, r: (o_.w32(r["edx"], center(C.s16(r["eax"]))[0] & 0xFFFFFFFF),
                                       o_.w32(r["ebx"], center(C.s16(r["eax"]))[1] & 0xFFFFFFFF)) and None)
    o.replace(F_FX, lambda o_, r: log.append(("fx", C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"]))))
    if not resolve_real:
        o.replace(K.F_RESOLVE_MISSILE, lambda o_, r: log.append(("resolve", C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]))))
    if not kill_real:
        def kill(o_, r):
            m = C.s16(r["eax"])
            log.append(("kill", m))
            o_.write(w.missiles + m * C.MISSILE_REC, bytes(C.MISSILE_REC))
        o.replace(K.F_KILL_MISSILE, kill)


def model_standins(b: C.Battle, log: list, *, kill_real: bool = False, resolve_real: bool = False) -> None:
    """The same stand-ins on the model."""
    b.facing16 = facing16
    b.center_offsets = center
    b.launch_fx = lambda m, x, y, flag: log.append(("fx", m, x, y, flag))
    if not resolve_real:
        b.resolve_missile = lambda m, x, y: log.append(("resolve", m, x, y))
    if not kill_real:
        def kill(m):
            log.append(("kill", m))
            for j in range(C.MISSILE_REC):
                b.missile_buf[m * C.MISSILE_REC + j] = 0
        b.kill_missile = kill


def stack_prep(rng: random.Random, b: C.Battle, *, free: float = 0.5) -> None:
    """Most of the 300 records free or filled with plausible values; ships with plausible weapons and a position."""
    for s_ in b.ships:
        s_.owner = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 9])
        s_.hull_class = rng.randrange(9)
        s_.grid_x, s_.grid_y = rng.randrange(0, 20), rng.randrange(0, 20)
        s_.removed = rng.choice([0, 0, 0, 1])
        s_.departed = rng.choice([0, 0, 0, 1])
        s_.cloak_state = rng.choice([0, 0, 0, 1, 2, 3, 4])
        s_.stasis_by = rng.choice([0xFF, 0xFF, 0xFF, 2])
        for k in range(8):
            s_.weapon_id[k] = rng.choice([rng.randrange(46), 14, 15, 19, 20, 28, 29, 30, 31, 40, 0x13, 0x14, 0x28, 0x1C, 0x1D, 0x1E, 0x1F])
            s_.weapon_count[k] = rng.randrange(0, 12)
            s_.weapon_mods[k] = rng.choice([0, 0x20, 0x4000, 0x4020, rng.randrange(65536)])
    for idx, mm in enumerate(b.missiles):
        if rng.random() < free:
            mm.weapon = 0
        else:
            mm.weapon = rng.choice([14, 15, 19, 20, 28, 29, 30, 31, 40, 0x13, 0x14, 0x28, 0x1C, 0x1D, 0x1E, 0x1F])
        mm.target_is_missile = rng.choice([0, 0, 1]) if idx > 0 else 0
        # a stack follows only a lower-numbered one: no loops (the original would never return from one)
        mm.target = rng.randrange(idx) if mm.target_is_missile else rng.randrange(K.N_SHIPS)
        mm.ship = rng.randrange(K.N_SHIPS)
        mm.owner = rng.randrange(9)
        mm.mods = rng.choice([0, 0x20, 0x4000, 0x4020, rng.randrange(65536)])
        mm.count = rng.randrange(-3, 50)
        mm.shots = rng.choice([0, 1, 2, 3, 0xFF])
        mm.x, mm.y = rng.randrange(-20, 420), rng.randrange(-20, 420)
        mm.flight = rng.choice([0, rng.randrange(0, 200), rng.randrange(0, 200), -5])
        mm.state = rng.choice([0, 1, 1])


def _run(w: K.World, n: int, rng: random.Random, prep, model, emu, mutate=None):
    """Runs n random cases of one routine on both sides."""
    bad = []
    for k in range(n):
        ctx = {}
        r = K._state_case(w, rng, lambda b: model(b, ctx), lambda b: emu(b, ctx), prep=lambda b: prep(b, ctx))
        if r:
            bad.append((k, r, {kk: vv for kk, vv in ctx.items()}))
    return n, bad


def check_launch(w: K.World, n: int, rng: random.Random):
    """Launching missiles and fighters."""
    o = w.o
    log: list = []
    emu_standins(w, log)
    seen: dict = {}

    def prep(b, ctx):
        b.extra = {}
        b.center_offsets = center
        stack_prep(rng, b, free=rng.choice([0.2, 0.6, 0.95]))
        ctx["a"], ctx["t"], ctx["k"] = rng.randrange(K.N_SHIPS), rng.randrange(K.N_SHIPS), rng.randrange(8)
        ctx["flag"] = rng.choice([0, 0, 1])
        if ctx["flag"]:
            ctx["t"] = rng.randrange(N_STACKS)
        ctx["init"] = rng.choice([0, 1])
        ctx["fx"] = rng.choice([0, 1, 1])
        ctx["fast"] = rng.choice([0, 1])
        b.extra = {K.G_DRAW_EFFECTS: (2, ctx["fx"]), G_SUPER_FAST: (2, ctx["fast"])}
        b.ordnance = [100] * 16
        # an existing record equal to the one that will be launched (merge)
        a_, kk = ctx["a"], ctx["k"]
        S = b.ships[a_]
        if rng.random() < 0.4:
            S.weapon_id[kk] = rng.choice([14, 20, 28, 29, 0x13, 0x28, 0x1D, 0x1F, 0x1E, 0x1C])
        if rng.random() < 0.4:
            j = rng.randrange(N_STACKS)
            R = b.missiles[j]
            R.weapon, R.mods, R.target, R.target_is_missile = S.weapon_id[kk], S.weapon_mods[kk], ctx["t"], ctx["flag"]
            ox, oy = center(a_)
            R.x, R.y = ox + S.grid_x * 20, oy + S.grid_y * 20
            if rng.random() < 0.3:
                R.x += 1
        w.o.w16(G_COMBAT_INIT, ctx["init"])
        b.combat_init = ctx["init"]
        # the first free record is somewhere in the table (all used = nothing happens)
        if rng.random() < 0.05:
            for mm in b.missiles:
                mm.weapon = 14

    def model(b, ctx):
        log.clear()
        model_standins(b, log)
        b.launch_missile(ctx["a"], ctx["t"], ctx["k"], ctx["flag"])
        for e in log:
            seen[e[0]] = seen.get(e[0], 0) + 1
        return None, tuple(log)

    def emu(b, ctx):
        log.clear()
        o.call(F_LAUNCH, eax=ctx["a"], edx=ctx["t"], ebx=ctx["k"], ecx=ctx["flag"])
        return None, tuple(log)
    total, bad = _run(w, n, rng, prep, model, emu)
    logging.getLogger("check_stacks").info("launch coverage %s", seen)
    return total, bad


def check_move(w: K.World, n: int, rng: random.Random):
    """Moving the stacks."""
    o = w.o
    log: list = []
    emu_standins(w, log)
    seen: dict = {}

    def prep(b, ctx):
        stack_prep(rng, b, free=rng.choice([0.3, 0.7]))
        ctx["m"] = rng.randrange(N_STACKS)
        M = b.missiles[ctx["m"]]
        M.weapon = rng.choice([M.weapon, 0x14, 0x28, 14, 28, 0x1D, 0x13])
        if M.weapon == 0:
            M.weapon = 0x14
        M.target_is_missile = rng.choice([0, 0, 1]) if ctx["m"] > 0 else 0
        M.target = rng.randrange(ctx["m"]) if M.target_is_missile else rng.randrange(K.N_SHIPS)
        M.mods = rng.choice([0, 0x20, 0x4000, 0x4020, 0x1234])
        ctx["x"], ctx["y"] = rng.choice([M.x, rng.randrange(-20, 420)]), rng.choice([M.y, rng.randrange(-20, 420)])
        if rng.random() < 0.15:
            ctx["x"] = M.x + rng.randrange(-4, 5)
            ctx["y"] = M.y + rng.randrange(-4, 5)
        ctx["step"] = rng.choice([0, 1, 5, 20, rng.randrange(0, 300), -3])
        b.ordnance = [rng.choice([100, 120, 175, 200, 0, -10]) for _ in range(16)]
        # stacks that follow this one
        for _ in range(rng.choice([0, 0, 2, 5])):
            ri = rng.randrange(ctx["m"] + 1, N_STACKS) if ctx["m"] + 1 < N_STACKS else ctx["m"]
            R = b.missiles[ri]
            R.weapon = rng.choice([14, 0x14, 0x28, 28, 0x1D])
            if ri != ctx["m"]:
                R.target, R.target_is_missile = ctx["m"], 1
            R.state = 1

    def model(b, ctx):
        log.clear()
        model_standins(b, log)
        ret = b.move_missile(ctx["m"], ctx["x"], ctx["y"], ctx["step"])
        for e in log:
            seen[e[0]] = seen.get(e[0], 0) + 1
        return ret & 0xFF, tuple(log)

    def emu(b, ctx):
        log.clear()
        r = o.call(F_MOVE, eax=ctx["m"], edx=ctx["x"], ebx=ctx["y"], ecx=ctx["step"])
        return r.eax & 0xFF, tuple(log)
    total, bad = _run(w, n, rng, prep, model, emu)
    logging.getLogger("check_stacks").info("move coverage %s", seen)
    return total, bad


def _retarget_hooks(w: K.World, log: list, defences: list) -> None:
    """Stand-ins and state for the retargeting check."""
    o = w.o
    o.replace(F_LEGAL, lambda o_, r: legal(C.s16(r["eax"]), C.s16(r["ebx"])))
    o.replace(F_DEFENCES, lambda o_, r: defences[0])
    o.replace(F_RANGE_STACK, lambda o_, r: band(C.s16(r["eax"]), C.s16(r["edx"])))


def _retarget_model(b: C.Battle, defences: list) -> None:
    b.target_legal = lambda weapon, mods, t, flag: legal(weapon, t)
    b.planet_defences = lambda: defences[0]
    b.range_to_missile = band_model


def _retarget_prep(rng: random.Random, b: C.Battle, ctx: dict, defences: list) -> None:
    stack_prep(rng, b, free=rng.choice([0.5, 0.9]))
    b.count = rng.randrange(1, K.N_SHIPS + 1)
    b.attacker_player = rng.choice([0, 1, 2, 3, 9])
    b.defender_player = rng.choice([0, 1, 2, 4, 9])
    defences[0] = rng.choice([0, 0, 1, 7])
    for q in range(8):
        b.player_buf[q * C.PLAYER_REC + 0x145] = rng.choice([0, 3, 3])
    for s_ in b.ships:
        s_.owner = rng.choice([b.attacker_player, b.defender_player, b.defender_player, 5])
    ctx["m"] = rng.randrange(N_STACKS)
    M = b.missiles[ctx["m"]]
    M.weapon = rng.choice([14, 15, 20, 28, 29, 30, 31, 0x13, 0x1C, 0x1D, 0x1E, 0x1F])
    M.ship = rng.randrange(K.N_SHIPS)
    M.target_is_missile = rng.choice([0, 1])
    M.state = 1


def check_retarget(w: K.World, n: int, rng: random.Random):
    """Choosing a new target."""
    o = w.o
    log: list = []
    defences = [0]
    emu_standins(w, log)
    _retarget_hooks(w, log, defences)

    def prep(b, ctx):
        _retarget_prep(rng, b, ctx, defences)

    def model(b, ctx):
        log.clear()
        model_standins(b, log)
        _retarget_model(b, defences)
        b.retarget_real(ctx["m"])
        return None, tuple(log)

    def emu(b, ctx):
        log.clear()
        o.call(F_RETARGET, eax=ctx["m"])
        return None, tuple(log)
    return _run(w, n, rng, prep, model, emu)


def check_kill(w: K.World, n: int, rng: random.Random):
    """Removing a stack."""
    o = w.o
    log: list = []
    defences = [0]
    emu_standins(w, log, kill_real=True)
    o.unreplace(K.F_KILL_MISSILE)
    _retarget_hooks(w, log, defences)

    def prep(b, ctx):
        _retarget_prep(rng, b, ctx, defences)
        for _ in range(rng.choice([0, 3, 8])):          # stacks aimed at the removed one
            R = b.missiles[rng.randrange(ctx["m"] + 1, N_STACKS) if ctx["m"] + 1 < N_STACKS else ctx["m"]]
            R.target, R.target_is_missile = ctx["m"], 1
            R.weapon = rng.choice([14, 28, 0x1D])
            R.ship = rng.randrange(K.N_SHIPS)

    def model(b, ctx):
        log.clear()
        model_standins(b, log, kill_real=True)
        _retarget_model(b, defences)
        b.kill_missile = b.kill_missile_real
        b.retarget_missile = b.retarget_real
        b.kill_missile_real(ctx["m"])
        return None, tuple(log)

    def emu(b, ctx):
        log.clear()
        o.call(F_KILL, eax=ctx["m"])
        return None, tuple(log)
    return _run(w, n, rng, prep, model, emu)


def check_coords(w: K.World, n: int, rng: random.Random):
    """Positions on the screen."""
    o = w.o
    xs, ys = o.alloc(0x20), o.alloc(0x20)
    bad = []
    for k in range(n):
        m = rng.randrange(N_STACKS)
        cnt = rng.choice([rng.randrange(-2, 13), rng.randrange(1, 10)])
        fac = rng.randrange(16)
        stardate = rng.choice([rng.randrange(0, 40000), rng.randrange(-50, 50)])
        o.write(w.missiles + m * C.MISSILE_REC, rng.randbytes(C.MISSILE_REC))
        o.w8(w.missiles + m * C.MISSILE_REC + 0x15, fac)
        o.w32(G_STARDATE, stardate & 0xFFFFFFFF)
        o.write(xs, rng.randbytes(0x20))
        o.write(ys, rng.randbytes(0x20))
        before = (o.read(xs, 0x20), o.read(ys, 0x20))
        o.call(F_COORDS, eax=m, edx=cnt, ebx=xs, ecx=ys)
        got = (o.read(xs, 0x12), o.read(ys, 0x12), o.read(xs + 0x12, 0xE) == before[0][0x12:],
               o.read(ys + 0x12, 0xE) == before[1][0x12:])
        b = C.Battle(2, w.rules, n_missiles=N_STACKS)
        b.missiles[m].facing = fac
        b.stardate = C.s32(stardate)
        px, py = b.formation_points(m, cnt)
        want_x = b"".join((v & 0xFFFF).to_bytes(2, "little") for v in px)
        want_y = b"".join((v & 0xFFFF).to_bytes(2, "little") for v in py)
        want = (want_x, want_y, True, True)
        if CONTROL["on"] and cnt == 4:
            want = (want_x[2:] + b"\0\0", want_y, True, True)
        if got != want:
            bad.append((m, cnt, fac, stardate, got[2:], got[0].hex(), want[0].hex()))
    return n, bad


CHECKS = {"launch": check_launch, "move": check_move, "retarget": check_retarget, "kill": check_kill,
          "coords": check_coords}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", default=str(default_exe()))
    ap.add_argument("-n", "--count", type=int, default=3000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true", help="plant a model error per check; must exit 1")
    ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.INFO if a.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    if not Path(a.exe).is_file():
        print(f"EXE not found: {a.exe}", file=sys.stderr)
        return 2
    CONTROL["on"] = a.control
    names = [x for x in a.only.split(",") if x] or list(CHECKS)
    failed = 0
    for name in names:
        w = K.World(a.exe, n_missiles=N_STACKS)
        setup_world(w)
        if a.control:
            _plant(w, name)
        rng = random.Random(f"{a.seed}:{name}")
        total, bad = CHECKS[name](w, a.count, rng)
        failed += len(bad)
        print(f"{name:10s} {total:6d} cases, {len(bad)} mismatches")
        for x in bad[:5]:
            print("   MISMATCH", x)
    return 0 if failed == 0 else 1


def _plant(w: K.World, name: str) -> None:
    """Model-side deliberate errors for --control (the emulator is untouched)."""
    if name == "launch":
        orig = C.Battle.missile_facing
        C.Battle.missile_facing = lambda self, m, t, flag: (orig(self, m, t, flag) + 1) & 15
    elif name == "move":
        C.Battle.missile_reached = lambda self, m, x, y: 1 if C.s32(
            C.s32(C.s16(x) - self.missiles[m].x) ** 2 + C.s32(C.s16(y) - self.missiles[m].y) ** 2) <= 400 else 0


if __name__ == "__main__":
    sys.exit(main())
