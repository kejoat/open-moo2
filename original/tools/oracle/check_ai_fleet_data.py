# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the whole AI data pass (turn step 5, 0xD3D34; #192): `ai_fleet_data.data_pass` against the original.
    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_fleet_data.py SAVE.GAM ...
        [-n 50] [--seed 1] [--exe PATH] [--control NAME]
Per case a random variation of a save (fleet_harness.mutate_fleets plus the inputs of the data pass tables: ship kinds,
missions, places and modes, hiding specials, the any-star special, nebula stars, treaty classes, human / dead empires,
outpost bases in the queues, Tactical Combat on or off). The model runs on the state before the pass, then the
original's real pass runs (only the memory allocation, the screen update and the surrender hand-over are stand-ins;
the model's surrender test is counted against the hand-over calls). Compared: every table of `ai_fleets.DATA_TABLES`,
the list count, the base and neighbourhood planet worth, the ship / player / star / colony / planet / leader tables
and the generator state. Exit 0 only if every case matches; `--control` plants a model error.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import ai_data as D  # noqa: E402
import ai_fleet_data as FD  # noqa: E402
import ai_fleets as AF  # noqa: E402
import economy as E  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.fleet_harness import G_BASE_WORTH, G_TACTICAL, G_WORTH, Case, FleetEnv, mutate_fleets, put  # noqa: E402

ALL_DATA = tuple(name for name, _g, _s in AF.DATA_TABLES)
CONTROLS = ("reach", "threat", "list", "visible", "turns")


def mutate_data(save: bytes, rng: random.Random) -> bytes:
    """`mutate_fleets` plus what the data pass tables read."""
    b = bytearray(mutate_fleets(save, rng))
    g = E.Game.from_save(bytes(b))
    n, nst = g.num_players, g.num_stars
    for p in range(n):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        if rng.random() < 0.15:
            b[po + 0x24] = 1                                    # out of the game
        if rng.random() < 0.15:
            b[po + E.P_KIND] = rng.choice((100, 0, 1, 2, 3))
        b[po + 0x8BB] = rng.random() < 0.2                      # sees every ship
        if rng.random() < 0.3:
            for q in range(n):
                b[po + 0x627 + q] = rng.choice((0, 1, 2, 3, 4, 5, 6))
        if rng.random() < 0.2:
            b[po + 0x172] = rng.choice((0, 3))                  # lane technology (orders on the way)
        if rng.random() < 0.5:
            put(b, po + 0x324, "h", rng.choice((4, 6, 8, 12, 20)))   # ship range level (wider ranges: threats)
    big = rng.randrange(n) if rng.random() < 0.1 else -1     # one empire with colonies at most stars (threat limit 4)
    for s in range(nst):
        so = E.STAR_OFF + s * E.STAR_SIZE
        if big >= 0 and rng.random() < 0.8:
            b[so + 0x38] |= 1 << big
        if rng.random() < 0.1:
            b[so + 0x6F] = rng.choice((0, 1))                   # nebula star
        for p in range(n):
            if rng.random() < 0.05:
                b[so + 0x67 + p] = 8 + rng.randrange(n)          # surrender mark
        if rng.random() < 0.2:
            b[so + 0x38] |= 1 << rng.randrange(n)                # colonised mask (empire sizes: threat limits)
    for i in range(g.num_ships):
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        if rng.random() < 0.15:
            b[so + 0x11] = rng.choice((0, 0, 1, 2, 3))          # ship kind (0 = warship)
        if rng.random() < 0.15:
            k = rng.choice((0x1F, 6, 0x17, 0xB))
            b[so + 0x17 + (k >> 3)] ^= 1 << (k & 7)
            if rng.random() < 0.3:
                b[so + 0x76 + (k >> 3)] |= 1 << (k & 7)          # damaged
        if b[so + 0x64] < 3 and rng.random() < 0.05:            # on its way to a free map point at a star
            s = rng.randrange(nst)
            b[so + 0x64] = 2
            put(b, so + 0x65, "h", 1000 + s)
            put(b, so + 0x67, "h", struct.unpack_from("<h", b, E.STAR_OFF + s * E.STAR_SIZE + 0xF)[0])
            put(b, so + 0x69, "h", struct.unpack_from("<h", b, E.STAR_OFF + s * E.STAR_SIZE + 0x11)[0])
    for c in E.live_colonies(g):
        if rng.random() < 0.08:
            put(b, E.COLONY_OFF + c * E.COLONY_SIZE + 0x115, "H", 0xB)   # outpost base at the head of the queue
    return bytes(b)


