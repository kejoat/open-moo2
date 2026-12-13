"""Unit tests of the save diff (synthetic bytes only, no game data). Run: py -3 -I -m unittest discover original/tools/tests"""
import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'turncmp'))
import savecmp  # noqa: E402
from savecmp import COLONY, PLANET, PLAYER, STAR, diff_saves, parse_ignore, summary  # noqa: E402


def blank() -> bytearray:
    return bytearray(savecmp.EXPECTED_SIZE)


class DiffTest(unittest.TestCase):
    def test_identical(self):
        r = diff_saves(bytes(blank()), bytes(blank()))
        self.assertTrue(r['identical'])
        self.assertEqual(r['changed_bytes'], 0)
        self.assertIn('identical', summary(r))

    def test_header_fields(self):
        a, b = blank(), blank()
        b[0x29:0x2B] = (35002).to_bytes(2, 'little')
        b[0x257:0x25B] = (0xDEADBEEF).to_bytes(4, 'little')
        r = diff_saves(bytes(a), bytes(b))
        fields = {f['field']: (f['before'], f['after']) for f in r['regions'][0]['elements'][0]['fields']}
        self.assertEqual(fields, {'stardate_x10': (0, 35002), 'rng_seed': (0, 0xDEADBEEF)})
        self.assertEqual(r['regions'][0]['elements'][0]['unknown'], [])
        self.assertFalse(r['identical'])

    def test_colony_known_and_unknown(self):
        a, b = blank(), blank()
        base = COLONY.start + 3 * COLONY.elem_size
        b[base] = 2                                   # owner
        b[base + 2:base + 4] = (88).to_bytes(2, 'little')
        b[base + 0xB6] = 0x49                         # unknown byte
        r = diff_saves(bytes(a), bytes(b))
        el = r['regions'][0]['elements'][0]
        self.assertEqual((r['regions'][0]['name'], el['index'], el['offset']), ('colony', 3, base))
        self.assertEqual([(f['field'], f['after']) for f in el['fields']], [('owner', 2), ('planet', 88)])
        self.assertEqual(el['unknown'], [{'offset': 0xB6, 'length': 1, 'before': '00', 'after': '49'}])

    def test_planet_and_star_text(self):
        a, b = blank(), blank()
        a[STAR.start + 0x71:STAR.start + 0x71 + 4] = b'Sol\0'
        b[STAR.start + 0x71:STAR.start + 0x71 + 4] = b'Soy\0'
        b[PLANET.start + 40 * PLANET.elem_size] = 6
        r = diff_saves(bytes(a), bytes(b))
        by = {x['name']: x for x in r['regions']}
        self.assertEqual(by['planet']['elements'][0]['index'], 40)
        self.assertEqual(by['planet']['elements'][0]['fields'][0]['field'], 'colony')
        f = by['star']['elements'][0]['fields'][0]
        self.assertEqual((f['field'], f['before'], f['after']), ('name', 'Sol', 'Soy'))

    def test_player_leader_name(self):
        a, b = blank(), blank()
        a[PLAYER.start:PLAYER.start + 5] = b'Ann\0\0'
        b[PLAYER.start:PLAYER.start + 5] = b'Bob\0\0'
        r = diff_saves(bytes(a), bytes(b))
        self.assertEqual(r['regions'][0]['elements'][0]['fields'][0]['after'], 'Bob')

    def test_raw_tail_ranges_merge(self):
        a, b = blank(), blank()
        for o in (0x30000, 0x30002, 0x30040):
            b[o] = 1
        r = diff_saves(bytes(a), bytes(b))
        self.assertEqual([(x['start'], x['end']) for x in r['raw_ranges']], [(0x30000, 0x30002), (0x30040, 0x30040)])
        self.assertEqual(r['raw_ranges'][0]['region'], 'tail')
        self.assertEqual(r['raw_ranges'][0]['before'], '000000')
        self.assertEqual(r['raw_ranges'][0]['after'], '010001')

    def test_gap_between_tables_is_a_raw_or_named_region(self):
        a, b = blank(), blank()
        b[0x162E7] = 90                               # planet count
        b[0x17AD1] = 36                               # star count
        r = diff_saves(bytes(a), bytes(b))
        self.assertEqual([x['name'] for x in r['regions']], ['planet_count', 'star_count'])
        self.assertEqual(r['raw_ranges'], [])

    def test_ignore_makes_identical(self):
        a, b = blank(), blank()
        b[0x43] = 7
        self.assertFalse(diff_saves(bytes(a), bytes(b))['identical'])
        r = diff_saves(bytes(a), bytes(b), parse_ignore(['0x43']))
        self.assertTrue(r['identical'])
        self.assertEqual(r['ignored_offsets'], 1)

    def test_size_mismatch(self):
        a = blank()
        b = a + b'\0\0'
        r = diff_saves(bytes(a), bytes(b))
        self.assertFalse(r['identical'])
        self.assertIn('size_note', r)

    def test_json_serialisable(self):
        a, b = blank(), blank()
        b[COLONY.start + 1] = 9
        b[0x30000] = 1
        json.dumps(diff_saves(bytes(a), bytes(b)))

    def test_parse_ignore(self):
        self.assertEqual(parse_ignore(['0x10-0x12', '5']), {0x10, 0x11, 0x12, 5})
        with self.assertRaises(ValueError):
            parse_ignore(['0x12-0x10'])
        with self.assertRaises(ValueError):
            parse_ignore(['zz'])

    def test_regions_do_not_overlap(self):
        end = 0
        for reg in savecmp.REGIONS:
            self.assertGreaterEqual(reg.start, end, reg.name)
            end = reg.end
        self.assertEqual(savecmp.TAIL_START, 0x21F57)


if __name__ == '__main__':
    unittest.main()
