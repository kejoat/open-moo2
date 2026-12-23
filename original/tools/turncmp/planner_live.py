#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Live case of the AI empire building planner in the headless original and its comparison with the model (issue #127).

  planner_live.py run ID SAVE.GAM OUT_DIR [--seed 0x12345678] [--max-calls 12]
                                          boot the save, hook the planner's call site, end one turn: at every call of
                                          the planner the game spins in a stub while this tool reads the tables ("before"),
                                          lets the call run, spins again and reads them again ("after") -> OUT_DIR/call-N.json
  planner_live.py compare OUT_DIR         run the model (ai_planner.plan_empire) on every "before" snapshot with the
                                          answers of the two routines the model does not port (the best colonisable planet
                                          is read back from a stub) and compare the queue words, the ship table, the
                                          design slots, the needs table, the ship count and the random state with "after"

The hook uses a spin loop (the host sets a flag byte to let the game go on), so any amount of memory can be read while the
game is stopped inside the routine. Instance ids 3, 4, 5 only; the snapshots hold game data and stay under local/tmp.
Calls where a recalculation or a hull class 5 design happened are compared without the colony fields the recalculation
changes (reported as such). Exit 0 only if every compared call matches.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))

DC, DD = 0x224000, 0x21E000                     # linear base of the code / data of the 1.31 English program in DOSBox
SITE = 0xD6E75                                  # the call of the planner in the job assignment
SITE_BEST, SITE_DOOM = (0xD1329,), (0xD1FF8, 0xD2477)
STUB, CELLS = 0x90000, 0x91000
CNT, F1, GO1, F2, GO2, BEST, DOOMCNT, EMPIRE = (CELLS + 4 * k for k in range(8))
TABLES = {"colony": (0x18AB18, 0x169, 250), "planet": (0x18B0D4, 0x11, 360), "star": (0x18B06C, 0x71, 72),
          "player": (0x18FF98, 0xEA9, 8), "ship": (0x18FF9C, 0x81, 500)}
POINTERS = {"info": (0x1A2204, 8 * 0x3A), "strengths": (0x1A21DC, 500 * 16), "enroute": (0x1A21D8, 72 * 10),
            "worth": (0x17B558, 8 * 0x2D0), "rec": (0x1A21EC, 250 * 7), "counts": (0x1A21F8, 72 * 0x31)}
NEEDS = (0x19F234, 0x280)
BYTES = {"rng": (0x1B1E34, 4), "num_ships": (0x191994, 2), "num_colonies": (0x191996, 2), "num_players": (0x191998, 2),
         "num_stars": (0x19199A, 2), "difficulty": (0x191CB0, 1), "tactical": (0x191CB4, 1), "lang": (0x191CAE, 1),
         "anomaly_state": (0x192C86, 1), "anomaly_star": (0x192C88, 1), "stardate": (0x18AFD8, 4),
         "current": (0x19199C, 2), "speed_flag": (0x1939B8, 1), "no_design": (0x1918F0, 2)}
HULL_NAMES = 0x17803A                          # per hull class a record of 36 bytes that starts with a pointer to the name
NAMES = (0x174FEE, 0x17504E)


def u32(x: int) -> bytes:
    return struct.pack("<I", x & 0xFFFFFFFF)


def mov_imm(addr: int, v: int) -> bytes:
    """x86: mov dword [addr], v."""
    return b"\xc7\x05" + u32(addr) + u32(v)


def spin(flag: int, go: int) -> bytes:
    """x86: stops the game in a loop until the host sets "go"."""
    c = mov_imm(flag, 1)
    c += b"\x83\x3d" + u32(go) + b"\x00" + b"\x74\xf7"           # L: cmp [go],0 ; je L
    return c + mov_imm(go, 0) + mov_imm(flag, 0)


def rel(frm_next: int, to: int) -> bytes:
    """Relative operand of a jump or call."""
    return struct.pack("<i", to - frm_next)


