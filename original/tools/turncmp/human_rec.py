#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Whole games of the original 1.31 (English) with a human who plays: orders by human_plan.py, battles, votes and audiences. Runs INSIDE WSL.

    human_rec.py ID OUTDIR TURNS SEED --load SAVE.GAM [--actions N] [--pictures] [--by-hand]

OUTDIR/tNNN.GAM is the save before the orders of turn NNN, oNNN.GAM the one after them, log.jsonl holds every click and answer with
the pointer's real place; human_cmp.py plays the same in our program. --pictures also keeps in OUTDIR/pics what the player sees before
every answer (aTTT-N.png), before every order (oTTT-N.png) and on the map after the turn (mTTT.png): window_cmp.py compares them.
--by-hand fights the first clicks of a battle by hand (moves, shots at whatever stands there, DONE), then AUTO. A run goes on by itself where OUTDIR stops. The saves and the
pictures (original/capture/headless-ID/) are the player's game data: keep OUTDIR under local/.
"""
from __future__ import annotations

import argparse
import json
import random
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import human_plan as U  # noqa: E402
import longrun as L  # noqa: E402

WAIT = {'s': .5, 'm': .6, 'l': 1.2}
HAND_CLICKS, HAND_DONE, HAND_PAUSE = 36, (365, 429), 7
HOLD = .25              # the pointer rests after a click: the game may read its place late
FIRST_TURN = 35000
HIRE_YES, YES_BOX, BOMB, FULL_SCREEN_CLOSE, SUMMARY_CLOSE = (400, 346), (262, 310), (380, 318), (590, 468), (273, 384)
AUTO, BATTLE_DONE = (300, 373), (320, 440)
STAR_BOX_CLOSE, STAR_BOX_HASH = (420, 346, 462, 358), '2a41cd33085016af23165fc7fff0dc651ac47f6b'     # whom to attack
BATTLE_PANEL, BATTLE_HASH = (345, 422, 385, 436), '4ef887e873c9b9ea56cbeda76212e3723cb44df6'
SCREEN_ID = 0x191A08
STUCK_LIMIT = 5


def lit(rgb: bytes) -> int:
    """How much of the map is not black, by samples: a box over the map lifts it."""
    return sum(1 for y in range(24, 418, 4) for i in range((y * 640 + 24) * 3, (y * 640 + 500) * 3, 12)
               if rgb[i] + rgb[i + 1] + rgb[i + 2] > 60)


def planets(rgb: bytes) -> list[tuple[int, int]]:
    """Middles of the planets in the box of a star: squares of 12 x 12 pixels that are not black, away from the sun."""
    def bright(x: int, y: int) -> bool:
        """Whether a pixel of the captured screen is not dark."""
        return sum(rgb[(y * 640 + x) * 3:(y * 640 + x) * 3 + 3]) > 75
    out: list[tuple[int, int]] = []
    for y in range(160, 330, 3):
        for x in range(170, 468, 3):
            sun = abs(x + 5 - 318) < 22 and abs(y + 5 - 241) < 22
            if not sun and all(abs(x - a) + abs(y - b) > 20 for a, b in out) and \
                    sum(bright(x + i, y + j) for i in range(0, 11, 2) for j in range(0, 11, 2)) >= 28:
                out.append((x, y))
    return [(x + 5, y + 5) for x, y in out]


def auto_lit(rgb: bytes) -> bool:
    """The word on the AUTO button is orange while the computer moves the human's ships."""
    pixels = ((y * 640 + x) * 3 for y in range(366, 382) for x in range(285, 318))
    return sum(1 for i in pixels if rgb[i] > 180 and 60 < rgb[i + 1] < 190 and rgb[i + 2] < 90) > 40


