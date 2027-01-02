# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Makes the test saves that lead to every screen of the program, proves each one and writes the owner's page (#2977).

    py -3 -I scripts/test_saves/make_test_saves.py --program EXE --data DIR [--scenes DIR] [--work DIR] [--page DIR]
                                                   [--install DIR] [--only WORD ...]

The program plays the games itself, invisible and silent, with folders of its own below the work folder. Each view of the
catalogue is then opened with recorded keys and clicks; the screen has to be named in the log, and a picture is taken. With
--install the saves are copied beside what is in that folder: nothing there is ever changed (install.py). The saves hold the
player's game data: never commit or publish them, their pictures neither. Run it through heavy.py on a shared computer.
"""
import argparse
import logging
import os
import shutil
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from catalogue import FOLDERS, GAME, NEVER, SAVE, SAVES, SCENES, VIEWS  # noqa: E402
from install import install  # noqa: E402
from page import index_text, write_page  # noqa: E402
from program import Program, opened  # noqa: E402
from recipes import Games, build  # noqa: E402

ROOT = HERE.parents[1]
INDEX_NAME = 'Welcher Spielstand zeigt was.txt'
START, GAP = 30, 40  # ticks of the first step and between two of them
log = logging.getLogger('test-saves')


def script_of(steps):
    """The lines of an input script, the ticks of the pictures and the tick the run ends.

    A step 'wait N' adds N ticks. 'snap' takes a picture where the next step would be, 'snap N' N ticks after the step
    before it: for what is there only for a moment. The next step comes after the picture. Without a 'snap' the picture
    is taken at the end."""
    lines, tick, last, shots = [], START, START, []
    for step in steps:
        if step.split()[0] == 'snap':
            at = last + int(step.split()[1]) if ' ' in step else tick
            shots.append(at)
            tick = max(tick, at) + GAP
            continue
        if step.startswith('wait '):
            tick += int(step.split()[1])
            continue
        lines.append(f'at {tick} {step}')
        last = tick
        tick += GAP
    end = tick + 20
    return lines or [f'at {tick} move 5 5'], shots or [end], end


def ruler(save, name):
    """The human's name: the load page shows it as the title of the playthrough."""
    save.set_text('player', 0, 1, 20, name)


def make_saves(games, wanted, out):
    """Builds the saves `wanted` below `out`, each in the folder of its playthrough.

    Returns key -> file, and a sentence for each save that could not be made: the others are made all the same."""
    made, faults = {}, []
    now = time.time()
    for number, key in enumerate(SAVES):
        if key not in wanted:
            continue
        item = SAVES[key]
        folder, name = FOLDERS[item.folder]
        try:
            save = build(games, key)
        except Exception as error:  # a recipe that fails does not end the others
            faults.append(f'save {key}: {error}')
            log.error('FAILED save %s: %s', key, error)
            continue
        ruler(save, name)
        save.drop(b'rply')  # the recording is of the game before the numbers were raised
        save.set_value(b'GAME', 'description', item.title)
        file = out / folder / f'{item.title}.omsave'
        file.parent.mkdir(parents=True, exist_ok=True)
        save.write(file)
        os.utime(file, (now - 60 * number, now - 60 * number))  # the list shows the newest first
        made[key] = file
        log.info('save %s: %s', key, file.relative_to(out))
    return made, faults


def prove(program, view, number, made, scenes, pictures, samples):
    """Opens one view; returns the names of its pictures. Raises with a sentence saying what went wrong."""
    args = [a.replace('{work}', str(program.work)).replace('{samples}', str(samples)) for a in view.args]
    if view.kind == GAME:
        args += ['--load', made['full']]
    elif view.kind == SAVE:
        args += ['--load', made[view.save]]
    elif view.kind == SCENES:
        args += ['--load', scenes[view.save]]
    script, shots, end = script_of(view.steps)
    names_of_pictures = [f'{number:03}-{view.screens[0]}{f"-{i + 1}" if i else ""}.png' for i in range(len(shots))]
    files = [pictures / name for name in names_of_pictures]
    for file in files:
        file.unlink(missing_ok=True)
    # The program ends at the last picture asked for: one more at the end lets the steps after 'snap' happen.
    snaps = list(zip(shots, files)) + ([(end, program.work / 'end.png')] if end > shots[-1] else [])
    text = program.run(*args, name=f'proof-{number:03}', script=script, snaps=snaps,
                       expect=None, **view.run)
    names = opened(text)
    missing = [s for s in view.screens if s not in names]
    if missing:
        raise RuntimeError(f'screens {missing} did not open (opened: {names})')
    if not all(file.is_file() for file in files):
        raise RuntimeError(f'a picture was not written (opened: {names})')
    return names_of_pictures


