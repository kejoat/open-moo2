# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""One remake turn from every save of an original series, compared with the next original save (AI side only, #192).

    ai_lockstep.py EXE DATA OUTDIR SAVE0 SAVE1 SAVE2 ...

For every k the remake (`EXE --headless --classic --load SAVEk --turns 1`) plays one turn from the original's own save k
and the result is compared with the original's save k + 1: per computer empire the number of differing player record bytes
(first offsets listed, `RT` when its research target differs) and the number of ships whose (owner, kind, hull) multiset
differs. A turn without any difference means the AI side of that turn is byte-equal; the first turn with a difference
shows where the remake's generator or rules diverge (then record that turn with `turn_seq_record.py`). Human empire,
treasury effects of the human's own choices and offers are not compared. The last column lists the ship and leader
records (any owner) that differ, with the first differing offset. The remake finds its rule tables by walking up from
the program's folder; for a copied program set OPENMOO2_RULES_DIR to the checkout's `data/rules` (the environment is
passed on). Needs the player's own installed game; headless.
"""
import os
import subprocess
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402


def ships(g):
    """Counts the ships in use per owner, the value compared between the two saves."""
    c = Counter()
    for i in range(g.num_ships):
        o, mode = g.ships.i8(i, 0x63), g.ships.u8(i, 0x64)
        if mode >= 3 or o < 0 or o >= 8:
            continue
        c[(o, g.ships.u8(i, 0x11), g.ships.u8(i, 0x10))] += 1
    return c


def record_diffs(a, b):
    """Records that differ anywhere in the ship and leader tables (any owner): {"ships": [(slot, first offset)], ...}."""
    out = {}
    for name in ("ships", "leaders"):
        ta, tb = getattr(a, name), getattr(b, name)
        rows = []
        for i in range(min(ta.count, tb.count)):
            ra, rb = bytes(ta.record(i)), bytes(tb.record(i))
            if ra != rb:
                rows.append((i, hex(next(j for j in range(len(ra)) if ra[j] != rb[j]))))
        out[name] = rows[:4] + ([f"+{len(rows) - 4}"] if len(rows) > 4 else [])
    return out


def main(argv):
    """For each pair of following saves: one remake turn, then the comparison."""
    exe, data, out, files = argv[0], argv[1], Path(argv[2]), argv[3:]
    out.mkdir(parents=True, exist_ok=True)
    for k in range(len(files) - 1):
        res = out / f"ls-{k:03d}.GAM"
        subprocess.run([exe, "--headless", "--classic", "--mute", "--skip-intro", "--data", data, "--load", files[k],
                        "--turns", "1", "--frames", "2", "--save-to", str(res)], capture_output=True,
                       env=dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy"))
        if not res.exists():
            print(k + 1, Path(files[k + 1]).stem, "remake turn failed", flush=True)
            continue
        a = E.Game.from_save(Path(files[k + 1]).read_bytes())
        b = E.Game.from_save(res.read_bytes())
        diffs = []
        for p in range(1, a.num_players):
            if a.players.u8(p, 0x28) == 100:
                continue
            ra, rb = bytes(a.players.record(p)), bytes(b.players.record(p))
            d = [i for i in range(min(len(ra), len(rb))) if ra[i] != rb[i]]
            rt = (ra[0x321], ra[0x322]) != (rb[0x321], rb[0x322])
            diffs.append((p, len(d), "RT" if rt else "", [hex(i) for i in d[:6]]))
        sa, sb = ships(a), ships(b)
        print(k + 1, Path(files[k + 1]).stem, "ships-diff", sum(((sa - sb) + (sb - sa)).values()), diffs,
              "records", record_diffs(a, b), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
