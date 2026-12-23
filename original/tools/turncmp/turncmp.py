#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Turn comparison harness for the original Master of Orion II 1.31 (issue #36).

Starts the original headless (WSL + Xvfb + DOSBox Staging, see original/tools/headless), loads a save through the
game's own load screen, pins the RNG state to a fixed seed over the DOSBox REST API, ends one turn, saves to a slot
and copies the before / after save files into local/tmp/turncmp/runs/<run>/. Two runs can then be compared with
savecmp.py. Python 3 stdlib only, runs on Windows (`py -3 -I`), drives WSL through wsl.exe.

  turncmp.py run --save SAVE.GAM --seed 0x12345678 --run NAME --id 3       one run
  turncmp.py compare RUN_A RUN_B [--json]                                    compare the after-saves of two runs
  turncmp.py verify --save SAVE.GAM --seed 0x1234 --other-seed 0x5678      determinism proof (ids 3,4,5 in parallel)

Exit codes: 0 ok / identical, 1 saves differ, 2 usage or setup error, 3 the game did not behave as expected
(screenshot path in the message), 4 timeout.
Game data (saves, screenshots) stays in git-ignored folders; nothing is written outside local/ and original/capture.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.request
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import savecmp  # noqa: E402

HERE = Path(__file__).resolve()
HEADLESS = HERE.parents[1] / 'headless' / 'moo2headless.py'
ALLOWED_IDS = (3, 4, 5)         # instance ids reserved for this tool (other agents use other ids)
RNG_ADDR = int(os.environ.get('MOO2_RNG_ADDR', '0x3CFE34'), 0)  # 1.31 English; other builds: set MOO2_RNG_ADDR # rng_state in DOSBox linear memory (docs/re/rng.md, 1.31 English install)
SEED_OFFSET = 0x257             # RNG state inside a save file (verified 2026-12-13)
STARDATE_OFFSET = 0x29          # stardate x10, u16 (verified 2026-12-13)
BEFORE_SLOT, AFTER_SLOT = 4, 5  # in-game save slots used for the before / after states (the load uses slot 1)

# UI geometry in 640x480 game pixels (verified in the 1.31 English install, 2026-12-13)
MAIN_LOAD = (490, 205)
LOAD_SLOT1_Y, SLOT_STEP = 80, 31.3      # main-menu load screen: slot n at y = 80 + 31.3 (n-1)
LOAD_BUTTON = (250, 400)
GAME_MENU = (270, 14)
MENU_SAVE, MENU_LOAD = (230, 82), (340, 82)
SAVE_SLOT1_Y = 53                       # in-game save/load dialog: slot n at y = 53 + 31.3 (n-1)
DLG_BUTTON = (215, 373)                 # SAVE / LOAD button of the in-game dialog
TURN_BUTTON = (578, 453)
TITLE_BOX = (240, 5, 320, 22)           # "GAME" title of the galaxy screen: proves we are on the map
STARDATE_BOX = (545, 25, 615, 42)       # stardate readout


class HarnessError(Exception):
    """Failure of the harness with its exit code."""
    def __init__(self, msg: str, code: int = 3):
        super().__init__(msg)
        self.code = code


def find_repo() -> Path:
    """The main checkout: the one that has original/install and original/cd."""
    for p in HERE.parents:
        if (p / 'original' / 'install').is_dir() and (p / 'original' / 'cd').is_dir():
            return p
    raise HarnessError('main repo with original/install not found above this script', 2)


try:
    REPO = find_repo()
except HarnessError:  # e.g. on a build machine: reading pictures works without the game, `main` still stops with the reason
    REPO = HERE.parents[3]
RUNS = REPO / 'local' / 'tmp' / 'turncmp' / 'runs'


def wsl_path(p: Path) -> str:
    """Windows path as WSL sees it."""
    s = str(p.resolve())
    return f'/mnt/{s[0].lower()}{s[2:].replace(chr(92), "/")}'


