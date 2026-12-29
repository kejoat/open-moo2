#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Compares a game recorded by human_rec.py with our program (Classic, no fixes), byte by byte:

    human_cmp.py openmoo2.exe DATA SERIES OUT [--from T] [--to T] [--rules DIR] [--jobs N] [--known LIST] [--json]

  orders   the same clicks from tNNN.GAM: the save against oNNN.GAM
           (a series without tNNN+1.GAM holds orders alone: then this is all)
  turn     one turn from oNNN.GAM without answers; if it differs, the turn on the screen with the recorded answers; if that
           differs too, orders and turn in one go. Against tNNN+1.GAM

The recorded clicks of a galactic council are not sent as they are (the menu row depends on the pointer's place, and the original
loses clicks): at their place among the answers, after the turn's battles, the meeting is answered with the menu row that gives the
vote the next save holds.

Not comparable, and named as differences all the same: an audience draws random numbers with every picture of the ambassador, and
our YES / NO boxes take Escape for NO where the original ignores it. OUT gets the saves, logs and input scripts.
--known "6:orders,11:turn" names differences somebody has explained (a click the original lost): they are told, but only others
make the exit code 1. A program that ends with an error or writes no save is never explained.
"""
from __future__ import annotations

import argparse
import json
import os
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from functools import partial
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import series_cmp as S  # noqa: E402

FRAMES = {'s': 14, 'm': 45, 'l': 110, 'turn': 420, 'battle': 3000}         # program frames after a step
NO_SAVE = 'no save written'
HELD = 8                       # frames a click is held: Classic's news page sees no shorter one, as in the original
SAVE_CLICKS = [('c', 270, 14, 'l'), ('c', 230, 82, 'l'), ('c', 260, 147, 'm'), ('c', 215, 373, 'l')]      # to slot 4
TURN = ('c', 578, 453, 'turn')
CLOSE_ALL = [('k', 'ENTER', 0, 'l')] + [('k', 'ESC', 0, 'l')] * 8
# human_rec's way back to the map from any screen: tried when the program stands in a talk or a list the original had left
HOME = [s for x, y in ((318, 452), (262, 310), (385, 346), (372, 310), (590, 468), (100, 334), (100, 292), (600, 200), (100, 250), (100, 292),
                       (600, 200), (100, 208), (100, 166), (100, 187), (100, 229), (100, 292)) for s in (('c', x, y, 'l'), ('k', 'ESC', 0, 'l'))]
KEYS = {'ESC': 'escape', 'ENTER': 'enter'}
PLAYER, PLAYER_SIZE, WAR_NEXT_TURN = 0x1AA0E, 0xEA9, 0x897
LAST_VOTE, NEXT_COUNCIL = 0xE71, 0x32842         # the empire a player voted for, 0xFF nobody; the turn of the next meeting
NO_VOTE = 0xFF
ADVANCE = ('c', 320, 300, 'l')                  # goes past a council message; on a menu it is in no row
ROW_X, ROW_Y, ROW_PITCH, REFUSE = 253, 428, 21, 1
OPENING = 10                                    # clicks up to the vote menu: opening, speech and up to seven other voters
NO_TURN = 'no turn recorded'
SAME = ('EQUAL', 'marks')
BATTLE = ('battle', 'tact')       # what the recordings call the battle's screen
AUTO = (300, 373)                 # its button


def script(steps: list) -> tuple[str, int]:
    """The input script of the program for the steps, and the frame after the last one."""
    out, t = [], 30
    for kind, a, b, wait in steps:
        if kind == 'k':
            out.append(f'at {t} key {KEYS.get(a, a.lower())}')
        else:
            up = t + 3 + HELD
            out += [f'at {t} move {a} {b}', f'at {t + 3} press {a} {b}', f'at {up} release {a} {b}']
            if wait != 's':
                out.append(f'at {up + 2} move 300 300')
        t += FRAMES.get(wait, wait) + 6                 # a number: frames as they are
    return '\n'.join(out) + '\n', t


def late(messages: list[str]) -> list:
    """The clicks human_rec made on screens that came between the orders (or the turn) and the save."""
    out = []
    for m in messages:
        out += SAVE_CLICKS if 'save blocked' in m else []
        out.append(answer(m.split('answer ')[1].split(' (lr')[0].strip()))
    return out


def answer(a) -> tuple:
    """One recorded answer as an input step (key, or click at a point)."""
    if isinstance(a, str) and a[0] != '(':
        return 'k', a, 0, 'l'
    x, y = (int(v) for v in a.strip('()').split(',')) if isinstance(a, str) else a
    return 'c', x, y, 'l'


def clicks_of(answers: list) -> list:
    """The recorded answers (screen, number, place, seconds) as steps, with the waits of the recording above 3 seconds (a bombardment plays on)."""
    out = []
    for i, x in enumerate(answers):
        gap = answers[i + 1][3] - x[3] if i + 1 < len(answers) and len(x) > 3 else 0
        out.append((*answer(x[2])[:3], 'battle') if x[0] in BATTLE else (*answer(x[2])[:3], int(gap * 60)) if gap > 3 else answer(x[2]))
    return out


def one_auto(answers: list) -> list:
    """AUTO once per battle: the original lost the clicks before the last one, and one more click while AUTO plays stops it. A second
    click long after the first one is a real one: the recorder waits while the button is lit. When clicks beside the button are among
    them, the last one on it counts."""
    def again(x, y):
        """Whether two answers belong to the same battle window."""
        return x[0] in BATTLE and y[0] in BATTLE and not (len(x) > 3 and y[3] - x[3] >= 8)
    groups: list[list] = []
    for x in answers:
        if groups and again(groups[-1][-1], x):
            groups[-1].append(x)
        else:
            groups.append([x])
    out = []
    for g in groups:
        on = [x for x in g if not isinstance(x[2], str) and abs(x[2][0] - AUTO[0]) + abs(x[2][1] - AUTO[1]) < 9]
        out.append(on[-1] if 0 < len(on) < len(g) else g[0])
    return out


def council_met(before: bytes, after: bytes) -> bool:
    """Whether the council met in this turn: the meeting sets the turn of the next one."""
    return before[NEXT_COUNCIL:NEXT_COUNCIL + 2] != after[NEXT_COUNCIL:NEXT_COUNCIL + 2]


def vote_of(save: bytes) -> int:
    """The empire the human voted for at the last meeting, NO_VOTE when abstained."""
    return save[PLAYER + LAST_VOTE]


def council_click(x: list) -> bool:
    """Whether a recorded answer was made on the council screen (older recordings call it 'full')."""
    if x[0] == 'council':
        return True
    if x[0] != 'full' or isinstance(x[2], str):
        return False
    px, py = x[2]
    return (252 <= px <= 255 and py >= 410) or (318 <= px <= 322 and py == 300)


def around_council(answers: list) -> tuple[list, list]:
    """The answers of a turn with a meeting before and after it, without the council's clicks and the click that opened the screen."""
    at = [i for i, x in enumerate(answers) if council_click(x)]
    if not at:
        return answers, []
    start = at[0] - 1 if at[0] and answers[at[0] - 1][0] == 'full' else at[0]
    return answers[:start], [x for i, x in enumerate(answers) if i > start and i not in at]


