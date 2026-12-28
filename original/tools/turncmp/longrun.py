#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Long recorded games of the original 1.31 (English): one save per turn, for hundreds of turns. Runs INSIDE WSL.

    longrun.py game ID OUTDIR TURNS (--load SAVE.GAM | --new KEY=VALUE,...)    a game, OUTDIR/tNNN.GAM after every turn
    longrun.py new  ID OUTDIR LIST.txt                                         one save per new game of the list
    longrun.py stop ID

Like ai_turns_original.py, but without a wsl.exe call per click: the X connection stays open, the pointer is read back over
REST, the end of a turn is seen in the game's own stardate and generator state. That makes a turn 5 to 10 times faster. The
human empire does nothing; every question is answered by script (refused where possible) and logged with a picture in
original/capture/headless-ID/. OUTDIR/log.txt says per turn which boxes were answered: those answers are the only thing
between the saves of turn N and N + 1 that is not the turn itself.

KEYs of a new game: seed, size 0..3, age 0..2, players 2..8, difficulty 0..4, tech 0..2, race (index in the race list 0..12),
tactical, events, antarans 0/1. The saves are the player's game data: keep OUTDIR under local/.
"""
from __future__ import annotations

import argparse
import hashlib
import shutil
import struct
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'headless'))
import moo2headless as H  # noqa: E402

DATA = 0x21E000                                  # DOSBox linear address - data address of the 1.31 English EXE
STARDATE, RNG, FIXED_SEED, SETTINGS = 0x18AFD8, 0x1B1E34, 0x18B27C, 0x191CB0
GALAXY_SEED = 0x191CB6
SAVE_SIZE = 208000
W = 640

MAP_BOXES = ((240, 5, 320, 22), (10, 436, 230, 470))      # GAME title and the button bar: visible under map overlays too
MAP_HASH = '53eb043bae6adcfdff4bf2498c17d0d58980fa9f'
TURN = (578, 453)
GAME_MENU, MENU_SAVE, SLOT4, SLOT_OK = (270, 14), (230, 82), (260, 147), (215, 373)
PARK = (300, 300)
# answers tried in turn while the game waits: on the map (a box over it), on a full screen
ON_MAP = ((250, 346), 'ENTER', (320, 240), 'ESC')
FULL = ((320, 240), (320, 240), (60, 313), (45, 166), 'ESC', (318, 309), (560, 458), 'ENTER')
# screens told by a part of their picture: (box, SHA-1 of its RGB bytes, answers)
KNOWN = {'research': ((330, 12, 460, 26), 'f176ad153557a80f1ebd14c3ad83237d052aa6f1', ((300, 300), (318, 309))),
         'colony': ((558, 462, 622, 474), 'd318601cb5bda5a55f0851cbbdd5e3994e5dc148', ((590, 468), (370, 313)))}


class Stuck(Exception):
    """The original did not react as expected."""
    pass


class Game:
    """One headless DOSBox instance with the game, driven by mouse, keys and the REST API."""
    def __init__(self, n: int, log):
        self.inst, self.log, self.n = H.Instance(n), log, n
        self.x = None
        self.map_hash = None
        self.pictures = 0

    # --- process ---
    def boot(self, save: Path | None = None):
        self.stop()
        H.cmd_start(argparse.Namespace(id=self.n, fresh=True))
        if save:
            shutil.copyfile(save, self.inst.save / 'SAVE1.GAM')
        H.cmd_boot(argparse.Namespace(id=self.n, name='longrun-menu', config='test', intro_wait=14.0, timeout=150.0))
        self.inst.focus()
        self.x = H.X11(self.n)
        time.sleep(1)

    def stop(self):
        """Closes the X connection and stops the instance."""
        if self.x:
            self.x.close()
            self.x = None
        H.stop_instance(self.inst)

    # --- memory ---
    def mem(self, va: int, n: int) -> bytes:
        return self.inst.api(f'memory/{hex(va + DATA)}/{n}')

    def poke(self, va: int, data: bytes):
        """Writes guest memory at a data address."""
        self.inst.api(f'memory/{hex(va + DATA)}', data)

    def u32(self, va: int) -> int:
        return struct.unpack('<I', self.mem(va, 4))[0]

    # --- input ---
    def move(self, x: int, y: int):
        for k in range(12):
            px, py = H.game_pointer(self.inst)
            dx, dy = x - px, y - py
            if abs(dx) <= 1 and abs(dy) <= 1:
                return
            gx = round(dx * H.EXACT_GAIN) or (dx > 0) - (dx < 0)
            gy = round(dy * H.EXACT_GAIN) or (dy > 0) - (dy < 0)
            n = max(1, max(abs(gx), abs(gy)) // 40)
            sx = sy = 0
            for i in range(1, n + 1):
                self.x.move(gx * i // n - sx, gy * i // n - sy)
                sx, sy = gx * i // n, gy * i // n
                self.x.sync()
                time.sleep(0.004)
            time.sleep(0.06 + 0.04 * k)

    def click(self, xy, wait=0.4):
        """Moves to a point and clicks, with the timing the game needs."""
        self.move(*xy)
        self.x.button(1, True)
        self.x.sync()
        time.sleep(0.09)
        self.x.button(1, False)
        self.x.sync()
        time.sleep(wait)

    def key(self, name: str, wait=0.4):
        """Presses a named key."""
        c = H.NAMED[name]
        self.x.key(c, True)
        self.x.sync()
        time.sleep(0.05)
        self.x.key(c, False)
        self.x.sync()
        time.sleep(wait)

    def act(self, a):
        """An answer: a key name or a point to click."""
        if isinstance(a, str):
            self.key(a)
        else:
            self.click(a)

    # --- picture ---
    def grab(self) -> bytes:
        return self.x.grab()[2]

    @staticmethod
    def crop(rgb: bytes, boxes) -> str:
        """Hash of the screen parts given as boxes."""
        h = hashlib.sha1()
        for x0, y0, x1, y1 in boxes:
            for y in range(y0, y1):
                h.update(rgb[(y * W + x0) * 3:(y * W + x1) * 3])
        return h.hexdigest()

    def on_map(self, rgb=None) -> bool:
        """The galaxy map is shown."""
        return self.crop(rgb or self.grab(), MAP_BOXES) == self.map_hash

    def answer(self, rgb: bytes, count: dict):
        """What to do about a waiting picture; `count` remembers how often each kind was answered."""
        kind, answers = ('map', ON_MAP) if self.on_map(rgb) else ('full', FULL)
        for name, (box, sha, todo) in KNOWN.items():
            if self.crop(rgb, (box,)) == sha:
                kind, answers = name, todo
        if kind == 'full' and (state := self.mem(COUNCIL_STATE, 1)[0]) in COUNCIL:
            return COUNCIL[state]
        k = count.get(kind, 0)
        count[kind] = k + 1
        return answers[k % len(answers)]

    def picture(self, name: str, rgb=None):
        """Writes the screen as PNG into the capture folder."""
        self.pictures += 1
        p = self.inst.capture / f'{name}.png'
        H.write_png(p, 640, 480, rgb or self.grab())
        return p

    def wait_idle(self, quiet=0.8, limit=300.0) -> bytes:
        """Until neither the generator, the stardate nor the map's frame has changed for `quiet` seconds. (The whole
        picture never rests: the stars of the map twinkle.) A full screen may draw from the generator all the time (an
        ambassador's light): it counts as waiting after 1.5 seconds."""
        full_since = None
        end, since, last = time.monotonic() + limit, time.monotonic(), None
        while True:
            rgb = self.grab()
            now = (self.mem(RNG, 4), self.mem(STARDATE, 4), self.crop(rgb, MAP_BOXES))
            if self.map_hash is None or now[2] == self.map_hash:
                full_since = None
            elif full_since is None:
                full_since = time.monotonic()
            elif time.monotonic() - full_since > 1.5:
                return rgb
            if now != last:
                last, since = now, time.monotonic()
            elif time.monotonic() - since > quiet or time.monotonic() > end:
                return rgb
            time.sleep(0.1)

    # --- game ---
    def learn_map(self):
        self.move(*PARK)
        time.sleep(0.4)
        self.map_hash = self.crop(self.grab(), MAP_BOXES)

    def load_first(self, save: Path):
        """Loads a save from the main menu and waits for the map."""
        self.click((490, 205), 2.0)
        self.click((300, 80), 1.0)
        want = struct.unpack_from('<I', save.read_bytes(), 0x257)[0]
        self.click((250, 400), 0.5)
        end = time.monotonic() + 60
        while self.u32(RNG) != want:
            if time.monotonic() > end:
                raise Stuck('the save did not load')
            time.sleep(0.2)
        time.sleep(3)
        self.learn_map()

    def save(self, dest: Path):
        """Saves the game through the menu into slot 4 and copies the file to dest."""
        f = self.inst.save / 'SAVE4.GAM'
        count: dict = {}
        for attempt in range(20):
            f.unlink(missing_ok=True)
            self.move(*PARK)
            rng = self.u32(RNG)
            self.click(GAME_MENU, 0.7)
            self.click(MENU_SAVE, 0.7)
            self.click(SLOT4, 0.4)
            self.click(SLOT_OK, 0.2)
            end = time.monotonic() + 4
            while time.monotonic() < end:
                if f.exists() and f.stat().st_size == SAVE_SIZE:
                    time.sleep(0.25)
                    d = f.read_bytes()
                    if len(d) == SAVE_SIZE:
                        if struct.unpack_from('<I', d, 0x257)[0] != rng:
                            self.log(f'  the generator moved while saving ({rng:#x})')
                        dest.write_bytes(d)
                        self.back_to_map()
                        return
                time.sleep(0.1)
            rgb = self.grab()
            p = self.picture(f'lr-save-{attempt}', rgb)
            a = self.answer(rgb, count)
            self.log(f'  save blocked, answer {a} ({p.name})')
            self.act(a)
            time.sleep(0.5)
        raise Stuck('saving never worked')

    def back_to_map(self):
        """Closes whatever lies over the map."""
        for k in range(10):
            self.move(*PARK)
            time.sleep(0.3)
            if self.on_map():
                return
            if k > 2:
                self.key('ESC')
        raise Stuck('not back on the map')

    def end_turn(self, turn: int, limit=600.0) -> list:
        """Presses the turn button and answers every window until the new turn stands; returns the answers."""
        date = self.u32(STARDATE)
        answers = []
        self.click(TURN, 0.2)
        self.move(*PARK)
        start = time.monotonic()
        again, count = 0, {}
        while time.monotonic() - start < limit:
            rgb = self.wait_idle(0.8 if self.u32(STARDATE) != date else 2.5, 240)
            m = self.on_map(rgb)
            moved = self.u32(STARDATE) != date
            if m and moved:
                return answers
            if m and again < 1 + len(answers):         # the click came too early, or a window ate it
                self.log('  TURN again')
                again += 1
                self.click(TURN, 0.2)
                self.move(*PARK)
                continue
            if len(answers) > 60:       # the game is over: the credits run behind the main menu
                raise Stuck(f'turn {turn}: more than 60 screens, the game has probably ended')
            a = self.answer(rgb, count)
            p = self.picture(f'lr-{turn:03d}-{len(answers)}', rgb)
            answers.append((p.name, a))
            self.act(a)
            self.move(*PARK)
        raise Stuck(f'turn {turn} did not end')

    def new_game(self, o: dict):
        """From the main menu to the map of a new game (the home star question answered)."""
        self.poke(FIXED_SEED, struct.pack('<I', o['seed']))
        self.click((490, 228), 2.0)
        for k, (pos, first, count) in DIALOG.items():
            for _ in range((o.get(k, first) - first) % count):
                self.click(pos, 0.25)
        for k, (pos, first) in SWITCHES.items():
            if o.get(k, first) != first:
                self.click(pos, 0.25)
        self.click((480, 403), 2.0)
        self.click(RACES[o.get('race', 6)], 2.0)
        self.click((322, 238), 2.0)
        self.click((137, 190), 1.0)
        end = time.monotonic() + 180
        while self.u32(GALAXY_SEED) != o['seed'] or self.u32(RNG) != o['seed']:     # the map ends with this state
            if time.monotonic() > end:
                raise Stuck('no galaxy')
            time.sleep(0.3)
        self.wait_idle(1.5, 60)
        self.key('ENTER', 1.0)                  # the home star's name
        got = self.mem(SETTINGS - 1, 7) + self.mem(0x191BDE, 1)
        full = {**{k: v[1] for k, v in DIALOG.items()}, **{k: v[1] for k, v in SWITCHES.items()}, **o}
        want = bytes([full['antarans'], full['difficulty'], full['players'], full['size'], full['age'],
                      1 - full['tactical'], full['tech'], full['events']])
        if got != want:
            raise Stuck(f'settings {got.hex()}, wanted {want.hex()}')
        self.learn_map()


# dialog of a new game: position of the button, the value a fresh program shows, number of values
DIALOG = {'difficulty': ((165, 155), 0, 5), 'size': ((323, 155), 1, 4), 'age': ((475, 155), 1, 3),
          'players': ((165, 300), 5, 7), 'tech': ((323, 300), 1, 3)}
SWITCHES = {'tactical': ((467, 280), 0), 'events': ((467, 315), 1), 'antarans': ((467, 350), 1)}
RACES = [(410 if k < 7 else 538, 112 + 48 * (k % 7)) for k in range(13)]


# the council's screen state: 2 the human's vote (abstain, the third line), 4 the result (refused when it asks, the second line); anything else is read on.
# Line k answers from y 417 + 21 k to 437 + 21 k (docs/re/council-screens.md); up to 2026-12-28 the points lay one line too high.
COUNCIL_STATE, COUNCIL = 0x1920DE, {1: (320, 300), 2: (253, 469), 3: (320, 300), 4: (253, 448), 5: (320, 300), 6: (320, 300)}


def options(text: str) -> dict:
    """Parses "KEY=VALUE KEY=VALUE" into numbers."""
    return {k: int(v, 0) for k, v in (t.split('=') for t in text.replace(',', ' ').split())}


def play(g: Game, out: Path, first: int, turns: int) -> None:
    """Plays the turns and keeps one save per turn, with a log in the output folder."""
    with (out / 'log.txt').open('a', encoding='utf-8') as f:
        def log(m):
            f.write(m + '\n')
            f.flush()
            print(m, flush=True)
        g.log = log
        for t in range(first, first + turns):
            t0 = time.monotonic()
            answers = g.end_turn(t)
            t1 = time.monotonic()
            g.save(out / f't{t:03d}.GAM')
            log(f'turn {t} date {g.u32(STARDATE)} rng {g.u32(RNG):#010x} {t1 - t0:.1f}+{time.monotonic() - t1:.1f} s '
                f'answers {answers}')


def main(argv) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=('game', 'new', 'more', 'stop'))
    ap.add_argument('id', type=int)
    ap.add_argument('out', nargs='?', type=Path)
    ap.add_argument('arg', nargs='?', help='game, more: number of turns; new: list file, one "NAME KEY=VALUE ..." per line')
    ap.add_argument('--load', type=Path)
    ap.add_argument('--new', type=options)
    ap.add_argument('--first', type=int, default=1, help='number of the first turn (file names; more finds it itself)')
    a = ap.parse_args(argv[1:])
    g = Game(a.id, lambda m: print(m, flush=True))
    if a.cmd == 'stop':
        g.stop()
        return 0
    a.out.mkdir(parents=True, exist_ok=True)
    if a.cmd == 'new':
        bad = 0
        for line in Path(a.arg).read_text().splitlines():
            if not line.strip() or (a.out / f'{line.split()[0]}.GAM').exists():
                continue
            name, rest = line.split(None, 1)
            for _ in range(2):
                try:
                    g.boot()
                    g.new_game(options(rest))
                    g.save(a.out / f'{name}.GAM')
                    print(name, 'ok', flush=True)
                    break
                except (Stuck, OSError, SystemExit) as e:
                    print(name, 'failed:', e, flush=True)
            else:
                bad += 1
        g.stop()
        return 1 if bad else 0
    try:
        if a.cmd == 'more':                      # the instance still runs and shows the map
            g.x = H.X11(a.id)
            g.map_hash = MAP_HASH
            count: dict = {}
            while not g.on_map(rgb := g.wait_idle()):
                g.act(answer := g.answer(rgb, count))
                g.move(*PARK)
                g.log(f'open screen answered {answer}')
            now = g.u32(STARDATE) - 35000
            if not (a.out / f't{now:03d}.GAM').exists():
                g.save(a.out / f't{now:03d}.GAM')
            a.first = now + 1
        elif a.load:
            g.boot(a.load)
            g.load_first(a.load)
        else:
            g.boot()
            g.new_game(a.new)
            g.save(a.out / 't000.GAM')
        play(g, a.out, a.first, int(a.arg))
    except Stuck as e:
        print('stuck:', e, g.picture('lr-stuck'), flush=True)
        return 1                                 # the instance goes on running: look, answer, then `more`
    g.stop()
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
