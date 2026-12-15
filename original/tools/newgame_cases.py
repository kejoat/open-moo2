# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes a case file of recorded new games for the data-gated C++ parity test (issue #145, local data only).

    py -3 -I original/tools/newgame_cases.py RUNS_DIR OUT_FILE [--lbx DIR]

RUNS_DIR holds one folder per recorded new game of the original (tables dumped from the running game after the home
star name prompt: players.bin, ships.bin, leaders.bin) and next to it `runs_<tag>.info` with the seed and the settings
bytes. The file has, per game, the settings, the human's race and banner, the 13 race pick records of the player's
data (`--lbx`, default original/install/1.31-en), the expected leader draws, players (race, banner, ruler name index,
both pick blocks), ships (slot, record) and design slots; the test reruns the whole set-up from the seed and compares.
The file holds the player's game data: keep it in local/, never commit it. Run with MOO2_REPO_ROOT or from the checkout.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import lbx  # noqa: E402

PLAYER, SHIP = 0xEA9, 0x81


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("runs")
    ap.add_argument("out")
    ap.add_argument("--lbx", default=str(HERE.parents[1] / "original" / "install" / "1.31-en"))
    a = ap.parse_args()
    runs = Path(a.runs)
    rs = lbx.parse_lbx((Path(a.lbx) / "RACESTUF.LBX").read_bytes()).entries[7]
    count, size = struct.unpack_from("<HH", rs, 0)
    lines = []
    for d in sorted(p for p in runs.iterdir() if p.is_dir() and (p / "ships.bin").exists()):
        info = (runs.parent / f"runs_{d.name}.info")
        if not info.exists():
            continue
        w = info.read_text().split()
        seed, st = int(w[1], 16), bytes.fromhex(w[3])
        players = int(w[w.index("players") + 1])
        pl, sh, lv = (d / "players.bin").read_bytes(), (d / "ships.bin").read_bytes(), (d / "leaders.bin").read_bytes()
        human = next(p for p in range(players) if pl[p * PLAYER + 0x28] == 100)
        if human != 0:
            continue
        rec = lambda p: pl[p * PLAYER:(p + 1) * PLAYER]  # noqa: E731
        # settings bytes from 0x191CAF: [1] difficulty, [2] players, [3] size, [4] age, [6] tech level
        lines.append(f"case {d.name} seed {seed:#x} difficulty {st[1]} players {st[2]} size {st[3]} age {st[4]} tech {st[6]} "
                     f"human_race {rec(0)[0x25]} human_banner {rec(0)[0x26]}")
        for r in range(13):
            lines.append(f"picks {r} {rs[4 + size * r:4 + size * r + 31].hex()}")
        c = lambda i: lv[i * 0x3B:(i + 1) * 0x3B]  # noqa: E731
        a29 = struct.unpack_from("<II", c(0x29), 0x26)
        a34 = struct.unpack_from("<II", c(0x34), 0x26)
        lines.append(f"leaders {a29[1]} {a29[0]} {a34[1]} {a34[0]} {c(0x41)[0x2E]} {c(0x41)[0x2F]}")
        rn = lbx.parse_lbx((Path(a.lbx) / "RACENAME.LBX").read_bytes()).entries[0]
        for p in range(players):
            r = rec(p)
            nm = r[1:0x15].split(b"\0")[0]
            ni = next((k for k in range(8) if rn[4 + (8 * r[0x25] + k) * 20:4 + (8 * r[0x25] + k) * 20 + 20].split(b"\0")[0] == nm), -1)
            lines.append(f"player {p} {r[0x25]} {r[0x26]} {ni} {r[0x89F:0x89F + 31].hex()} {r[0x8BE:0x8BE + 31].hex()}")
            lines.append(f"points {p} {struct.unpack_from('<h', r, 0x3A)[0]} {int(r[0x1D1] == 3)}")
            for s in range(6):
                lines.append(f"design {p} {s} {r[0x326 + s * 99:0x326 + (s + 1) * 99].hex()}")
        for s in range(60):
            r = sh[s * SHIP:(s + 1) * SHIP]
            if r[0x64] != 5 and any(r[:0x62]):
                lines.append(f"ship {s} {r[0x63]} {r.hex()}")
        lines.append("end")
    Path(a.out).write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print("wrote", a.out, sum(1 for ln in lines if ln.startswith("case")), "cases")
    return 0


if __name__ == "__main__":
    sys.exit(main())