def councils(after: bytes) -> list[tuple[int, list]]:
    """The ways to answer the meeting as (menu row, steps). The rows are two candidates and abstaining; which candidate stands where
    no save says, so each is tried until the vote of the next save comes out. The second half also refuses a ruling."""
    rows = (2, 0, 1) if vote_of(after) == NO_VOTE else (0, 1, 2)
    out = []
    for refuse in (False, True):
        for row in rows:
            steps = [ADVANCE] * OPENING + [('c', ROW_X, ROW_Y + ROW_PITCH * row, 'l'), ADVANCE, ADVANCE]
            if refuse:
                steps += [('c', ROW_X, ROW_Y + ROW_PITCH * REFUSE, 'l'), ADVANCE]
            out.append((row, steps[:-1] + [(*steps[-1][:3], 'turn')]))        # the turn goes on after the screen closes
    return out


def wars(save: bytes) -> list[str]:
    """Wars the human declared on the races screen. They begin at the end of the turn; a load drops them, so they are ordered again."""
    mine = save[PLAYER + WAR_NEXT_TURN:][:8]
    return [f'war 0 {q} 0' for q in range(8) if mine[q] == 0 and save[PLAYER + q * PLAYER_SIZE + WAR_NEXT_TURN] == 0xFF]


def real(found: list) -> list:
    """The differences that count: no screen marks, no scratch design of the build screen, no fields only the lists use."""
    found = [(n, i, [j for j in js if not (n == 'player' and i == 0 and 0x515 <= j <= 0x580 or n == 'colony' and j in (0x123, 0x124))])
             for n, i, js in S.rules_only(found)]
    return [x for x in found if x[2]]