def plant(f: "AF.Fleets", control: str) -> None:
    """Plants a fault into the model's tables for the control run."""
    fd = f.fd
    if control == "reach":
        fd.t["reach"][4] ^= 1
    elif control == "threat":
        fd.t["star_threat"][0x20 * 3 + 1] ^= 1
    elif control == "list":
        fd.ship_list_count += 1
    elif control == "visible":
        fd.t["visible"][9] ^= 1
    elif control == "turns":
        fd.t["ship_turns"][100] ^= 1


def run_checks(a) -> int:
    """Compares the whole data pass of the original and the model."""
    saves = [p.read_bytes() for p in a.saves]
    env = FleetEnv(a.exe, saves)
    rng = random.Random(a.seed)
    errs: list[str] = []
    cover: dict[str, int] = {}
    total = 0
    for si, base in enumerate(saves):
        for k in range(a.n + 1):
            save = base if k == 0 else mutate_data(base, rng)
            env.tactical_off = rng.choice((0, 1)) if k else None
            env.load(save)
            f = env.fleets(save)
            tac = env.o.r8(G_TACTICAL)
            cover[f"tactical {'off' if tac else 'on'}"] = cover.get(f"tactical {'off' if tac else 'on'}", 0) + 1
            wants: list[tuple] = []

            def may(s: int, p: int, other: int, g=f.g, wants=wants) -> bool:
                if D.may_surrender_star(g, s, p, other):
                    wants.append((s, p, other))
                return False                        # the hand-over is a stand-in on the original's side too
            stats: dict = {}
            FD.data_pass(f, may_surrender=may, stats=stats)
            if a.control:
                plant(f, a.control)
            env.data_pass()
            case = Case(save, f, dict(env.calls))
            e = env.compare(case, data=ALL_DATA)
            o = env.o
            if o.r16(AF.G_SHIP_LIST_COUNT) != f.fd.ship_list_count:
                e.append(f"list count: orig {o.r16(AF.G_SHIP_LIST_COUNT)} model {f.fd.ship_list_count}")
            for name, g_ptr, mine in (("base worth", G_BASE_WORTH, f.base_worth), ("worth", G_WORTH, f.worth)):
                got = o.read(o.r32(g_ptr), 8 * 0x2D0)
                if got != bytes(mine):
                    i = next(j for j in range(len(got)) if got[j] != mine[j])
                    e.append(f"{name} at {i:#x}: orig {got[i]:#x} model {mine[i]:#x}")
            if env.calls.get("surrender", 0) != len(wants):
                e.append(f"surrender hand-overs: orig {env.calls.get('surrender', 0)} model {len(wants)}")
            for key, v in stats.items():
                cover[key] = cover.get(key, 0) + v
            fd = f.fd
            cover["listed ships"] = cover.get("listed ships", 0) + fd.ship_list_count
            cover["refit entries"] = cover.get("refit entries", 0) + sum(
                struct.unpack_from("<h", fd.t["refit_list"], p * FD.REFIT_BLOCK)[0] for p in range(8))
            cover["ship_turns set"] = cover.get("ship_turns set", 0) + sum(1 for v in fd.t["ship_turns"] if v != 0xFF)
            cover["visible"] = cover.get("visible", 0) + sum(fd.t["visible"])
            cover["star values"] = cover.get("star values", 0) + sum(
                1 for j in range(0, 0x900, 4) if struct.unpack_from("<I", fd.t["star_value"], j)[0])
            cover["star threats"] = cover.get("star threats", 0) + sum(
                1 for j in range(0, 0x900, 4) if struct.unpack_from("<I", fd.t["star_threat"], j)[0])
            cover["surrenders"] = cover.get("surrenders", 0) + len(wants)
            total += 1
            if e:
                errs.append(f"save {si} case {k}: " + "; ".join(e[:4]))
                if a.stop:
                    break
            if a.verbose:
                print(f"save {si} case {k}: {'ok' if not e else e[:2]}", flush=True)
    print(f"ai data pass: {total} cases, {len(errs)} mismatching")
    print("  coverage:", ", ".join(f"{k} {v}" for k, v in sorted(cover.items())))
    for e in errs[:10]:
        print("   ", e[:500])
    return 1 if errs else 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", type=int, default=50)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--control", choices=CONTROLS)
    ap.add_argument("--stop", action="store_true", help="stop a save's cases at the first mismatch")
    ap.add_argument("-v", "--verbose", action="store_true")
    return run_checks(ap.parse_args(argv))


if __name__ == "__main__":
    sys.exit(main())