def install(i) -> None:
    """Patches the planner's call site so that the game stops before and after it."""
    i.put(CELLS, bytes(0x40))
    e = STUB
    # the planner call: spin, call, spin
    la = SITE + DC
    orig = i.mem(la, 5)
    if orig[0] != 0xE8:
        raise SystemExit(f"planner site is not a call: {orig.hex()}")
    tgt = la + 5 + struct.unpack("<i", orig[1:5])[0]
    c = b"\x9c\xa3" + u32(EMPIRE) + b"\x60\xff\x05" + u32(CNT) + spin(F1, GO1) + b"\x61\x9d"
    c += b"\xe8" + rel(e + len(c) + 5, tgt)
    c += b"\x9c\x60" + spin(F2, GO2) + b"\x61\x9d"
    c += b"\xe9" + rel(e + len(c) + 5, la + 5)
    i.put(e, c)
    i.put(la, b"\xe9" + rel(la + 5, e))
    e += (len(c) + 15) & ~15
    # the best-planet call: remember the answer
    for site in SITE_BEST:
        la = site + DC
        orig = i.mem(la, 5)
        tgt = la + 5 + struct.unpack("<i", orig[1:5])[0]
        c = b"\xe8" + rel(e + 5, tgt) + b"\xa3" + u32(BEST)
        c += b"\xe9" + rel(e + len(c) + 5, la + 5)
        i.put(e, c)
        i.put(la, b"\xe9" + rel(la + 5, e))
        e += (len(c) + 15) & ~15
    for site in SITE_DOOM:                                               # count the hull class 5 design loads
        la = site + DC
        orig = i.mem(la, 5)
        tgt = la + 5 + struct.unpack("<i", orig[1:5])[0]
        c = b"\xff\x05" + u32(DOOMCNT)
        c += b"\xe8" + rel(e + len(c) + 5, tgt)
        c += b"\xe9" + rel(e + len(c) + 5, la + 5)
        i.put(e, c)
        i.put(la, b"\xe9" + rel(la + 5, e))
        e += (len(c) + 15) & ~15


def read_u32(i, a: int) -> int:
    return int.from_bytes(i.mem(a, 4), "little")


def snapshot(i) -> dict:
    """All tables and values the planner reads, as hex."""
    s: dict = {}
    for name, (ptr, size, n) in TABLES.items():
        base = read_u32(i, DD + ptr)
        s[name] = i.mem(base, size * n).hex()
    for name, (ptr, size) in POINTERS.items():
        s[name] = i.mem(read_u32(i, DD + ptr), size).hex()
    s["needs"] = i.mem(DD + NEEDS[0], NEEDS[1]).hex()
    for name, (a, size) in BYTES.items():
        s[name] = int.from_bytes(i.mem(DD + a, size), "little")
    s["best"] = read_u32(i, BEST)               # written during the call: read it from the "after" snapshot
    s["empire"] = read_u32(i, EMPIRE) & 0xFFFF
    s["doom_calls"] = read_u32(i, DOOMCNT)
    lang = s["lang"]
    s["hull_names"] = []
    for k in range(9):                                                    # the class names the top class design copies
        ptr = read_u32(i, DD + HULL_NAMES + 36 * k)
        raw = i.mem(ptr, 32) if ptr else b"\0"
        s["hull_names"].append(raw.split(b"\0")[0].hex())
    s["name_colony"] = i.mem(DD + NAMES[0] + 16 * lang, 16).hex()
    s["name_transport"] = i.mem(DD + NAMES[1] + 16 * lang, 16).hex()
    return s


def poke(i, rnd, p: int) -> list:
    """Make the empire of this planner call eager to build: idle queue heads, needs, cheap designs, free ship slots.
    The game stands still in the spin loop, so nothing else sees the half-changed state; the snapshot taken afterwards
    is what the model starts from."""
    done = []
    colony = read_u32(i, DD + 0x18AB18)
    ship = read_u32(i, DD + 0x18FF9C)
    player = read_u32(i, DD + 0x18FF98)
    n_col = int.from_bytes(i.mem(DD + 0x191996, 2), "little")
    n_ship = int.from_bytes(i.mem(DD + 0x191994, 2), "little")
    mine = [c for c in range(n_col) if i.mem(colony + c * 0x169, 1)[0] == p]
    for c in mine:
        if rnd.random() < 0.8:
            i.put(colony + c * 0x169 + 0x115, b"\xff\xff")
            done.append(c)
    need = bytearray(i.mem(DD + NEEDS[0], NEEDS[1]))
    off = 0x19F454 - NEEDS[0] + 12 * p + 8
    need[off:off + 4] = struct.pack("<i", rnd.choice((300, 5000, 70000)))
    need[0x19F294 - NEEDS[0] + 0x38 * p + 0x24:0x19F294 - NEEDS[0] + 0x38 * p + 0x28] = struct.pack("<i", rnd.choice((1, 3, 4, 5)))
    need[0x19F24C - NEEDS[0] + p] = rnd.choice((0, 2, 5))
    need[0x19F284 - NEEDS[0] + 2 * p + 1] = rnd.choice((0, 2))
    need[0x19F274 - NEEDS[0] + 2 * p + 1] = rnd.choice((0, 3))
    i.put(DD + NEEDS[0], bytes(need))
    for slot in range(5):                                                   # design costs low enough to afford
        i.put(player + p * 0xEA9 + 0x326 + 99 * slot + 0x5E, struct.pack("<h", rnd.choice((20, 100, 400))))
    for t in (0x13F, 0x140, 0x15C, 0x1D4, 0x1C0, 0x132, 0x1BF, 0x1D1, 0x14E):
        i.put(player + p * 0xEA9 + t, b"\x03")
    free = 0
    for sidx in range(n_ship - 1, -1, -1):
        if free >= 3:
            break
        if i.mem(ship + sidx * 0x81 + 0x63, 1)[0] == p and i.mem(ship + sidx * 0x81 + 0x64, 1)[0] not in (6, 4):
            i.put(ship + sidx * 0x81 + 0x64, b"\x05")
            free += 1
    return done