def read_png(path: Path) -> tuple[int, int, bytes]:
    """Minimal PNG reader (8-bit RGB / RGBA, non-interlaced) -> (w, h, RGB bytes)."""
    d = path.read_bytes()
    if d[:8] != b'\x89PNG\r\n\x1a\n':
        raise HarnessError(f'{path} is not a PNG', 3)
    pos, idat, w = 8, b'', 0
    while pos < len(d):
        ln, kind = struct.unpack_from('>I4s', d, pos)
        body = d[pos + 8: pos + 8 + ln]
        if kind == b'IHDR':
            w, h, depth, ctype, _, _, inter = struct.unpack('>IIBBBBB', body)
            if depth != 8 or ctype not in (2, 6) or inter:
                raise HarnessError(f'unsupported PNG format in {path}: depth {depth}, type {ctype}', 3)
        elif kind == b'IDAT':
            idat += body
        pos += 12 + ln
    bpp = 3 if ctype == 2 else 4
    raw = zlib.decompress(idat)
    stride, out, prev = w * bpp, bytearray(), bytearray(w * bpp)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        out += line if bpp == 3 else b''.join(line[i:i + 3] for i in range(0, stride, 4))
    return w, h, bytes(out)


def crop_hash(rgb: bytes, w: int, box: tuple[int, int, int, int]) -> str:
    """Hash of one screen box of an RGB picture."""
    x0, y0, x1, y1 = box
    return hashlib.sha1(b''.join(rgb[(y * w + x0) * 3:(y * w + x1) * 3] for y in range(y0, y1))).hexdigest()


class Instance:
    """One headless DOSBox instance, driven through moo2headless.py (wsl.exe) and its REST API."""

    def __init__(self, n: int, log):
        if n not in ALLOWED_IDS:
            raise HarnessError(f'--id must be one of {ALLOWED_IDS} (the ids reserved for this tool), got {n}', 2)
        self.id, self.port, self.log = n, 8086 + n, log
        self.save_dir = REPO / 'local' / 'headless' / str(n) / 'save'
        self.capture = REPO / 'original' / 'capture' / f'headless-{n}'

    def hl(self, *args, check=True, timeout=240) -> str:
        """Runs a command of the headless runner in WSL and returns its output."""
        env = dict(os.environ, MOO2_AGENT=f'turncmp-{self.id}')
        fwd = ['MOO2_AGENT'] + [k for k in ('MOO2_INSTALL', 'MOO2_EXE') if k in env]
        env['WSLENV'] = env.get('WSLENV', '') + (':' if env.get('WSLENV') else '') + ':'.join(fwd)
        r = subprocess.run(['wsl.exe', '-d', os.environ.get('MOO2_WSL_DISTRO', 'Ubuntu'), '--exec', 'python3',
                            wsl_path(HEADLESS), *map(str, args)], capture_output=True, text=True, env=env,
                           timeout=timeout)
        if check and r.returncode:
            raise HarnessError(f'moo2headless {" ".join(map(str, args))} failed ({r.returncode}): '
                               f'{(r.stdout + r.stderr).strip()[-400:]}', 2)
        return r.stdout.strip()

    def click(self, xy, wait=1.5):
        """Click at a point, then give the game time."""
        self.hl('mouse', '--id', self.id, *xy)
        time.sleep(wait)

    def mem(self, addr: int, n: int) -> bytes:
        """Reads guest memory over the REST API."""
        return urllib.request.urlopen(f'http://127.0.0.1:{self.port}/api/v1/memory/{hex(addr)}/{n}',
                                      timeout=10).read()

    def put(self, addr: int, data: bytes):
        """Writes guest memory over the REST API."""
        req = urllib.request.Request(f'http://127.0.0.1:{self.port}/api/v1/memory/{hex(addr)}', data=data,
                                     method='PUT', headers={'Content-Type': 'application/octet-stream'})
        urllib.request.urlopen(req, timeout=10).read()

    def rng(self) -> int:
        """Current generator state of the game."""
        return int.from_bytes(self.mem(RNG_ADDR, 4), 'little')

    def snap(self, name: str) -> tuple[int, bytes]:
        """Takes a screenshot; returns width and RGB bytes."""
        p = Path(self.hl('snap', '--id', self.id, name).splitlines()[-1].strip())
        local = self.capture / f'{name}.png'
        w, _, rgb = read_png(local if local.exists() else p)
        return w, rgb

    def slot_file(self, n: int) -> Path:
        return self.save_dir / f'SAVE{n}.GAM'

    def stop(self):
        self.hl('stop', '--id', self.id, check=False)


