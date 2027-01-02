# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The script of the test saves (#2977): its catalogue names every screen of the program, and it never changes a file that
is there already. No game data and no program needed; the proof that each save loads is the script's own run.

    py -3 -I -m unittest discover scripts/ci
"""
import hashlib
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'scripts/test_saves'))

from catalogue import FOLDERS, NEVER, SAVE, SAVES, SCENES, VIEWS  # noqa: E402
from install import install  # noqa: E402
from make_test_saves import script_of  # noqa: E402
from omsave import Save, window_text  # noqa: E402
from screens import screen_names  # noqa: E402


class Catalogue(unittest.TestCase):
    def test_every_screen_of_the_program_is_in_the_catalogue(self):
        """A new screen needs an entry: how it is reached, with which save, or why no save leads there."""
        listed = {screen for view in VIEWS for screen in view.screens}
        screens = screen_names(ROOT / 'src')
        missing = [f'{name} ({screens[name]})' for name in sorted(set(screens) - listed)]
        self.assertEqual(missing, [], 'add them to scripts/test_saves/catalogue.py')
        self.assertEqual(sorted(listed - set(screens)), [], 'the catalogue names screens the program no longer has')

    def test_views_and_saves_belong_together(self):
        for view in VIEWS:
            with self.subTest(view=view.title):
                self.assertTrue(view.say, 'the owner has to read what to do, or why there is no save')
                if view.kind in (SAVE, SCENES):
                    self.assertIn(view.save, SAVES)
                else:
                    self.assertEqual(view.save, '')
        used = {view.save for view in VIEWS if view.kind in (SAVE, SCENES)} | {'full'}
        self.assertEqual(sorted(set(SAVES) - used), [], 'a save no view uses')
        self.assertTrue(all(not view.steps for view in VIEWS if view.kind == NEVER))

    def test_names_fit_the_load_page(self):
        """The list holds 36 letters of a save's name and 19 of a ruler's; folders are Windows folders."""
        for item in SAVES.values():
            with self.subTest(save=item.title):
                self.assertTrue(item.title.isascii() and len(item.title) <= 36)
                self.assertFalse(set(item.title) & set('<>:"/\\|?*'))
        for folder, ruler in FOLDERS.values():
            with self.subTest(folder=folder):
                self.assertTrue(folder.isascii() and ruler.isascii() and len(ruler) <= 19)
                self.assertFalse(set(folder) & set('<>:"/\\|?*'))
        titles = [(item.folder, item.title) for item in SAVES.values()]
        self.assertEqual(len(titles), len(set(titles)))


class Script(unittest.TestCase):
    def test_a_step_never_runs_into_a_picture(self):
        """A picture taken at the tick of a later step would show what that step opens, not what was asked for."""
        lines, shots, end = script_of(['key t', 'wait 100', 'snap', 'key enter', 'snap 3', 'key x'])
        ticks = [int(line.split()[1]) for line in lines]
        self.assertEqual(len(shots), 2)
        self.assertTrue(ticks[0] < shots[0] < ticks[1] < shots[1] < ticks[2] < end, (ticks, shots, end))
        self.assertEqual(shots[1], ticks[1] + 3)
        self.assertEqual(script_of(['key t'])[1], [script_of(['key t'])[2]])  # without 'snap': one, at the end


class Install(unittest.TestCase):
    def test_nothing_that_is_there_is_changed(self):
        with tempfile.TemporaryDirectory() as temp:
            work, target = Path(temp) / 'work', Path(temp) / 'saves-testing'
            (work / 'Kampf').mkdir(parents=True)
            (work / 'Kampf/new.omsave').write_bytes(b'new')
            (work / 'Ende').mkdir()
            (work / 'Ende/new.omsave').write_bytes(b'new')
            (target / 'Kampf').mkdir(parents=True)
            (target / 'Kampf/old.omsave').write_bytes(b'old')
            (target / 'list.txt').write_text('the old list', encoding='utf-8')
            folders = {name: [work / name / 'new.omsave'] for name in ('Kampf', 'Ende')}

            written, left = install(folders, ('list.txt', 'the new list\n'), target)

            self.assertEqual(sorted(p.name for p in (target / 'Kampf').iterdir()), ['old.omsave'])
            self.assertEqual((target / 'Kampf/old.omsave').read_bytes(), b'old')
            self.assertEqual((target / 'list.txt').read_text(encoding='utf-8'), 'the old list')
            self.assertEqual((target / 'Ende/new.omsave').read_bytes(), b'new')
            self.assertEqual((target / 'list (2).txt').read_text(encoding='utf-8-sig'), 'the new list\n')
            self.assertEqual(sorted(written), ['Ende/new.omsave', 'list (2).txt'])
            self.assertEqual(left, ['Kampf'])

            # A second time nothing at all is written.
            written, left = install(folders, ('list.txt', 'the new list\n'), target)
            self.assertEqual(written, [])
            self.assertEqual(sorted(left), ['Ende', 'Kampf', 'list (2).txt'])


def made_up_save(path):
    """A file of the save's layout with made-up content: one text section, one table of two records, the check sum."""
    def section(tag, data):
        return tag + struct.pack('<I', len(data)) + data

    table = bytes([4]) + b'ship' + struct.pack('<HIII', 1, 8, 2, 1) + bytes(16)
    body = b'OPENMOO2-SAVE'.ljust(20, b'\1') + section(b'GAME', b'description old\nturn 3\n') + section(b'TABL', table)
    path.write_bytes(body + section(b'SUMS', hashlib.sha256(body).digest()))


class Omsave(unittest.TestCase):
    def test_a_changed_save_has_a_true_check_sum(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'made-up.omsave'
            made_up_save(path)
            save = Save(path)
            save.set_value(b'GAME', 'description', 'a longer name than before')
            save.set('ship', 1, 2, 'H', 0x1234)
            save.set_count('ship', 2)
            save.set_windows(0, ['summary'])
            save.write(path)

            again, raw = Save(path), path.read_bytes()
            self.assertEqual(raw[-32:], hashlib.sha256(raw[:-40]).digest())
            self.assertEqual(again.value(b'GAME', 'description'), 'a longer name than before')
            self.assertEqual(again.value(b'GAME', 'turn'), '3')
            self.assertEqual((again.get('ship', 1, 2, 'H'), again.count('ship'), again.slots('ship')), (0x1234, 2, 2))
            self.assertEqual([tag for tag, _ in again.sections], [b'GAME', b'TABL', b'wind', b'SUMS'])
            with self.assertRaises(ValueError):
                again.get('ship', 2, 0)

    def test_window_text(self):
        self.assertEqual(window_text('a b%|\n'), 'a b%25%7C%0A')


if __name__ == '__main__':
    unittest.main()