def compare(ours: Path | None, theirs: Path) -> str:
    """Byte comparison of our save with the original's; returns the differences as text."""
    if ours is None:
        return NO_SAVE
    a, b = ours.read_bytes(), theirs.read_bytes()
    off, size = next((o, z) for name, o, z, _ in S.REGIONS if name == 'ship')
    free = {i for i in range(500) if a[off + i * size + 0x64] == 5 == b[off + i * size + 0x64]}       # what a lost ship leaves behind
    found = [x for x in S.differences(a, b) if x[0] != 'ship' or x[1] not in free]
    return 'EQUAL' if not found else 'marks' if not real(found) else S.show(real(found))


def play(a: argparse.Namespace, save: Path, steps: list, out: Path, orders: list[str]) -> Path | None:
    """Our program does the steps on its screens and saves with the game menu."""
    out.mkdir(parents=True, exist_ok=True)
    text, frames = script(steps + SAVE_CLICKS)
    (out / 'in.txt').write_text(text)
    result = out / 'SAVE4.GAM'
    result.unlink(missing_ok=True)
    cmd = [str(a.exe), '--headless', '--classic', '--mute', '--skip-intro', '--data', str(a.data), '--load', str(save), '--save-dir',
           str(out), '--input-script', str(out / 'in.txt'), '--frames', str(frames + 60), '--log-file', str(out / 'log.txt')]
    cmd += ['--rules', str(a.rules)] if a.rules else []
    for x in orders:
        cmd += ['--order', x]
    r = subprocess.run(cmd, capture_output=True, text=True, errors='replace')
    (out / 'out.txt').write_text(r.stdout + r.stderr, encoding='utf-8')
    if r.returncode:
        a.crashes.append((out.parent.name, f'{out.name}: the program ended with code {r.returncode}'))
        return None
    return result if result.exists() else None


def one(a: argparse.Namespace, rec: dict) -> dict:
    """Plays one recorded turn with our program and compares the result."""
    t = rec['t']
    before, ordered, after = (a.series / f'{n}.GAM' for n in (f't{t:03d}', f'o{t:03d}', f't{t + 1:03d}'))
    w = a.out / f'{t:03d}'
    w.mkdir(parents=True, exist_ok=True)
    orders = [tuple(s) for _, steps in rec['orders'] for s in steps] + late(rec['blocked_o'])
    out = {'t': t, 'kinds': [k for k, _ in rec['orders']], 'turned': rec.get('turned', False)}
    crashed = len(a.crashes)
    ours = play(a, before, orders, w / 'orders', [])
    if ours is None and len(a.crashes) == crashed:
        ours = play(a, before, orders + HOME, w / 'orders', [])
    out['orders'] = compare(ours, ordered)
    if not after.exists():
        out['turn'] = NO_TURN
        return out
    error = S.one_turn(a.exe, a.data, a.rules, ordered, w / 'turn.GAM')
    if error:
        a.crashes.append((w.name, f'turn: {error[-200:]}'))
    out['turn'] = error or compare(w / 'turn.GAM', after)
    if out['turn'] in SAME:
        return out
    answers = one_auto(rec['answers'])
    next_save = after.read_bytes()
    meetings, council_at = [(None, [])], 0
    if council_met(ordered.read_bytes(), next_save):
        early, rest = around_council(answers)
        answers, council_at, meetings = early + rest, len(early), councils(next_save)
    talks = [i for i, x in enumerate(answers) if x[0] == 'full']
    for name, first, start, extra in (('replay', [], ordered, wars(ordered.read_bytes())), ('whole', orders, before, [])):
        if name == 'whole' and out['orders'] not in SAME:
            break
        # a load on the first day asks for the home star's name again
        named = [('k', 'ENTER', 0, 'l')] if name == 'replay' and t == 0 and not any(x[0] == 'name' for x in answers) else []
        voted, best = None, (True, True, 0)                 # the row that gave the vote of the next save; rank of out[name]
        for n, (row, meeting) in enumerate(meetings):
            if voted is not None and row != voted:
                continue
            for less in range(min(3, len(talks)) + 1):      # the original needs more clicks through an audience than our screens
                early, rest = (clicks_of([x for i, x in enumerate(answers) if i not in talks[:less] and (i < council_at) == part])
                               for part in (True, False))
                steps = first + named + [TURN] + early + meeting + rest + late(rec['blocked_t']) + CLOSE_ALL
                folder = w / (f'{name}{less}' if row is None else f'{name}{less}-council{n}')
                ours = play(a, start, steps, folder, extra)
                if ours is None and less == min(3, len(talks)) and len(a.crashes) == crashed:
                    ours = play(a, start, steps + HOME, folder, extra)
                got = compare(ours, after)
                wrong = row is not None and (ours is None or vote_of(ours.read_bytes()) != vote_of(next_save))
                rank = (wrong, ours is None, len(got))              # the stored vote first, then a save, then little difference
                if name not in out or got in SAME or rank < best:
                    out[name], best = got, rank
                if got in SAME:
                    return out
                if row is not None and ours is not None:
                    if wrong:
                        break                               # the wrong row: no other talk variant will change the vote
                    voted = row
    return out


