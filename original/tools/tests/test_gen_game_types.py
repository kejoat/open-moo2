# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the Ghidra layout files (own data only, no game data). Run: py -3 -I -m unittest discover original/tools/tests"""
import csv
import json
import sys
import unittest
from pathlib import Path

GHIDRA = Path(__file__).resolve().parent.parent / 'ghidra'
sys.path.insert(0, str(GHIDRA))
import gen_game_types  # noqa: E402

REGS = ['EAX', 'EDX', 'EBX', 'ECX']


class GameTypesTest(unittest.TestCase):
    def test_committed_json_is_current(self):
        self.assertEqual(gen_game_types.main(['--check']), 0)

    def test_fields_fit_their_struct(self):
        for t in gen_game_types.build()['types']:
            end = 0
            for f in sorted(t['fields'], key=lambda f: f['offset']):
                self.assertGreaterEqual(f['offset'], end, f"{t['name']}.{f['name']} overlaps the previous field")
                end = f['offset'] + f['size'] * f['count']
            self.assertLessEqual(end, t['size'], t['name'])

    def test_arrays_are_grouped(self):
        colony = next(t for t in gen_game_types.build()['types'] if t['name'] == 'colony_rec')
        counts = {f['name']: f['count'] for f in colony['fields']}
        self.assertEqual(counts['pop_job'], 42)
        self.assertEqual(counts['growth_race'], 10)
        self.assertEqual(counts['queue'], 7)

    def test_globals_match_labels(self):
        with (GHIDRA.parent.parent.parent / 'docs' / 're' / 'labels.csv').open(newline='', encoding='utf-8') as fh:
            labels = {r['name']: int(r['address'], 16) for r in csv.DictReader(fh)}
        for g in gen_game_types.build()['globals']:
            self.assertEqual(labels[g['name']], g['address'])


class GameRoutinesTest(unittest.TestCase):
    def setUp(self):
        self.routines = json.loads((GHIDRA / 'game-routines.json').read_text(encoding='utf-8'))['routines']

    def test_register_order_and_types(self):
        for r in self.routines:
            self.assertEqual([p['reg'] for p in r['params']], REGS[:len(r['params'])], r['name'])
            for p in r['params']:
                self.assertIn(p['type'], ('int', 'ptr'), r['name'])
            self.assertIn(r['returns'], ('void', 'int', 'ptr'), r['name'])

    def test_unique_addresses_and_names(self):
        self.assertEqual(len({r['address'] for r in self.routines}), len(self.routines))
        self.assertEqual(len({r['name'] for r in self.routines}), len(self.routines))

    def test_listed_in_labels(self):
        with (GHIDRA.parent.parent.parent / 'docs' / 're' / 'labels.csv').open(newline='', encoding='utf-8') as fh:
            labels = {r['name']: int(r['address'], 16) for r in csv.DictReader(fh)}
        for r in self.routines:
            self.assertEqual(labels.get(r['name']), int(r['address'], 16), r['name'])


if __name__ == '__main__':
    unittest.main()