class Human(L.Game):
    """The driven game plus the screens a human meets: boxes, battles, saving."""
    base: int | None = None                     # lit() of the map without a box
    by_hand = False                             # battles by hand (--by-hand)
    pics: Path | None = None                    # where the pictures go (--pictures)
    turn = steps_done = 0                       # the turn, and its orders so far: the pictures' names

    def keep(self, name: str, rgb: bytes | None = None) -> None:
        """Keeps one picture for window_cmp.py, if wanted."""
        if self.pics:
            L.H.write_png(self.pics / f'{name}.png', 640, 480, rgb or self.grab())

    def box(self, rgb: bytes) -> bool:
        """A box lies over the map."""
        return self.base is not None and lit(rgb) > self.base + 900

    def in_battle(self, rgb: bytes) -> bool:
        """The tactical battle screen is shown."""
        return self.crop(rgb, (BATTLE_PANEL,)) == BATTLE_HASH

    def step(self, st: tuple) -> tuple:
        """Does one step of a plan; returns it with the place the pointer really had (up to one pixel beside the wish)."""
        kind, a, b, wait = st
        self.keep(f'o{self.turn:03d}-{self.steps_done}')
        self.steps_done += 1
        if kind == 'k':
            if a in L.H.NAMED:
                self.key(a, WAIT[wait])
            else:
                self.letter(a, WAIT[wait])
            return st
        self.move(a, b)
        st = (kind, *L.H.game_pointer(self.inst), wait)
        self.click((a, b), WAIT[wait] if wait == 's' else HOLD)
        if wait != 's':
            self.move(*L.PARK)
            time.sleep(WAIT[wait] - HOLD)
        return st

    def letter(self, c: str, wait: float) -> None:
        """Types one letter with the key held down long enough for the game."""
        code = L.H.KEYS[c][0]
        self.x.key(code, True)
        self.x.sync()
        time.sleep(.05)
        self.x.key(code, False)
        self.x.sync()
        time.sleep(wait)

    def answer(self, rgb, count):               # only while saving
        """Answers a question that comes up while saving."""
        k = count.get('save', 0)
        count['save'] = k + 1
        if k == 0 and random.random() < .5:
            return HIRE_YES                     # a leader wants to be hired
        self.quiet()
        return 'ESC'

    def save(self, dest: Path) -> None:
        self.quiet()
        super().save(dest)

    def quiet(self) -> None:
        """Screens that open late (a colony without orders) go away before a click hurts."""
        for k in range(30):
            time.sleep(.3)
            rgb = self.grab()
            if self.on_map(rgb) and not self.box(rgb):
                return
            summary = self.on_map(rgb) and lit(rgb) > 7500
            a = SUMMARY_CLOSE if summary else ('ESC', 'ESC', BOMB, FULL_SCREEN_CLOSE)[k % 4]
            self.log(f'  late screen blocked, answer {a}')
            self.act(a)
            self.move(*L.PARK)
            time.sleep(1)

    def home(self) -> list[tuple]:
        """Back to the map from any screen; returns the steps."""
        talk = [U.click(100, y, 'l') if y else U.click(600, 200, 'm')
                for y in (334, 292, 0, 250, 292, 0, 208, 166, 187, 229, 292, 0)]
        others = [U.REFIT_CANCEL, U.click(*YES_BOX, 'l'), U.click(385, 346, 'l'), U.click(372, 310, 'l'), U.click(*FULL_SCREEN_CLOSE, 'l'), *talk]
        done = []
        for k in range(40):
            self.move(*L.PARK)
            time.sleep(.35)
            if self.on_map():
                time.sleep(.6)
                rgb = self.grab()
                if self.on_map(rgb) and not self.box(rgb):
                    self.base = lit(rgb)
                    return done
            done.append(self.step(U.key('n', 'l') if k == 0 else U.ESC if k % 2 == 0 else others[(k // 2) % len(others)]))
        raise L.Stuck('not home after the orders')

    def watch_battle(self) -> None:
        """A click would stop AUTO at a moment nobody can repeat: hands off while its button is lit (a click during a shot is lost)."""
        end, on = time.monotonic() + 240, time.monotonic()
        while time.monotonic() < end and time.monotonic() - on < 8:
            time.sleep(.3)
            rgb = self.grab()
            if not self.in_battle(rgb):
                return
            if auto_lit(rgb):
                on = time.monotonic()

    def choose(self, rgb: bytes, r: random.Random, count: dict, first: int):
        """The answer to a waiting screen: (kind, a click or a key)."""
        def times(kind: str) -> int:
            """Counts the windows of one kind seen so far (0 for the first)."""
            count[kind] = count.get(kind, 0) + 1
            return count[kind] - 1
        council = self.mem(L.COUNCIL_STATE, 1)[0]
        known = next((n for n, (box, sha, _) in L.KNOWN.items() if self.crop(rgb, (box,)) == sha), None)
        if known == 'research' and (k := times(known)) < 12:
            return known, (r.choice([250, 480]), 76 + 105 * r.randrange(4) + 15 * r.randrange(3))
        if known == 'colony':
            return known, 'ESC' if times(known) % 4 < 3 else FULL_SCREEN_CLOSE
        if known:
            todo = L.KNOWN[known][2]
            return known, todo[times(known) % len(todo)]
        if self.on_map(rgb):
            if self.crop(rgb, (STAR_BOX_CLOSE,)) == STAR_BOX_HASH:
                k, found = times('site'), planets(rgb)
                return 'site', (441, 352) if k % 4 == 3 or not found else found[(k + first) % len(found)]
            if lit(rgb) > 7500:
                return 'map', SUMMARY_CLOSE
            k = times('map') % 3
            some = [YES_BOX, HIRE_YES] if k == 0 else [YES_BOX, HIRE_YES, (250, 346), BOMB, 'ENTER', 'ESC', (320, 240), (320, 280),
                                                       (300, 360), (260, 390)]
            return 'map', (318, 316) if k == 1 else r.choice(some)
        if council in L.COUNCIL:                # the vote; a foreign ruler is refused, or the game is over
            return 'council', {2: (253, 427 + 21 * r.randrange(3)), 4: (253, 448)}.get(council, (320, 300))
        if self.in_battle(rgb) and self.by_hand and (k := times('hand')) < HAND_CLICKS:
            return 'hand', HAND_DONE if k % 3 == 2 else (r.randrange(40, 600), r.randrange(30, 330))
        if self.in_battle(rgb):
            return 'battle', AUTO if times('battle') % 5 < 4 else BATTLE_DONE
        mid = (320, 240)
        return 'full', (mid, mid, (100, 145), mid, (60, 313), mid, (45, 166), 'ESC', (318, 309), FULL_SCREEN_CLOSE, 'ENTER',
                        (100, 166), (230, 436))[times('full') % 13]     # the last: No to a ruling of the council

    def human_turn(self, turn: int, r: random.Random) -> list:
        """TURN and the answers of somebody who wants something: [kind, screen number, answer, seconds]."""
        date, answers, count, again, first = self.u32(L.STARDATE), [], {}, 0, r.randrange(5)
        self.click(L.TURN, .2)
        self.move(*L.PARK)
        start = time.monotonic()
        while time.monotonic() - start < 700:
            moved = self.u32(L.STARDATE) != date
            rgb = self.wait_idle(.8 if moved else 1.1 if answers else 2.5, 240)
            free = self.on_map(rgb) and not self.box(rgb)
            if free and self.u32(L.STARDATE) == date:
                rgb = self.wait_idle(2.5, 240)
                free = self.on_map(rgb) and not self.box(rgb)
            moved = self.u32(L.STARDATE) != date
            if free and moved:                  # a last box may still come
                end = time.monotonic() + (3.5 if answers else 1.2)
                while free and time.monotonic() < end:
                    time.sleep(.2)
                    free = self.on_map()
                if free and not self.box(self.grab()):
                    return answers
                continue
            if free and again < 1 + len(answers):       # the click came too early, or a box ate it
                again += 1
                self.click(L.TURN, .2)
                self.move(*L.PARK)
                continue
            if len(answers) > 90:
                raise L.Stuck(f'turn {turn}: more than 90 screens, the game has probably ended')
            kind, a = self.choose(rgb, r, count, first)
            self.picture(f'hr-{turn:03d}-{len(answers)}', rgb)
            self.keep(f'a{turn:03d}-{len(answers)}', rgb)
            screen = int.from_bytes(self.mem(SCREEN_ID, 2), 'little')
            if not isinstance(a, str):
                self.move(*a)
                a = L.H.game_pointer(self.inst)
            answers.append([kind, screen, a, round(time.monotonic() - start, 1)])
            self.act(a)
            self.move(*L.PARK)
            if kind == 'hand':
                time.sleep(HAND_PAUSE)          # flights, shots and the enemy's turn
            if kind == 'battle':
                self.watch_battle()
        raise L.Stuck(f'turn {turn} did not end')


def play_turn(g: Human, out: Path, t: int, seed: int, count: int, blocked: list) -> dict:
    """One turn: the human's orders, the next turn, its windows, then the save."""
    d = (out / f't{t:03d}.GAM').read_bytes()
    rec: dict = {'t': t, 'orders': [], 'answers': []}
    g.turn, g.steps_done = t, 0
    if int.from_bytes(d[0x29:0x2D], 'little') == FIRST_TURN:                # the home star wants a name
        rec['orders'].append(['name', [g.step(U.key('ENTER', 'l'))]])
    time.sleep(1)
    if left := g.home():
        rec['orders'].append(['open', left])
    date = g.u32(L.STARDATE)
    for kind, steps in U.plan(d, seed, count):
        rec['orders'].append([kind, [g.step(st) for st in steps] + g.home()])
    if g.u32(L.STARDATE) != date:
        rec['turned'] = True                    # a stray click ended the turn: not to be compared
    g.save(out / f'o{t:03d}.GAM')
    rec['blocked_o'] = blocked[:]
    blocked.clear()
    rec['answers'] = g.human_turn(t, random.Random(seed))
    g.keep(f'm{t:03d}')
    g.save(out / f't{t + 1:03d}.GAM')
    rec['blocked_t'] = blocked[:]
    blocked.clear()
    return rec


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('id', type=int)
    ap.add_argument('out', type=Path)
    ap.add_argument('turns', type=int)
    ap.add_argument('seed', type=int)
    ap.add_argument('--load', type=Path, required=True, help='the save the game starts from')
    ap.add_argument('--actions', type=int, default=3, help='different actions per turn')
    ap.add_argument('--by-hand', action='store_true', help='fight the first clicks of every battle by hand')
    ap.add_argument('--pictures', action='store_true', help='keep a picture before every order and answer')
    a = ap.parse_args(argv[1:])
    a.out.mkdir(parents=True, exist_ok=True)
    if not (a.out / 't000.GAM').exists():
        shutil.copyfile(a.load, a.out / 't000.GAM')
    blocked: list = []
    fails = 0
    with (a.out / 'log.jsonl').open('a', encoding='utf-8') as lines, (a.out / 'log.txt').open('a', encoding='utf-8') as text:
        def log(m: str) -> None:
            if 'blocked' in m:
                blocked.append(m)
            text.write(m + '\n')
            text.flush()
            print(m, flush=True)
        g = Human(a.id, log)
        g.by_hand = a.by_hand
        if a.pictures:
            g.pics = a.out / 'pics'
            g.pics.mkdir(exist_ok=True)
        while (t := int(max(a.out.glob('t*.GAM')).stem[1:])) < a.turns and fails <= STUCK_LIMIT:
            try:
                save = a.out / f't{t:03d}.GAM'
                g.boot(save)
                g.load_first(save)
                g.map_hash, g.base, fresh = L.MAP_HASH, None, True
                while t < a.turns:
                    begin = time.monotonic()
                    rec = play_turn(g, a.out, t, a.seed * 1000 + t + 7777 * fails, a.actions, blocked)
                    rec['fresh'], fresh, fails = fresh, False, 0
                    lines.write(json.dumps(rec) + '\n')
                    lines.flush()
                    log(f't{t} {[k for k, _ in rec["orders"]]} {time.monotonic() - begin:.0f} s answers {rec["answers"]}')
                    t += 1
            except (L.Stuck, OSError, SystemExit) as e:
                fails += 1
                log(f'stuck at {t}: {e!r} {g.picture(f"hr-stuck-{t}-{fails}") if g.x else ""}')
        g.stop()
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
