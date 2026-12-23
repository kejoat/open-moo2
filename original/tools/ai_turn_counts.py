# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Per-turn counts of the computer players of a game: colonies, ships by class, fleets moving, wars (#192).

Works on any save (original or remake). Three commands:

    ai_turn_counts.py stats SAVE...                       one table over consecutive saves (one per turn)
    ai_turn_counts.py new EXE DATA OUTDIR NAME SEED SIZE PLAYERS DIFF TURNS
                                                          new game in the remake (headless menus), TURNS turns, table
    ai_turn_counts.py load EXE DATA OUTDIR NAME SAVE TURNS
                                                          TURNS remake turns from a save, table

Columns (computer empires only, humans excluded): `col` colonies; `war` war pairs (treaty class 4..6 either way);
`mov` ships in transit or ordered; then per ship class: `fr/ds/cr/bb/ti/h5` = warships (kind 0) by hull class,
`col.sh` colony ships (kind 1), `oth` other non-warship kinds (outposts, transports, scouts ...); `que` = ships queued or under construction (mode 6); `new` = ships created
since the previous row (live ships whose slot was free or whose owner/hull changed). Monster ships (owner >= 8) are
counted apart (`mon`). Headless only: no sound, no windows.
"""
import json
import os
import struct
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402

HULLS = ("fr", "ds", "cr", "bb", "ti", "h5")
TREATY = 0x627
CONTACT = 0x584      # per player: byte per other empire, non-zero = met (recomputed every turn)


def snapshot(path):
    """Counts of one save as a dict (see the module doc)."""
    raw = Path(path).read_bytes()
    g = E.Game.from_save(raw)
    n = g.num_players
    ai = [p for p in range(n) if g.players.u8(p, 0x28) != 100]
    colonies = 0
    for c in range(g.num_colonies):
        o = g.colonies.i8(c, 0)
        if o in ai and g.colonies.i16(c, 2) != -1:
            colonies += 1
    classes = {h: 0 for h in HULLS}
    classes.update(colship=0, other=0)
    moving = monsters = queued = 0
    keys = []
    for i in range(g.num_ships):
        o, mode = g.ships.i8(i, 0x63), g.ships.u8(i, 0x64)
        if mode == 6 and o in ai:
            queued += 1
        if mode >= 3:
            keys.append(None)
            continue
        if o >= 8:
            monsters += 1
            keys.append(None)
            continue
        if o not in ai:
            keys.append(None)
            continue
        kind, hull = g.ships.u8(i, 0x11), g.ships.u8(i, 0x10)
        keys.append((o, kind, hull, bytes(g.ships.record(i)[:20])))
        if kind == 0:
            classes[HULLS[hull] if hull < len(HULLS) else "h5"] += 1
        elif kind == 1:
            classes["colship"] += 1
        else:
            classes["other"] += 1
        moving += mode in (1, 2)
    wars = sum(1 for a in range(n) for b in range(a + 1, n)
               if g.players.u8(a, TREATY + b) >= 4 or g.players.u8(b, TREATY + a) >= 4)
    contacts = sum(1 for a in ai for b in range(n) if b != a and g.players.u8(a, CONTACT + b))
    return {"cont": contacts, "date": struct.unpack_from("<I", raw, 0x29)[0], "col": colonies, "war": wars, "mov": moving,
            "mon": monsters, "queued": queued, "classes": classes, "keys": keys, "ai": len(ai)}


def table(snaps):
    """Prints one row per turn and computer player, returns the totals."""
    print("turn  date   ai  col war cont mov | " + " ".join(f"{h:>3}" for h in HULLS) + " col.sh oth | que new(wars) mon")
    prev = None
    totals = {"new": 0, "newwar": 0}
    for t, s in enumerate(snaps):
        c = s["classes"]
        new = 0
        if prev is not None:
            old = set(k for k in prev["keys"] if k)
            new = sum(1 for k in s["keys"] if k and k not in old)
        newwar = 0 if prev is None else max(0, s["war"] - prev["war"])
        totals["new"] += new
        totals["newwar"] += newwar
        print(f"{t:4d} {s['date']:6d} {s['ai']:3d} {s['col']:4d} {s['war']:3d} {s['cont']:4d} {s['mov']:3d} | "
              + " ".join(f"{c[h]:3d}" for h in HULLS) + f" {c['colship']:6d} {c['other']:3d} | {s['queued']:3d} {new:3d} ({newwar}) {s['mon']:3d}")
        prev = s
    print(f"sum of new ships {totals['new']}, new war pairs {totals['newwar']} "
          f"(a ship that changes only its position counts as unchanged; one that changes its first 20 bytes as new)")


def app(exe, data, args, timeout=900):
    """Runs the remake headless with these arguments."""
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy")
    t0 = time.time()
    p = subprocess.run([exe, "--headless", "--classic", "--mute", "--skip-intro", "--data", data] + args,
                       capture_output=True, text=True, timeout=timeout, env=env)
    return p.returncode, (p.stdout[-300:] + p.stderr[-500:]).strip(), round(time.time() - t0, 1)


def new_game(exe, data, out, name, seed, size, players, diff):
    """Start a game through the menus (click positions of the 640x480 new-game screens)."""
    s = ["at 5 click 490 228"]
    t = 30
    for n, xy in ((diff, (168, 155)), (size, (323, 155)), (players, (168, 295))):
        for _ in range(n):
            s.append(f"at {t} click {xy[0]} {xy[1]}")
            t += 4
    s += ["at 100 click 480 403", "at 180 click 530 452", "at 260 click 410 111", "at 320 click 322 238",
          "at 380 click 137 190", "at 450 key enter", "at 520 key enter"]
    script = out / f"{name}.txt"
    script.write_text("\n".join(s) + "\n")
    return app(exe, data, ["--seed", str(seed), "--save-to", str(out / f"{name}-t00.GAM"), "--input-script", str(script)])


def run_turns(exe, data, out, name, start, k):
    """Plays k turns, one save each, and returns the save paths."""
    prev = Path(start)
    paths = [prev]
    for t in range(1, k + 1):
        nxt = out / f"{name}-t{t:02d}.GAM"
        rc, msg, sec = app(exe, data, ["--load", str(prev), "--turns", "1", "--frames", "2", "--save-to", str(nxt)])
        if rc != 0 or not nxt.exists():
            print("turn", t, "failed", rc, msg)
            break
        paths.append(nxt)
        prev = nxt
    return paths


if __name__ == "__main__":
    cmd = sys.argv[1]
    if cmd == "stats":
        table([snapshot(p) for p in sys.argv[2:]])
    elif cmd == "new":
        exe, data, out, name = sys.argv[2], sys.argv[3], Path(sys.argv[4]), sys.argv[5]
        seed, size, players, diff, k = map(int, sys.argv[6:11])
        out.mkdir(parents=True, exist_ok=True)
        print(new_game(exe, data, out, name, seed, size, players, diff))
        table([snapshot(p) for p in run_turns(exe, data, out, name, out / f"{name}-t00.GAM", k)])
    elif cmd == "load":
        exe, data, out, name, save, k = sys.argv[2], sys.argv[3], Path(sys.argv[4]), sys.argv[5], sys.argv[6], int(sys.argv[7])
        out.mkdir(parents=True, exist_ok=True)
        table([snapshot(p) for p in run_turns(exe, data, out, name, save, k)])
    else:
        print(__doc__)
        sys.exit(2)