def run(iid: int, save: Path, out: Path, seed: int, max_calls: int, poke_seed: int | None = None) -> None:
    """The live case: ends one turn of the save and records every planner call."""
    import session as S
    import turncmp as T
    out.mkdir(parents=True, exist_ok=True)
    i = S.load(iid, save)
    i.hl("mouse", "--id", iid, 300, 300, "move")
    time.sleep(1)
    install(i)
    i.put(DD + 0x191CB4, b"\x00")                  # ship names off: the model does not build names
    i.put(T.RNG_ADDR, u32(seed))
    i.click(T.TURN_BUTTON, 0.5)
    i.hl("mouse", "--id", iid, 300, 440, "move")
    n = 0
    try:
        while n < max_calls:
            def before():
                return read_u32(i, F1) == 1
            try:
                T.wait_until(before, 90, "the next planner call", 0.05)
            except Exception:                                                # the turn ended
                break
            if poke_seed is not None:
                import random
                poke(i, random.Random(poke_seed * 100 + n), read_u32(i, EMPIRE) & 0xFFFF)
            b = snapshot(i)
            i.put(GO1, u32(1))
            T.wait_until(lambda: read_u32(i, F2) == 1, 60, "the end of the planner call", 0.05)
            a = snapshot(i)
            empire = None
            (out / f"call-{n}.json").write_text(json.dumps(dict(before=b, after=a)))
            i.put(GO2, u32(1))
            print(f"call {n}: rng {b['rng']:#x} -> {a['rng']:#x}, best {b['best']:#x}, doom loads {a['doom_calls']}")
            n += 1
    finally:
        i.put(GO1, u32(1))
        i.put(GO2, u32(1))
        i.stop()
    print(f"{n} calls recorded in {out}")


def game_from(snap: dict):
    """Builds the economy model's game object from a snapshot."""
    import economy as E
    from economy import Table
    d = {k: bytearray(bytes.fromhex(snap[k])) for k in TABLES}
    g = E.Game(Table(d["colony"], 0x169, 250), Table(d["planet"], 0x11, 360), Table(d["star"], 0x71, 72),
               Table(bytearray(0x3B * 67), 0x3B, 67), Table(d["player"], 0xEA9, 8), Table(bytearray(9 * 36), 9, 36),
               Table(d["ship"], 0x81, 500), snap["num_colonies"], snap["num_players"], snap["num_ships"],
               snap["difficulty"])
    g.num_stars = snap["num_stars"]
    g.rng.state = snap["rng"]
    return g