def wait_until(cond, timeout: float, what: str, step=0.5):
    """Polls cond until it gives a true value or the time is up."""
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        v = cond()
        if v:
            return v
        time.sleep(step)
    raise HarnessError(f'timeout after {timeout:.0f} s waiting for {what}', 4)


def run_turn(save: Path, seed: int | None, run: str, inst_id: int, load_slot: int = 1, turns: int = 1,
             keep_running=False, verbose=False) -> dict:
    """One full run: boot, load `save`, pin the seed, end one turn, save, copy the files. Returns run.json."""
    t0 = time.monotonic()
    out = RUNS / run
    log_lines: list[str] = []

    def log(msg):
        line = f'[{time.monotonic() - t0:6.1f}s] [{run}] {msg}'
        log_lines.append(line)
        if verbose:
            print(line, flush=True)

    src = save.read_bytes()
    if len(src) != savecmp.EXPECTED_SIZE:
        raise HarnessError(f'{save}: {len(src)} bytes, expected {savecmp.EXPECTED_SIZE} (a 1.31 save)', 2)
    saved_seed = int.from_bytes(src[SEED_OFFSET:SEED_OFFSET + 4], 'little')
    inst = Instance(inst_id, log)
    out.mkdir(parents=True, exist_ok=True)
    info: dict = {'run': run, 'instance': inst_id, 'source_save': str(save), 'source_sha256':
                  hashlib.sha256(src).hexdigest(), 'seed_requested': seed, 'seed_in_save': saved_seed, 'turns': turns,
                  'stardate_before': int.from_bytes(src[STARDATE_OFFSET:STARDATE_OFFSET + 2], 'little') / 10}
    try:
        inst.stop()
        inst.hl('start', '--id', inst.id, '--fresh')
        shutil.copyfile(save, inst.slot_file(load_slot))
        log('booting the game')
        info['boot'] = inst.hl('boot', '--id', inst.id, f'turncmp-{run}-menu', timeout=240).splitlines()[0:2]
        state = json.loads((REPO / 'local' / 'headless' / str(inst.id) / 'state.json').read_text())
        info['exe'] = state.get('exe')
        time.sleep(2)

        log('loading the save through the load screen')
        inst.click(MAIN_LOAD, 2.5)
        inst.click((300, round(LOAD_SLOT1_Y + SLOT_STEP * (load_slot - 1))), 1)
        inst.click(LOAD_BUTTON, 0.5)
        # the game restores the saved RNG state when it loads (verified): that proves the load finished
        wait_until(lambda: inst.rng() == saved_seed, 40, f'the load (RNG state == saved seed 0x{saved_seed:08x})')
        time.sleep(3)
        w, rgb = inst.snap(f'turncmp-{run}-loaded')
        title0, date0 = crop_hash(rgb, w, TITLE_BOX), crop_hash(rgb, w, STARDATE_BOX)
        if not _same_title(inst, run, title0):
            raise HarnessError(f'after the load the galaxy map is not shown (see {inst.capture}/turncmp-{run}-loaded.png); '
                               'the save may need a prompt (new game: home star name) answered first', 3)

        if seed is not None:
            inst.put(RNG_ADDR, seed.to_bytes(4, 'little'))
        info['rng_before_turn'] = inst.rng()
        if seed is not None and info['rng_before_turn'] != seed:
            raise HarnessError(f'RNG state is 0x{info["rng_before_turn"]:08x} after writing 0x{seed:08x}', 3)
        log(f'RNG state before the turn 0x{info["rng_before_turn"]:08x}')

        before = save_slot(inst, BEFORE_SLOT, log)
        if inst.rng() != info['rng_before_turn']:
            raise HarnessError(f'saving moved the RNG state: 0x{info["rng_before_turn"]:08x} -> 0x{inst.rng():08x}', 3)
        t_turn = time.monotonic()
        for k in range(turns):
            inst.click(TURN_BUTTON, 0.5)
            inst.hl('mouse', '--id', inst.id, 300, 440, 'move')        # park the pointer away from the readouts
            seen: list[str] = []

            def turn_done():
                w, rgb = inst.snap(f'turncmp-{run}-turn')
                title, date = crop_hash(rgb, w, TITLE_BOX), crop_hash(rgb, w, STARDATE_BOX)
                seen.append(f'{title[:6]}/{date[:6]}')
                if title == title0 and date != date0:
                    # stable for one more look (the readout may still be animating)
                    time.sleep(1.5)
                    w2, rgb2 = inst.snap(f'turncmp-{run}-turn')
                    return crop_hash(rgb2, w2, STARDATE_BOX) == date and date
                return False
            try:
                date0 = wait_until(turn_done, 90, 'the turn to finish (stardate readout changed on the galaxy map)', 1.0)
            except HarnessError as e:
                raise HarnessError(f'{e}; the game shows something else, probably a dialog (see '
                                   f'{inst.capture}/turncmp-{run}-turn.png); seen {seen[-4:]}; turn {k + 1} of {turns}',
                                   3) from e
            log(f'turn {k + 1} of {turns} finished, RNG state 0x{inst.rng():08x}')
        info['turn_seconds'] = round(time.monotonic() - t_turn, 1)
        info['rng_after_turn'] = inst.rng()
        log(f'turn finished after {info["turn_seconds"]} s, RNG state 0x{info["rng_after_turn"]:08x}')

        after = save_slot(inst, AFTER_SLOT, log)
        (out / 'before.GAM').write_bytes(before)
        (out / 'after.GAM').write_bytes(after)
        shutil.copyfile(save, out / 'source.GAM')
        info.update(before_sha256=hashlib.sha256(before).hexdigest(), after_sha256=hashlib.sha256(after).hexdigest(),
                    stardate_after=int.from_bytes(after[STARDATE_OFFSET:STARDATE_OFFSET + 2], 'little') / 10,
                    seed_in_after_save=int.from_bytes(after[SEED_OFFSET:SEED_OFFSET + 4], 'little'),
                    seed_in_before_save=int.from_bytes(before[SEED_OFFSET:SEED_OFFSET + 4], 'little'),
                    seconds=round(time.monotonic() - t0, 1), ok=True)
    except HarnessError as e:
        info.update(ok=False, error=str(e))
        raise
    finally:
        (out / 'run.json').write_text(json.dumps(info, indent=1))
        (out / 'run.log').write_text('\n'.join(log_lines))
        if not keep_running:
            inst.stop()
    return info


