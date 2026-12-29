# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of original/tools/turncmp/human_plan.py and human_cmp.py on made-up saves.
Run: py -3 -I -m unittest discover original/tools/tests"""
import argparse
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'turncmp'))
import human_cmp as C  # noqa: E402
import human_plan as P  # noqa: E402

COLONY, PLANET, STAR, PLAYER, SHIP = 0x25D, 0x162E9, 0x17AD3, 0x1AA0E, 0x21F58


def a_save() -> bytearray:
    """Two empires that met, the human with two colonies and a ship."""
    d = bytearray(208000)
    for i in range(250):
        d[COLONY + i * 0x169] = 0xFF
    for i in range(500):
        d[SHIP + i * 0x81 + 0x63] = 0xFF
    for i in range(67):
        d[0x19A9B + i * 0x3B + 0x3A] = 0xFF
    struct.pack_into('<H', d, 0x17AD1, 3)
    struct.pack_into('<H', d, 0x1AA0C, 2)
    struct.pack_into('<H', d, 0x31BE4, 10)
    for i in range(2):
        d[COLONY + i * 0x169] = 0
        struct.pack_into('<H', d, COLONY + i * 0x169 + 2, i)
        d[PLANET + i * 0x11 + 2] = i
        struct.pack_into('<HH', d, STAR + i * 0x71 + 0xF, 100 * i, 50)
    d[SHIP + 0x63] = 0
    d[PLAYER + 0x584 + 1] = 1
    struct.pack_into('<H', d, PLAYER + 0x36, 9)
    return d


class HumanPlanTest(unittest.TestCase):
    def test_a_plan_is_the_same_for_the_same_save_and_seed(self):
        d = bytes(a_save())
        self.assertEqual(P.plan(d, 7), P.plan(d, 7))
        self.assertEqual(len(P.plan(d, 7)), 3)

    def test_every_action_gives_steps_inside_the_screen(self):
        d, seen = bytes(a_save()), set()
        for seed in range(400):
            for name, steps in P.plan(d, seed):
                seen.add(name)
                for kind, x, y, wait in steps:
                    self.assertIn(wait, C.FRAMES)
                    self.assertTrue(kind == 'k' or 0 <= x < 640 and 0 <= y < 480, (name, x, y))
        self.assertEqual(seen, set(P.ACTIONS) - {'scrap', 'colship'})       # too few ships, no colony ship

    def test_nobody_left_to_give_orders_to(self):
        d = a_save()
        d[COLONY] = d[COLONY + 0x169] = 0xFF
        self.assertEqual(P.plan(bytes(d), 1), [])


class HumanCmpTest(unittest.TestCase):
    def test_explained_differences(self):
        self.assertEqual(C.explained('6:orders, 11:turn'), {(6, 'orders'), (11, 'turn')})
        self.assertEqual(C.explained(''), set())
        for wrong in ('6', '6:all', 'x:turn'):
            with self.assertRaises(C.argparse.ArgumentTypeError):
                C.explained(wrong)

    def test_a_turn_without_a_save_is_never_explained(self):
        lost, equal, other = C.NO_SAVE, 'EQUAL', 'ship3:64'
        results = [{'t': 0, 'orders': other, 'turn': equal}, {'t': 1, 'orders': lost, 'turn': equal},
                   {'t': 2, 'orders': equal, 'turn': other, 'replay': lost, 'whole': other},
                   {'t': 3, 'orders': equal, 'turn': other, 'replay': other, 'whole': lost}, {'t': 4, 'orders': equal, 'turn': other, 'replay': equal}]
        named = {(t, kind) for t in range(5) for kind in ('orders', 'turn')}
        self.assertEqual(C.unexplained(results, named), [(1, 'orders'), (3, 'turn')])
        self.assertEqual(C.unexplained(results, set()), [(0, 'orders'), (1, 'orders'), (2, 'turn'), (3, 'turn')])
        ended = [{'t': 1, 'orders': lost, 'turn': equal, 'turned': True}]     # a click had ended the turn: nothing to compare
        self.assertEqual(C.unexplained(ended, named), [])
        self.assertEqual(C.unexplained(ended, set()), [(1, 'orders')])

    def test_a_record_without_its_turn_is_an_error_unless_meant_so(self):
        """Nothing was compared after the turn: it must not count as equal."""
        records = [{'t': 2, 'orders': 'EQUAL', 'turn': C.NO_TURN}, {'t': 4, 'orders': 'star3:1', 'turn': C.NO_TURN}]
        self.assertEqual(C.unexplained(records, set()), [(2, 'turn'), (4, 'orders'), (4, 'turn')])
        self.assertEqual(C.unexplained(records, set(), orders_only=True), [(4, 'orders')])

    def test_a_crash_is_told_also_when_the_save_was_written(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / '006' / 'orders'
            a = argparse.Namespace(exe='x', data='d', rules=None, crashes=[])

            def ended(code):
                def run(*_, **__):
                    (out / 'SAVE4.GAM').write_bytes(b'x')
                    return C.subprocess.CompletedProcess([], code, stdout='', stderr='')
                return run
            with mock.patch.object(C.subprocess, 'run', side_effect=ended(0)):
                self.assertEqual(C.play(a, Path('t'), [], out, []), out / 'SAVE4.GAM')
            self.assertEqual(a.crashes, [])
            with mock.patch.object(C.subprocess, 'run', side_effect=ended(3)):
                self.assertIsNone(C.play(a, Path('t'), [], out, []))
            self.assertEqual(a.crashes, [('006', 'orders: the program ended with code 3')])

    def test_script(self):
        text, end = C.script([('c', 5, 6, 's'), ('k', 'ESC', 0, 'm')])
        self.assertEqual(text.splitlines(), ['at 30 move 5 6', 'at 33 press 5 6', 'at 41 release 5 6', 'at 50 key escape'])
        self.assertEqual(end, 101)

    def test_late_screens(self):
        self.assertEqual(C.late(['  late screen blocked, answer (273, 384)', '  late screen blocked, answer ESC']),
                         [('c', 273, 384, 'l'), ('k', 'ESC', 0, 'l')])
        self.assertEqual(len(C.late(['  save blocked, answer (400, 346) (lr-save-0.png)'])), 5)

    def test_long_waits_of_the_recording_are_kept(self):
        got = C.clicks_of([['map', 12, [380, 318], 22.9], ['map', 12, [400, 345], 29.4], ['tact', 12, [300, 373], 31.0], ['map', 0, 'ESC', 60.0]])
        self.assertEqual(got, [('c', 380, 318, 390), ('c', 400, 345, 'l'), ('c', 300, 373, 'battle'), ('k', 'ESC', 0, 'l')])
        self.assertEqual(C.clicks_of([['map', [1, 2], [380, 318]]]), [('c', 380, 318, 'l')])

    def test_one_auto_per_battle_unless_the_button_went_out(self):
        a, b, c = (['tact', 12, [300, 373], t] for t in (10.0, 12.2, 22.7))
        self.assertEqual(C.one_auto([a, b]), [a])
        self.assertEqual(C.one_auto([b, c]), [b, c])
        self.assertEqual(C.one_auto([['battle', 1, [300, 373]], ['battle', 1, [300, 373]], ['map', 0, 'ESC']]),
                         [['battle', 1, [300, 373]], ['map', 0, 'ESC']])

    def test_of_clicks_beside_the_button_the_last_auto_counts(self):
        clicks = [['tact', 12, p, 5.5 + 2.5 * k] for k, p in enumerate(([300, 373], [300, 300], [320, 440], [300, 373], [300, 300]))]
        self.assertEqual(C.one_auto(clicks), [clicks[3]])

    def test_declared_wars_are_found(self):
        d = a_save()
        for q in range(8):
            d[PLAYER + C.WAR_NEXT_TURN + q] = d[PLAYER + q * C.PLAYER_SIZE + C.WAR_NEXT_TURN] = 0xFF
        self.assertEqual(C.wars(bytes(d)), [])
        d[PLAYER + C.WAR_NEXT_TURN + 1] = 0
        self.assertEqual(C.wars(bytes(d)), ['war 0 1 0'])

    def test_council_meeting_is_seen_and_its_vote_read(self):
        a, b = a_save(), a_save()
        self.assertFalse(C.council_met(bytes(a), bytes(b)))
        struct.pack_into('<H', b, C.NEXT_COUNCIL, 0xC4)
        self.assertTrue(C.council_met(bytes(a), bytes(b)))
        b[PLAYER + C.LAST_VOTE] = 6
        self.assertEqual(C.vote_of(bytes(b)), 6)

    def test_the_council_is_answered_where_its_clicks_were(self):
        battle = ['tact', 12, [300, 373], 8.0]
        opening, message, row = ['full', 12, [321, 240]], ['full', 12, [321, 300]], ['full', 12, [254, 436]]
        closing = ['map', 0, [273, 384]]
        self.assertEqual(C.around_council([battle, opening, message, row, closing]), ([battle], [closing]))
        self.assertEqual(C.around_council([['council', 12, [253, 457]], closing]), ([], [closing]))
        self.assertEqual(C.around_council([battle, opening, closing]), ([battle, opening, closing], []))       # an audience stays

    def test_council_answers_try_the_likely_row_first(self):
        d = a_save()
        d[PLAYER + C.LAST_VOTE] = C.NO_VOTE
        self.assertEqual([row for row, _ in C.councils(bytes(d))], [2, 0, 1, 2, 0, 1])
        d[PLAYER + C.LAST_VOTE] = 6
        ways = C.councils(bytes(d))
        self.assertEqual([row for row, _ in ways[:3]], [0, 1, 2])
        self.assertEqual(ways[1][1][C.OPENING], ('c', 253, 449, 'l'))
        self.assertEqual(ways[0][1][-1], ('c', 320, 300, 'turn'))
        C.script(ways[3][1])

    def test_leftovers_of_a_free_ship_record_do_not_count(self):
        a, b = a_save(), a_save()
        with tempfile.TemporaryDirectory() as folder:
            x, y = Path(folder) / 'a', Path(folder) / 'b'
            for mode, want in ((5, 'EQUAL'), (0, 'ship3:1')):
                a[SHIP + 3 * 0x81 + 0x64] = b[SHIP + 3 * 0x81 + 0x64] = mode
                b[SHIP + 3 * 0x81 + 1] = 9
                x.write_bytes(a)
                y.write_bytes(b)
                self.assertEqual(C.compare(x, y), want)


if __name__ == '__main__':
    unittest.main()