def main():
    ask = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ask.add_argument('--program', type=Path, required=True, help='openmoo2 of the build the saves are for')
    ask.add_argument('--data', type=Path, required=True, help='folder of an imported copy of the game')
    ask.add_argument('--rules', type=Path, default=ROOT / 'data/rules')
    ask.add_argument('--campaigns', type=Path, default=ROOT / 'docs/design/campaign-format', help='the sample campaigns')
    ask.add_argument('--scenes', type=Path, help='folder of the older saves of the scenes (local/ops/scenes)')
    ask.add_argument('--work', type=Path, default=ROOT / 'local/tmp/test-saves/work')
    ask.add_argument('--page', type=Path, default=ROOT / 'local/looks/test-saves')
    ask.add_argument('--install', type=Path, help='add the saves to this folder; nothing in it is changed')
    ask.add_argument('--only', nargs='+', default=[], help='only views whose screen or save has one of these words')
    ask.add_argument('--verbose', action='store_true')
    options = ask.parse_args()
    logging.basicConfig(level=logging.DEBUG if options.verbose else logging.INFO, format='%(message)s', stream=sys.stdout)

    work = options.work.resolve()
    program = Program(options.program, options.data, options.rules, work)
    games = Games(program, options.rules, options.campaigns)
    chosen = [(n, v) for n, v in enumerate(VIEWS)
              if v.kind != NEVER and (not options.only or any(w in ' '.join((*v.screens, v.save)) for w in options.only))]
    wanted = {v.save for _, v in chosen if v.kind == SAVE}
    wanted |= {'full'} if any(v.kind == GAME for _, v in chosen) else set()
    out = work / 'saves'
    shutil.rmtree(out, ignore_errors=True)
    made, faults = make_saves(games, wanted, out)

    scenes = {}
    for _, view in chosen:
        if view.kind == SCENES and view.save not in scenes:
            if not options.scenes:
                continue
            item = SAVES[view.save]
            copy = work / 'scenes' / f'{item.title}.omsave'
            copy.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(options.scenes / copy.name, copy)  # a copy: what is there is only read
            scenes[view.save] = copy

    pictures = work / 'pictures'
    # Views that are left out keep their pictures of an earlier run.
    if not options.only:
        shutil.rmtree(pictures, ignore_errors=True)
    pictures.mkdir(exist_ok=True)
    shown = {}
    for number, view in chosen:
        if view.kind == SCENES and view.save not in scenes:
            faults.append(f'{view.title}: no --scenes folder, not proven')
            continue
        if view.kind == SAVE and view.save not in made:
            faults.append(f'{view.title}: its save was not made')
            continue
        try:
            shown[number] = prove(program, view, number, made, scenes, pictures, options.campaigns.resolve())
        except Exception as error:  # one view that fails does not end the proof of the others
            log.info('FAILED %s: %s', view.title, error)
            faults.append(f'{view.title}: {error}')
        else:
            log.info('ok     %s: %s', view.title, ', '.join(view.screens))

    log.info('%d of %d views opened, %d saves made', len(shown), len(chosen), len(made))
    if faults:
        log.error('faults:\n%s', '\n'.join(faults))
    if options.only:
        return 1 if faults else 0
    options.page.mkdir(parents=True, exist_ok=True)
    (options.page / 'img').mkdir(exist_ok=True)
    for name in (name for names in shown.values() for name in names):
        shutil.copy2(pictures / name, options.page / 'img' / name)
    log.info('page: %s', write_page(options.page, VIEWS, shown))
    if options.install and not faults:
        folders = {}
        for key, file in made.items():
            folders.setdefault(file.parent.name, []).append(file)
        written, left = install(folders, (INDEX_NAME, index_text(VIEWS)), options.install)
        log.info('installed into %s: %s; left as they were: %s', options.install, written, left)
    return 1 if faults else 0


if __name__ == '__main__':
    sys.exit(main())
