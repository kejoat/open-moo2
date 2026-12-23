# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""End N turns in the original 1.31 (headless DOSBox, the human does nothing) from a save, one save per turn (#192).

    ai_turns_original.py ID START.GAM N OUTDIR PREFIX

Saves OUTDIR/PREFIX-tNN.GAM after every turn. Dialogs that block the map (leader offer, research finished, new
research choice for the human) are dismissed with fixed clicks, screenshots of them go to
original/capture/headless-ID/dlg-*.png; a turn that never finishes stops the run. Then run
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

BAR_BOX = (10, 436, 230, 470)           # COLONIES / PLANETS / FLEETS buttons: visible on the map and under map overlays
PARK = (300, 300)
# A dialog is either an overlay on the map (leader offer, home star name: the map's title and button bar stay
# visible, but the stardate does not change) or a full screen (ambassador message, "research completed", the
# research choice, a colony screen opened by a stray click). Overlays: REJECT button, then Enter; full screens: any
# click, the first field of the research choice, the RETURN button of a colony screen.
OVERLAY = (T.TURN_BUTTON, (250, 346), "enter")      # TURN first: a choice screen before the turn eats the first click
FULLSCREEN = ((320, 240), (60, 313), (45, 166), (590, 468))      # (60, 313) "Forget It" of a tech-trade offer, (45, 166) "Reject" of a treaty offer
SAVE_BLOCK = ((250, 346), (320, 240), (45, 166), (60, 313), (590, 468))   # tried in turn when a save times out
RESEARCH_BOX = (318, 10, 462, 28)       # header of the research choice screen
RESEARCH_HASH = "33f6bcb5f204926a1f36fa9608a6974e32a05162"


def screen_hashes(inst, name):
    """Hashes of the screen parts that tell which window is open, and whether it is the research choice."""
    w, rgb = inst.snap(name)
    return (T.crop_hash(rgb, w, T.TITLE_BOX), T.crop_hash(rgb, w, BAR_BOX), T.crop_hash(rgb, w, T.STARDATE_BOX),
            T.crop_hash(rgb, w, RESEARCH_BOX) == RESEARCH_HASH)


def act(inst, n, a):
    """One answer: Enter or a click."""
    if a == "enter":
        inst.hl("keys", "--id", n, "{ENTER}")
    else:
        inst.click(a, 1.0)
    inst.hl("mouse", "--id", n, *PARK, "move")


def end_turn(inst, n, map_hash, log, limit=240.0):
    """Click TURN, dismiss blocking dialogs until the map shows a new stardate. Returns the number of dismissals."""
    d0 = screen_hashes(inst, "ato-t0")[2]
    inst.click(T.TURN_BUTTON, 0.5)
    inst.hl("mouse", "--id", n, *PARK, "move")
    start, last, k, kf, dismissed = time.time(), 0.0, 0, 0, 0
    while time.time() - start < limit:
        time.sleep(1.5)
        title, bar, date, research = screen_hashes(inst, "ato-t1")
        on_map = (title, bar) == map_hash
        if on_map and date != d0:
            time.sleep(1.5)
            if screen_hashes(inst, "ato-t1")[2] != d0:
                return dismissed
        if time.time() - start > (25 if on_map else 6) and time.time() - last > 3:
            last = time.time()
            dismissed += 1
            if research:
                a = (270, 58)
            elif on_map:
                a, k = OVERLAY[k % len(OVERLAY)], k + 1
            else:
                a, kf = FULLSCREEN[kf % len(FULLSCREEN)], kf + 1
            log(f"dialog ({'overlay' if on_map else 'full screen'}), {a}")
            try:
                shutil.copyfile(inst.capture / "ato-t1.png", inst.capture / f"dlg-{int(start)}-{dismissed}.png")
            except OSError:
                pass
            act(inst, n, a)
    raise T.HarnessError(f"turn did not finish within {limit:.0f} s", 4)


if __name__ == "__main__":
    n, start, count, out, pre = int(sys.argv[1]), Path(sys.argv[2]), int(sys.argv[3]), Path(sys.argv[4]), sys.argv[5]
    out.mkdir(parents=True, exist_ok=True)
    inst = S.load(n, start)
    try:
        inst.hl("mouse", "--id", n, 300, 300, "move")
        time.sleep(1)
        inst.hl("keys", "--id", n, "{ENTER}")      # a save of the very first turn asks for the home star name first
        time.sleep(2)
        inst.hl("mouse", "--id", n, *PARK, "move")
        time.sleep(1)
        map_hash = screen_hashes(inst, "ato-title")[:2]
        for k in range(1, count + 1):
            try:
                end_turn(inst, n, map_hash, lambda m: print("turn", k, m, flush=True))
                time.sleep(2)
                for attempt in range(8):
                    try:
                        T.save_slot(inst, 4, print)
                        break
                    except T.HarnessError as e:
                        print("turn", k, "save failed:", e, flush=True)
                        # the leader offer is an overlay on the map: the map title still matches, only the save fails
                        act(inst, n, SAVE_BLOCK[attempt % len(SAVE_BLOCK)])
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
