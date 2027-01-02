# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Runs the game program for making and proving test saves (#2977): invisible, silent, never in the player's own folders.

Every run gets a folder of its own for saves and settings below the work folder. A run without `--headless` is impossible here.
"""
import os
import re
import shutil
import subprocess
from pathlib import Path

# No sound and no window for anything started here.
QUIET = {'SDL_AUDIO_DRIVER': 'dummy', 'SDL_AUDIODRIVER': 'dummy', 'SDL_VIDEO_DRIVER': 'offscreen', 'OPENMOO2_MUTE': '1'}
# A screen says its name when it is put on the others; the pages of the end of a game only in the lines of the input
# they get (log level app=debug).
OPENED = re.compile(r"screen '([^']+)'(?: opened|: (?:key |left |right |middle ))")
PLAIN_SETTINGS = '[controls]\nquick_save = true\n'


def own_folder_of_player():
    """The folder that holds the player's own saves and settings; nothing here may write into it."""
    if os.environ.get('APPDATA'):
        return Path(os.environ['APPDATA']) / 'OpenMOO2'
    return Path.home() / '.local' / 'share' / 'OpenMOO2'


class Program:
    """The game program, copied into the work folder together with its rule tables."""

    def __init__(self, exe, data, rules, work, mods=None):
        self.work = Path(work).resolve()
        own = own_folder_of_player().resolve()
        if self.work == own or own in self.work.parents:
            raise ValueError(f'the work folder {self.work} lies in the folder of the player, {own}')
        self.data = Path(data).resolve()
        self.dir = self.work / 'program'
        shutil.rmtree(self.dir, ignore_errors=True)
        self.dir.mkdir(parents=True)
        exe = Path(exe).resolve()
        for file in (exe, *exe.parent.glob('*.dll')):
            shutil.copy2(file, self.dir / file.name)
        shutil.copytree(rules, self.dir / 'rules')
        if mods:
            shutil.copytree(mods, self.dir / 'mods')
        self.exe = self.dir / exe.name

    def folder(self, name):
        """The folder of the runs called `name`; its saves lie in `saves`."""
        folder = self.work / 'runs' / name
        (folder / 'saves').mkdir(parents=True, exist_ok=True)
        return folder

    def run(self, *args, name='run', script=(), snaps=(), log='error,ui=info,app=debug', settings=PLAIN_SETTINGS, expect=0,
            skip_intro=True):
        """One run in a folder of its own, emptied first. `script`: lines of an input script, `snaps`: (tick, file).
        `skip_intro`: without the films and the opening before the main menu. Returns what the program logged."""
        shutil.rmtree(self.work / 'runs' / name, ignore_errors=True)
        folder = self.folder(name)
        (folder / 'settings.ini').write_text(settings, encoding='utf-8')
        command = [self.exe, '--headless', '--mute', '--data', self.data, '--rules', self.dir / 'rules',
                   '--save-dir', folder / 'saves', '--settings', folder / 'settings.ini', '--log', log, *args]
        if skip_intro:
            command.append('--skip-intro')
        if script:
            (folder / 'script.txt').write_text(''.join(f'{line}\n' for line in script), encoding='utf-8')
            command += ['--input-script', folder / 'script.txt']
        for tick, file in snaps:
            command += ['--snap-at', tick, file]
        environment = dict(os.environ, **QUIET)
        done = subprocess.run([str(c) for c in command], cwd=self.dir, capture_output=True, text=True, encoding='utf-8',
                              errors='replace', timeout=900, env=environment,
                              creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        text = done.stdout + done.stderr
        (folder / 'log.txt').write_text(text, encoding='utf-8')
        if expect is not None and done.returncode != expect:
            raise RuntimeError(f'{name}: the program ended with {done.returncode}, log {folder / "log.txt"}: {text[-800:]}')
        return text


def opened(log):
    """The screens that opened or got an input, in their order."""
    return OPENED.findall(log)