def unexplained(results: list[dict], known: set[tuple[int, str]], orders_only: bool = False) -> list[tuple[int, str]]:
    """The differences --known does not name, and every turn without a save of ours, named or not (but where a click had ended it).
    A record without the save after its turn is one, too, unless `orders_only` says that the series has such records."""
    out = []
    for r in results:
        attempts = [r[k] for k in ('turn', 'replay', 'whole') if k in r]
        for kind, good, told in (('orders', r['orders'] in SAME, r['orders']),
                                 ('turn', any(x in SAME for x in attempts), attempts[-1])):
            if told == NO_TURN and orders_only:
                continue
            if not good and ((r['t'], kind) not in known or (told == NO_SAVE and not r.get('turned'))):
                out.append((r['t'], kind))
    return out


def explained(text: str) -> set[tuple[int, str]]:
    """The differences named by --known: (turn, orders or turn)."""
    out = set()
    for part in filter(None, text.split(',')):
        turn, _, kind = part.strip().partition(':')
        if not turn.isdigit() or kind not in ('orders', 'turn'):
            raise argparse.ArgumentTypeError(f"'{part}': write TURN:orders or TURN:turn")
        out.add((int(turn), kind))
    return out


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('exe', 'data', 'series', 'out'):
        ap.add_argument(name, type=lambda s: Path(s).resolve())
    ap.add_argument('--from', dest='first', type=int, default=0)
    ap.add_argument('--to', dest='last', type=int, default=9999)
    ap.add_argument('--rules', type=lambda s: Path(s).resolve())
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--known', type=explained, default=set(), help='explained differences, e.g. 6:orders,11:turn')
    ap.add_argument('--orders-only', action='store_true', help='records without a save after the turn are meant so: only their orders are compared')
    ap.add_argument('--json', action='store_true', help='one JSON object per turn instead of text')
    a = ap.parse_args(argv[1:])
    a.crashes = []                                  # (turn, what happened), from all threads
    os.environ['SDL_VIDEODRIVER'], os.environ['SDL_AUDIODRIVER'] = 'offscreen', 'dummy'
    recs = [json.loads(x) for x in (a.series / 'log.jsonl').read_text(encoding='utf-8').splitlines()]
    recs = [r for r in recs if a.first <= r['t'] <= a.last]
    with ThreadPoolExecutor(a.jobs) as pool:
        results = list(pool.map(partial(one, a), recs))
    good_orders = good_turns = 0
    new = unexplained(results, a.known, a.orders_only)
    untold = sum(r['turn'] == NO_TURN for r in results)         # counted apart: nothing was compared
    for r in results:
        turn = any(r.get(k) in SAME for k in ('turn', 'replay', 'whole'))
        good_orders, good_turns = good_orders + (r['orders'] in SAME), good_turns + turn
        if a.json:
            print(json.dumps(r))
            continue
        if r['orders'] not in SAME:
            print(f'{r["t"]:4} orders {r["kinds"]}{" (a click ended the turn)" if r["turned"] else ""}: {r["orders"][:300]}')
        if not turn and not (a.orders_only and r['turn'] == NO_TURN):
            print(f'{r["t"]:4} turn: {r.get("whole", r.get("replay", r["turn"]))[:300]}')
    if not a.json:
        print(f'{a.series.name}: {len(results)} turns, equal after the orders {good_orders}, after the turn {good_turns}'
              + (f' of {len(results) - untold}, {untold} without a recorded turn' if untold else '')
              + (f'; not explained: {", ".join(f"{t}:{kind}" for t, kind in new)}' if new else ''))
    for turn, what in sorted(a.crashes):
        print(f'{turn} FAILED {what}', file=sys.stderr if a.json else sys.stdout)
    return 1 if new or a.crashes or not results else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
