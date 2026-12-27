#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Compares what the player sees, window by window: a game recorded by human_rec.py --pictures against our program (Classic, no fixes).

    window_cmp.py openmoo2.exe DATA SERIES OUT [--from T] [--to T] [--rules DIR] [--jobs N] [--limit PIXELS]

Every turn is played twice in our program with the recorded clicks: the orders from tNNN.GAM, then the turn from oNNN.GAM with the
recorded answers. Before each click our screen is taken several times (animations) and compared with the picture the original showed at
the same place. The nearest one counts; more than --limit pixels beside it (twinkling stars) are listed with the box they lie in. OUT/sheets gets one
picture for each: original, ours, the pixels that differ. An order of the windows that is not the same shows as a row of whole screens.
An answer our program does not need any more (the original wants more clicks through an audience) is left out when the next picture
fits better. Pictures are the player's game data: keep SERIES and OUT under local/.
"""
from __future__ import annotations

import argparse
import json
import os
import struct
import subprocess
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor
from functools import partial
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import human_cmp as C  # noqa: E402
import turncmp as T  # noqa: E402

W, H = 640, 480
LOOKS, APART = 8, 5             # pictures of ours before each click, and the frames between them
WHOLE = 60000                   # so many pixels: not the same window
PARKED = (296, 296, 326, 324)   # where the resting pointer lies in both, up to two pixels apart: not compared


def without_pointer(a: bytes) -> bytes:
    """The picture with the place of the resting pointer painted black."""
    x0, y0, x1, y1 = PARKED
    out = bytearray(a)
    for y in range(y0, y1):
        out[(y * W + x0) * 3:(y * W + x1) * 3] = bytes((x1 - x0) * 3)
    return bytes(out)


def fading(a: bytes, b: bytes) -> bool:
    """Whether the original's picture is ours on its way up or down: every colour darker by about the same part."""
    p, q = a[::211], b[::211]
    if sum(p) < 0.12 * sum(q):
        return True
    if sum(p) > 0.97 * sum(q):
        return False
    part = sum(p) / sum(q)
    return sum(abs(x - y * part) > 12 for x, y in zip(p, q)) < len(p) // 50


def rows_apart(a: bytes, b: bytes) -> list[tuple[int, int, int, int]]:
    """The rows that differ: (y, first x, last x, pixels)."""
    out = []
    for y in range(H):
        p, q = a[y * W * 3:(y + 1) * W * 3], b[y * W * 3:(y + 1) * W * 3]
        if p != q:
            xs = [x for x in range(W) if p[x * 3:x * 3 + 3] != q[x * 3:x * 3 + 3]]
            out.append((y, xs[0], xs[-1], len(xs)))
    return out


def sheet(path: Path, a: bytes, b: bytes) -> None:
    """Original, ours and the differing pixels side by side as a PNG."""
    raw = bytearray()
    for y in range(H):
        p, q = a[y * W * 3:(y + 1) * W * 3], b[y * W * 3:(y + 1) * W * 3]
        mask = b''.join(b'\xff\xff\xff' if p[i:i + 3] != q[i:i + 3] else b'\0\0\0' for i in range(0, W * 3, 3))
        raw += b'\0' + p + q + mask

    def chunk(kind: bytes, data: bytes) -> bytes:
        """One chunk of a PNG file."""
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W * 3, H, 8, 2, 0, 0, 0))
                     + chunk(b'IDAT', zlib.compress(bytes(raw), 6)) + chunk(b'IEND', b''))


def play(a: argparse.Namespace, save: Path, steps: list, looks: list[int | None], out: Path, orders: list[str]) -> list[list[bytes]]:
    """Our program does the steps; the pictures before every step named in `looks` (its number, or None), and after the last one."""
    out.mkdir(parents=True, exist_ok=True)
    lines, at, cuts = [], 40, []
    for step in steps:
        cuts.append(at)
        text, _ = C.script([step])
        for x in text.splitlines():
            _, tick, rest = x.split(' ', 2)
            lines.append(f'at {int(tick) - 30 + at} {rest}')
        at += C.FRAMES.get(step[3], step[3]) + 6 if not isinstance(step[3], int) else step[3] + 6
    cuts.append(at)
    (out / 'in.txt').write_text('\n'.join(lines) + '\n')
    cmd = [str(a.exe), '--headless', '--classic', '--mute', '--skip-intro', '--data', str(a.data), '--load', str(save), '--save-dir', str(out),
           '--settings', str(out / 'settings.ini'), '--snap-pointer', '--input-script', str(out / 'in.txt'), '--frames', str(at + 5),
           '--log-file', str(out / 'log.txt')]
    cmd += ['--rules', str(a.rules)] if a.rules else []
    for x in orders:
        cmd += ['--order', x]
    names = []
    for n, tick in enumerate(cuts):
        group = []
        if n == len(steps) or looks[n] is not None:
            short = n and steps[n - 1][3] == 's'
            for k in range(1 if short else LOOKS):
                path = out / f'{n:03d}-{k}.png'
                path.unlink(missing_ok=True)
                cmd += ['--snap-at', str(tick - 1 - k * APART), path.name]            # short: a command line has an end
                group.append(path)
        names.append(group)
    r = subprocess.run(cmd, capture_output=True, text=True, errors='replace', cwd=out)
    (out / 'out.txt').write_text(r.stdout + r.stderr, encoding='utf-8')
    got = [[T.read_png(p)[2] for p in g if p.exists()] for g in names]
    for g in names:
        for p in g:
            p.unlink(missing_ok=True)
    return got


