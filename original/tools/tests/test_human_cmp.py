# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of original/tools/turncmp/human_plan.py and human_cmp.py on made-up saves.
Run: py -3 -I -m unittest discover original/tools/tests"""
import struct
import sys
import tempfile
import unittest
from pathlib import Path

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
    def test_script(self):
        text, end = C.script([('c', 5, 6, 's'), ('k', 'ESC', 0, 'm')])
        self.assertEqual(text.splitlines(), ['at 30 move 5 6', 'at 33 click 5 6', 'at 50 key escape'])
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

    def test_declared_wars_are_found(self):
        d = a_save()
        for q in range(8):
            d[PLAYER + C.WAR_NEXT_TURN + q] = d[PLAYER + q * C.PLAYER_SIZE + C.WAR_NEXT_TURN] = 0xFF
        self.assertEqual(C.wars(bytes(d)), [])
        d[PLAYER + C.WAR_NEXT_TURN + 1] = 0
        self.assertEqual(C.wars(bytes(d)), ['war 0 1 0'])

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