def save_slot(inst: Instance, slot: int, log) -> bytes:
    """Game menu -> SAVE GAME -> slot row -> SAVE button; returns the new file's bytes."""
    log(f'saving to slot {slot}')
    f = inst.slot_file(slot)
    f.unlink(missing_ok=True)
    inst.click(GAME_MENU, 2)
    inst.click(MENU_SAVE, 2)
    inst.click((260, round(SAVE_SLOT1_Y + SLOT_STEP * (slot - 1))), 1)
    inst.click(DLG_BUTTON, 0.5)
    wait_until(lambda: f.exists() and f.stat().st_size == savecmp.EXPECTED_SIZE, 30, f'SAVE{slot}.GAM')
    time.sleep(1)
    return f.read_bytes()


def _same_title(inst, run, title0) -> bool:
    """The galaxy map shows a 'GAME' button title; the reference hash is taken from the first look, so compare it
    against a second look a moment later (a loading screen or a dialog would still be changing)."""
    time.sleep(1)
    w, rgb = inst.snap(f'turncmp-{run}-loaded2')
    return crop_hash(rgb, w, TITLE_BOX) == title0


def load_run(name: str) -> tuple[Path, dict]:
    """Folder and run.json of an earlier run (name or path)."""
    d = Path(name) if Path(name).is_dir() else RUNS / name
    f = d / 'after.GAM'
    if not f.is_file():
        raise HarnessError(f'run {name!r}: {f} not found (run it first)', 2)
    return d, json.loads((d / 'run.json').read_text()) if (d / 'run.json').exists() else {}


def cmd_compare(a) -> int:
    da, _ = load_run(a.run_a)
    db, _ = load_run(a.run_b)
    which = 'before' if a.before else 'after'
    res = savecmp.diff_saves((da / f'{which}.GAM').read_bytes(), (db / f'{which}.GAM').read_bytes(),
                             savecmp.parse_ignore(a.ignore))
    print(json.dumps(res, indent=1) if a.json else f'{a.run_a} vs {a.run_b} ({which}):\n' + savecmp.summary(res, a.limit))
    return 0 if res['identical'] else 1


