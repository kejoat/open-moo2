# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Oracle check of the spherical weapon effect 0xade18 (issue #105 part 4b) against `Battle.sphere_effect`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_sphere.py [--exe PATH] [-n 3000]
        [--seed 1] [--control]

The routine runs with the effects off (global 0x1918f6 = 0), so the animation is skipped and the damage parts run. The
radius comes from the width of the effect picture, which belongs to the player's graphics: the picture loader 0x127c27
is replaced by a stand-in that returns a synthetic header (word 0 = the chosen width) and logs which archive and entry the
routine asked for. Screen, sound and block helpers are no-ops; ship centre offsets 0x49ed1, draw positions 0x34543, bearing
0x32a20, stack removal 0x3bc80 and ship destruction 0x39e15 are stand-ins with logged calls; shield facing, ship damage,
death test, stack hit points, stasis and the random generator are the original's. Compared: the whole ship, stack, player
tables, the random state and the call list. `--control` plants a model error and must exit 1.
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
from oracle.emu import STACK_BASE  # noqa: E402

F_SPHERE = 0xADE18
F_CENTER, F_DRAW_XY, F_PICTURE, F_BEARING, F_KILL, F_DESTROY = 0x49ED1, 0x34543, 0x127C27, 0x32A20, 0x3BC80, 0x39E15
NOOPS = (0x1112EC, 0xBB7DB, 0x147D7, 0x1113CC, 0x2C601, 0x339A7, 0x49D09)       # block / sound / screen helpers
G_CUR_X, G_CUR_Y, G_SUPER_FAST = 0x1918F0, 0x1918F2, 0x1918E0
ARCHIVE_A, ARCHIVE_B = 0x17A9E5, 0x17AAA0                                     # name strings of the two effect archives
CONTROL = {"on": False}


def center(i: int) -> tuple[int, int]:
    return (i * 3) % 7 - 2, (i * 5) % 11 - 3


def bearing(t: int, a: int) -> int:
    return (t * 71 + a * 37) % 360