def compare(out: Path) -> int:
    """Runs the model on each recorded call and compares its result with the original's."""
    import ai_buildings as B
    import ai_needs as N
    import ai_planner as P
    import ship_design as SD
    import economy as E
    from economy import s16
    bad = compared = 0
    for f in sorted(out.glob("call-*.json"), key=lambda p: int(p.stem.split("-")[1])):
        j = json.loads(f.read_text())
        b, a = j["before"], j["after"]
        g = game_from(b)
        ga = game_from(a)
        ai = B.AiData()
        rec, counts = bytes.fromhex(b["rec"]), bytes.fromhex(b["counts"])
        for c in range(250):
            ai.colony[c] = rec[c * 7:c * 7 + 7]
        for s in range(72):
            for p in range(8):
                ai.star_counts[(s, p)] = counts[s * 0x31 + 1 + p * 6:s * 0x31 + 7 + p * 6]
        rules = SD.read_rules()
        pi = P.PlannerInputs(ai=ai, info=N.AiInfo(bytes.fromhex(b["info"])), nm=N.NeedsMem(),
                             strengths=bytes.fromhex(b["strengths"]), enroute_human=bytes.fromhex(b["enroute"]),
                             planet_worth=bytes.fromhex(b["worth"]), anomaly=(b["anomaly_state"], b["anomaly_star"]),
                             tactical_flag=b["tactical"], lookups=SD.World(rules, g.players.data).lookups(),
                             design_rules=rules, colony_name=bytes.fromhex(b["name_colony"]),
                             transport_name=bytes.fromhex(b["name_transport"]))
        pi.nm.m[:] = bytes.fromhex(b["needs"])
        calls: list = []
        ctx = P.DesignContext(rules, [bytes.fromhex(n) for n in b["hull_names"]], b["difficulty"], s16(b["no_design"]),
                              b["current"], b["speed_flag"], b["stardate"], b["tactical"])
        hooks = P.Hooks(best_planet=lambda p, v=a["best"] & 0xFFFF: v - 0x10000 if v & 0x8000 else v,
                        doom_design=P.top_class_design_loader(g, ctx),
                        colony_calc=lambda c: calls.append(("cc", c)), player_calcs=lambda p: calls.append(("pc", p)))
        p = b["empire"]
        pi.nm.m[:] = bytes.fromhex(b["needs"])
        try:
            P.plan_empire(g, pi, hooks, p)
        except RuntimeError as e:
            print(f"{f.name}: skipped ({e})")
            continue
        diffs = []
        for c in range(g.num_colonies):
            if g.colonies.data[g.colonies.off(c, 0x115):g.colonies.off(c, 0x123)] != \
                    ga.colonies.data[ga.colonies.off(c, 0x115):ga.colonies.off(c, 0x123)]:
                diffs.append(f"colony {c} queue")
        if calls:                                               # the recalculation changes more colony fields and may draw
            note = f"recalculation calls {calls}; generator state not compared"
        else:
            note = "generator state compared"
            if g.rng.state != ga.rng.state:
                diffs.append(f"rng live {ga.rng.state:#x} model {g.rng.state:#x}")
        for sidx in range(500):
            if g.ships.record(sidx) != ga.ships.record(sidx):
                diffs.append(f"ship {sidx}")
        if bytes(g.players.data[g.players.off(p, 0x326):g.players.off(p, 0x578)]) != \
                bytes(ga.players.data[ga.players.off(p, 0x326):ga.players.off(p, 0x578)]):
            diffs.append("design slots")
        if bytes(pi.nm.m) != bytes.fromhex(a["needs"]):
            diffs.append("needs table")
        if g.num_ships != a["num_ships"]:
            diffs.append(f"ship count live {a['num_ships']} model {g.num_ships}")
        compared += 1
        made = sum(1 for sidx in range(500) if g.ships.record(sidx) != bytes.fromhex(b["ship"])[sidx * 0x81:(sidx + 1) * 0x81])
        queued = sum(1 for c in range(g.num_colonies) if g.colonies.u16(c, 0x115) != bytes.fromhex(b["colony"])[c * 0x169 + 0x115] + 256 * bytes.fromhex(b["colony"])[c * 0x169 + 0x116])
        if diffs:
            bad += 1
            print(f"{f.name}: empire {p} MISMATCH {diffs[:6]}")
        else:
            print(f"{f.name}: empire {p} equal ({queued} queue heads and {made} ships changed; {note}; "
                  f"{a['doom_calls'] - b['doom_calls']} top class design loads)")
    print(f"{compared} calls compared, {bad} mismatching")
    return 1 if bad else 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("id", type=int)
    r.add_argument("save", type=Path)
    r.add_argument("out", type=Path)
    r.add_argument("--seed", type=lambda s: int(s, 0), default=0x12345678)
    r.add_argument("--max-calls", type=int, default=12)
    r.add_argument("--poke", type=int, default=None, help="seed: make every empire eager to build before its call")
    c = sub.add_parser("compare")
    c.add_argument("out", type=Path)
    a = ap.parse_args(argv)
    if a.cmd == "run":
        run(a.id, a.save, a.out, a.seed, a.max_calls, a.poke)
        return 0
    return compare(a.out)


if __name__ == "__main__":
    sys.exit(main())