def cmd_verify(a) -> int:
    """Determinism proof: run A twice (same save, same seed) and once with another seed; compare after-states."""
    save = Path(a.save)
    other = a.other_seed if a.other_seed is not None else (a.seed ^ 0x5A5A5A5A) & 0xFFFFFFFF
    jobs = [(f'{a.prefix}-a1', a.seed, 3), (f'{a.prefix}-a2', a.seed, 4), (f'{a.prefix}-b', other, 5)]
    errors: list[str] = []

    def job(j):
        name, seed, iid = j
        try:
            return run_turn(save, seed, name, iid, turns=a.turns, verbose=True)
        except HarnessError as e:
            errors.append(f'{name}: {e}')
    with ThreadPoolExecutor(max_workers=3) as ex:
        list(ex.map(job, jobs))
    if errors:
        print('\n'.join(errors), file=sys.stderr)
        return 3
    ign = savecmp.parse_ignore(a.ignore)
    rows = []
    rc = 0
    for x, y, expect_same in ((jobs[0][0], jobs[1][0], True), (jobs[0][0], jobs[2][0], False)):
        res = savecmp.diff_saves((RUNS / x / 'after.GAM').read_bytes(), (RUNS / y / 'after.GAM').read_bytes(), ign)
        (RUNS / f'{x}__vs__{y}.json').write_text(json.dumps(res, indent=1))
        print(f'\n== {x} vs {y} (expected: {"identical" if expect_same else "different"}) ==')
        print(savecmp.summary(res, a.limit))
        if res['identical'] != expect_same:
            rc = 1
        rows.append((x, y, res['identical'], res['changed_bytes']))
    print('\nverdict: ' + ('determinism proven' if rc == 0 else 'UNEXPECTED RESULT') + f' {rows}')
    return rc


def seed_arg(s: str) -> int:
    """Generator state argument, decimal or 0x hex."""
    v = int(s, 0)
    if not 0 <= v <= 0xFFFFFFFF:
        raise argparse.ArgumentTypeError('seed must fit in 32 bits')
    return v


def main(argv=None) -> int:
    find_repo()
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    r = sub.add_parser('run', help='boot, load a save, pin the seed, end one turn, save, copy the files')
    r.add_argument('--save', required=True, help='save file to start from (1.31, 208000 bytes)')
    r.add_argument('--seed', type=seed_arg, help='RNG state (32 bit) to write before the turn; default: keep the saved one')
    r.add_argument('--run', required=True, help='run name: files go to local/tmp/turncmp/runs/<run>/')
    r.add_argument('--id', type=int, default=3, help=f'headless instance id, one of {ALLOWED_IDS}')
    r.add_argument('--turns', type=int, default=1, help='end this many turns in a row before the after-save (1)')
    r.add_argument('--keep-running', action='store_true', help='do not stop the DOSBox instance at the end')
    r.add_argument('-v', '--verbose', action='store_true')
    c = sub.add_parser('compare', help='diff the after-saves (or --before) of two runs with savecmp')
    c.add_argument('run_a')
    c.add_argument('run_b')
    c.add_argument('--before', action='store_true')
    c.add_argument('--json', action='store_true')
    c.add_argument('--ignore', action='append', default=[])
    c.add_argument('--limit', type=int, default=40)
    v = sub.add_parser('verify', help='determinism proof: same save+seed twice and once with another seed (ids 3,4,5)')
    v.add_argument('--save', required=True)
    v.add_argument('--seed', type=seed_arg, required=True)
    v.add_argument('--other-seed', type=seed_arg)
    v.add_argument('--turns', type=int, default=1)
    v.add_argument('--prefix', default='verify')
    v.add_argument('--ignore', action='append', default=[])
    v.add_argument('--limit', type=int, default=25)
    a = ap.parse_args(argv)
    try:
        if a.cmd == 'run':
            info = run_turn(Path(a.save), a.seed, a.run, a.id, turns=a.turns, keep_running=a.keep_running, verbose=True)
            print(json.dumps(info, indent=1))
            return 0
        if a.cmd == 'compare':
            return cmd_compare(a)
        return cmd_verify(a)
    except HarnessError as e:
        print(f'turncmp: {e}', file=sys.stderr)
        return e.code
    except (subprocess.TimeoutExpired, urllib.error.URLError, OSError) as e:
        print(f'turncmp: {type(e).__name__}: {e}', file=sys.stderr)
        return 4


if __name__ == '__main__':
    sys.exit(main())