def check_sphere(w: K.World, n: int, rng: random.Random):
    """The damage to everything around an exploding ship."""
    o = w.o
    o.uc.mem_map(STACK_BASE - 0x40000, 0x40000)           # the routine's frame and the stand-ins need more than 64 KB below
    hdr = o.alloc(16)
    log: list = []
    seed = {"px": 0, "py": 0, "width": 40}
    seen: dict = {}

    def draw_xy(i):
        return (i * 53 + seed["px"]) % 260, (i * 29 + seed["py"]) % 260

    def picture(o_, r):
        arch = 0 if r["eax"] == ARCHIVE_A else 1 if r["eax"] == ARCHIVE_B else r["eax"]
        log.append(("picture", arch, r["edx"] & 0xFFFF))
        o_.w16(hdr, seed["width"])
        o_.w16(hdr + 6, 12)
        return hdr

    o.replace(F_CENTER, lambda o_, r: (o_.w32(r["edx"], center(C.s16(r["eax"]))[0] & 0xFFFFFFFF),
                                       o_.w32(r["ebx"], center(C.s16(r["eax"]))[1] & 0xFFFFFFFF)) and None)
    o.replace(F_DRAW_XY, lambda o_, r: (o_.w32(r["edx"], draw_xy(C.s16(r["eax"]))[0]), o_.w32(r["ebx"], draw_xy(C.s16(r["eax"]))[1])) and None)
    o.replace(F_PICTURE, picture)
    o.replace(F_BEARING, lambda o_, r: bearing(C.s16(r["eax"]), C.s16(r["edx"])))
    for addr in NOOPS:
        o.replace(addr, lambda o_, r: None)

    def kill(o_, r):
        m = C.s16(r["eax"])
        log.append(("kill", m))
        o_.write(w.missiles + m * C.MISSILE_REC, bytes(C.MISSILE_REC))

    def destroy(o_, r):
        i = C.s16(r["eax"])
        log.append(("destroy", i, C.s16(r["ecx"]), C.s16(r["edx"]), C.s16(r["ebx"])))
        o_.w8(w.ships + i * C.SHIP_REC + 0x24, 0x10 + C.s16(r["ecx"]))
    o.replace(F_KILL, kill)
    o.replace(F_DESTROY, destroy)
    bad = []
    for k in range(n):
        ctx: dict = {}

        def prep(b):
            b.count = rng.randrange(1, K.N_SHIPS + 1)
            seed["px"], seed["py"] = rng.randrange(260), rng.randrange(260)
            seed["width"] = rng.choice([0, 2, 20, 60, 120, 200, 400, rng.randrange(-5, 500)])
            ctx.update(a=rng.randrange(K.N_SHIPS), x=rng.randrange(-40, 300), y=rng.randrange(-40, 300),
                       kind=rng.choice([0, 1, 2, 3, 4]), shots=rng.choice([0, 1, 2, 3, 5, 9, rng.randrange(1, 100)]))
            b.cur_x, b.cur_y = rng.randrange(0, 4), rng.randrange(0, 4)
            b.extra = {K.G_DRAW_EFFECTS: (2, 0), G_SUPER_FAST: (2, rng.choice([0, 0, 1])), G_CUR_X: (2, b.cur_x), G_CUR_Y: (2, b.cur_y)}
            b.ordnance = [rng.choice([100, 120, 150, 200, 75]) for _ in range(16)]
            for i, s_ in enumerate(b.ships):
                s_.owner = rng.randrange(9)
                s_.hull_class = rng.randrange(9)
                s_.removed = rng.choice([0, 0, 0, 0, 5, 1])
                s_.stasis_by = rng.choice([0xFF, 0xFF, 0xFF, 2])
                s_.structure_max = rng.randrange(1, 120)
                s_.structure_damage = rng.randrange(0, s_.structure_max)
                s_.armour = rng.choice([0, rng.randrange(0, 60)])
                s_.shield_hp = rng.choice([0, rng.randrange(1, 20)])
                s_.grid_x, s_.grid_y = rng.randrange(0, 20), rng.randrange(0, 20)
                s_.drive_hp = rng.choice([0, 5])
                s_.drive = rng.choice([0, 1])
            for m in b.missiles:
                m.weapon = rng.choice([0, 14, 15, 16, 17, 18, 19, 20, 28, 29, 30, 31, 40, 15])
                m.owner = rng.randrange(9)
                m.count = rng.randrange(-1, 30)
                m.mods = rng.choice([0, 0, 0x800, 0x2000])
                m.x, m.y = rng.randrange(0, 300), rng.randrange(0, 300)
            b.best_armour = K.best_armour

        def model(b):
            log.clear()
            b.sphere_width = lambda kind: (log.append(("picture", 0 if kind <= 2 else 1, ({0: 0x34, 1: 0x34, 2: 6, 3: 0, 4: 1})[kind])),
                                           seed["width"])[1]
            b.draw_xy = draw_xy
            b.center_offsets = center
            b.bearing = bearing
            def destroy_m(t, how):
                log.append(("destroy", t, how, b.ships[t].grid_x * 20, b.ships[t].grid_y * 20))
                b.ships[t].removed = 0x10 + how
            b.destroy_ship = destroy_m

            def kill_m(j):
                log.append(("kill", j))
                for q in range(C.MISSILE_REC):
                    b.missile_buf[j * C.MISSILE_REC + q] = 0
            b.kill_missile = kill_m
            if CONTROL["on"]:
                b.sphere_width = lambda kind: seed["width"] + 2
            b.sphere_effect(ctx["a"], ctx["x"], ctx["y"], ctx["kind"], ctx["shots"])
            for e in log:
                seen[e[0]] = seen.get(e[0], 0) + 1
            return None, tuple(log)

        def emu(b):
            log.clear()
            o.call(F_SPHERE, eax=ctx["a"], edx=ctx["x"], ebx=ctx["y"], ecx=ctx["kind"], stack=(ctx["shots"],))
            return None, tuple(log)
        r = K._state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((k, r, dict(ctx)))
    logging.getLogger("check_sphere").info("coverage %s", seen)
    return n, bad


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", default=str(default_exe()))
    ap.add_argument("-n", "--count", type=int, default=3000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--control", action="store_true")
    ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.INFO if a.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    CONTROL["on"] = a.control
    w = K.World(a.exe, n_missiles=300)
    rng = random.Random(f"{a.seed}:sphere")
    total, bad = check_sphere(w, a.count, rng)
    print(f"sphere {total:6d} cases, {len(bad)} mismatches")
    for x in bad[:5]:
        print("   MISMATCH", x)
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