def nearest(theirs: bytes, ours: list[bytes]) -> tuple[int, list, bytes]:
    """The one of our pictures that is nearest to the original's: pixels apart, the rows, the picture."""
    if not ours:
        return W * H, [], b''
    found = [(sum(r[3] for r in rows), rows, b) for b in ours for rows in (rows_apart(theirs, b),)]
    return min(found, key=lambda x: x[0])


def judge(a: argparse.Namespace, name: str, what: str, theirs: Path, ours: list[bytes], parked: bool = True) -> dict | None:
    """One picture against ours; None when the original's is missing."""
    if not theirs.exists():
        return None
    b = T.read_png(theirs)[2]
    if parked:
        b, ours = without_pointer(b), [without_pointer(x) for x in ours]
    count, rows, best = nearest(b, ours)
    if count > WHOLE and any(fading(b, x) for x in ours):
        return {'name': name, 'what': what + ' (the original still fades)', 'pixels': 0}
    out = {'name': name, 'what': what, 'pixels': count}
    if count > a.limit and rows:
        out['box'] = [min(r[1] for r in rows), rows[0][0], max(r[2] for r in rows), rows[-1][0]]
        sheet(a.out / 'sheets' / f'{name}.png', b, best)
    return out


def one(a: argparse.Namespace, rec: dict) -> list[dict]:
    """All pictures of one recorded turn."""
    t, pics, found = rec['t'], a.series / 'pics', []
    before, ordered = a.series / f't{t:03d}.GAM', a.series / f'o{t:03d}.GAM'
    steps = [(kind, tuple(s)) for kind, group in rec['orders'] for s in group]
    ours = play(a, before, [s for _, s in steps], [0] * len(steps), a.out / f'{t:03d}-orders', [])
    for n, (kind, s) in enumerate(steps):
        found.append(judge(a, f'o{t:03d}-{n}', f'{kind}: before {s[0]} {s[1]} {s[2]}', pics / f'o{t:03d}-{n}.png', ours[n],
                           n == 0 or steps[n - 1][1][3] != 's' or steps[n - 1][1][0] == 'k'))
    answers = C.one_auto(rec['answers'])
    numbers = [i for i, x in enumerate(rec['answers']) if x in answers]
    left = list(zip(numbers, answers))
    for attempt in range(6):                                    # leaves out answers our program does not wait for
        turn = play(a, ordered, [C.TURN, *C.clicks_of([x for _, x in left])], [None] + [0] * len(left), a.out / f'{t:03d}-turn',
                    C.wars(ordered.read_bytes()))
        new = [judge(a, f'a{t:03d}-{n}', f'{x[0]} (screen {x[1]})', pics / f'a{t:03d}-{n}.png', turn[k + 1])
               for k, (n, x) in enumerate(left)]
        drop = next((k for k in range(len(left) - 1) if new[k] and new[k]['pixels'] > WHOLE and
                     nearest(T.read_png(pics / f'a{t:03d}-{left[k + 1][0]}.png')[2], turn[k + 1])[0] < new[k]['pixels'] // 4), None)
        if drop is None:
            break
        found.append({'name': f'a{t:03d}-{left[drop][0]}', 'what': 'only the original shows it', 'pixels': W * H})
        del left[drop]
    found += new
    found.append(judge(a, f'm{t:03d}', 'the map after the turn', pics / f'm{t:03d}.png', turn[-1]))
    return [x for x in found if x]


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('exe', 'data', 'series', 'out'):
        ap.add_argument(name, type=lambda s: Path(s).resolve())
    ap.add_argument('--from', dest='first', type=int, default=0)
    ap.add_argument('--to', dest='last', type=int, default=9999)
    ap.add_argument('--rules', type=lambda s: Path(s).resolve())
    ap.add_argument('--jobs', type=int, default=6)
    ap.add_argument('--limit', type=int, default=60, help='pixels that may differ without being listed')
    a = ap.parse_args(argv[1:])
    os.environ['SDL_VIDEODRIVER'], os.environ['SDL_AUDIODRIVER'] = 'offscreen', 'dummy'
    (a.out / 'sheets').mkdir(parents=True, exist_ok=True)
    recs = [json.loads(x) for x in (a.series / 'log.jsonl').read_text(encoding='utf-8').splitlines()]
    recs = [r for r in recs if a.first <= r['t'] <= a.last and not r.get('turned')]
    total = same = 0
    with ProcessPoolExecutor(a.jobs) as pool, (a.out / 'windows.jsonl').open('w', encoding='utf-8') as f:
        for found in pool.map(partial(one, a), recs):
            for x in found:
                f.write(json.dumps(x) + '\n')
                total, same = total + 1, same + (x['pixels'] <= a.limit)
                if x['pixels'] > a.limit:
                    print(f'{x["name"]:9} {x["pixels"]:7} {str(x.get("box", "")):24} {x["what"]}', flush=True)
    print(f'{a.series.name}: {len(recs)} turns, {total} pictures, {same} the same')
    return 0 if same == total else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
