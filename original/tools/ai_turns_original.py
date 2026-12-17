# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""End N turns in the original 1.31 (headless DOSBox, the human does nothing) from a save, one save per turn (#192).

    ai_turns_original.py ID START.GAM N OUTDIR PREFIX

Saves OUTDIR/PREFIX-tNN.GAM after every turn; stops at the first dialog or failure. Then run
`ai_turn_counts.py stats START.GAM OUTDIR/PREFIX-t*.GAM` for the per-turn counts. Uses the turncmp harness
(`turncmp/session.py`); pass your own instance id and stop only that one (`headless.ps1 stop --id ID`). Headless, muted.
"""
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "turncmp"))
import session as S  # noqa: E402
import turncmp as T  # noqa: E402

if __name__ == "__main__":
    n, start, count, out, pre = int(sys.argv[1]), Path(sys.argv[2]), int(sys.argv[3]), Path(sys.argv[4]), sys.argv[5]
    out.mkdir(parents=True, exist_ok=True)
    inst = S.load(n, start)
    try:
        inst.hl("mouse", "--id", n, 300, 300, "move")
        time.sleep(1)
        for k in range(1, count + 1):
            try:
                S.end_turn(inst)
                time.sleep(4)
                for attempt in range(4):
                    try:
                        T.save_slot(inst, 4, print)
                        break
                    except T.HarnessError as e:
                        # a leader offer (or similar) blocks the map: click its left button (REJECT), retry
                        print("turn", k, "save blocked, rejecting a dialog:", e)
                        inst.click((250, 346), 2)
                        inst.hl("mouse", "--id", n, 300, 300, "move")
                        time.sleep(1)
                else:
                    raise T.HarnessError("save never succeeded", 4)
            except T.HarnessError as e:
                print("turn", k, "failed", e)
                break
            shutil.copyfile(inst.slot_file(4), out / f"{pre}-t{k:02d}.GAM")
            print("turn", k, "ok", flush=True)
    finally:
        inst.hl("stop", "--id", n)
