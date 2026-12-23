# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of the save diff (synthetic bytes only, no game data). Run: py -3 -I -m unittest discover original/tools/tests"""
import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'turncmp'))
import savecmp  # noqa: E402
from savecmp import COLONY, PLANET, PLAYER, STAR, diff_saves, parse_ignore, summary  # noqa: E402


def blank() -> bytearray:
    """An empty save of the right size."""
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
        b[base + 0xE1] = 0x49                         # unknown byte
        r = diff_saves(bytes(a), bytes(b))
        el = r['regions'][0]['elements'][0]
        self.assertEqual((r['regions'][0]['name'], el['index'], el['offset']), ('colony', 3, base))
        self.assertEqual([(f['field'], f['after']) for f in el['fields']], [('owner', 2), ('planet', 88)])
        self.assertEqual(el['unknown'], [{'offset': 0xE1, 'length': 1, 'before': '00', 'after': '49'}])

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
        a[PLAYER.start + 1:PLAYER.start + 6] = b'Ann\0\0'
        b[PLAYER.start + 1:PLAYER.start + 6] = b'Bob\0\0'
        r = diff_saves(bytes(a), bytes(b))
        self.assertEqual(r['regions'][0]['elements'][0]['fields'][0]['after'], 'Bob')

    def test_raw_tail_ranges_merge(self):
        a, b = blank(), blank()
        for o in (0x32A00, 0x32A02, 0x32A40):
            b[o] = 1
        r = diff_saves(bytes(a), bytes(b))
        self.assertEqual([(x['start'], x['end']) for x in r['raw_ranges']], [(0x32A00, 0x32A02), (0x32A40, 0x32A40)])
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
        b[0x32000] = 1
        json.dumps(diff_saves(bytes(a), bytes(b)))

    def test_parse_ignore(self):
        self.assertEqual(parse_ignore(['0x10-0x12', '5']), {0x10, 0x11, 0x12, 5})
        with self.assertRaises(ValueError):
            parse_ignore(['0x12-0x10'])
        with self.assertRaises(ValueError):
            parse_ignore(['zz'])

    def test_colony_named_fields_and_signed_growth(self):
        a, b = blank(), blank()
        base = COLONY.start + 2 * COLONY.elem_size
        b[base + 0xA] = 7                                          # population
        b[base + 0xC8:base + 0xCA] = (-27).to_bytes(2, 'little', signed=True)
        b[base + 0xCA] = 0x10                                      # race 1 entry of the same array
        b[base + 0x18] = 0x80                                      # fourth pop job entry: worker flag
        b[base + 0x115:base + 0x117] = b'\xfd\xff'                  # queue slot 0
        el = diff_saves(bytes(a), bytes(b))['regions'][0]['elements'][0]
        got = {f['field']: f['after'] for f in el['fields']}
        self.assertEqual(got, {'population': 7, 'growth_race0': -27, 'growth_race1': 16, 'pop_job3': 0x80,
                               'queue0': -3})
        self.assertEqual(el['unknown'], [])

    def test_ship_record_fields(self):
        a, b = blank(), blank()
        base = savecmp.SHIP.start + 7 * savecmp.SHIP.elem_size
        b[base:base + 9] = b'Design 01'
        b[base + 0x64] = 2
        b[base + 0x67:base + 0x6B] = (334).to_bytes(2, 'little') + (124).to_bytes(2, 'little')
        r = diff_saves(bytes(a), bytes(b))
        reg = r['regions'][0]
        self.assertEqual((reg['name'], reg['elements'][0]['index']), ('ship', 7))
        got = {f['field']: f['after'] for f in reg['elements'][0]['fields']}
        self.assertEqual(got, {'name': 'Design 01', 'mode': 2, 'x': 334, 'y': 124})
        self.assertEqual(r['raw_ranges'], [])

    def test_player_fields(self):
        a, b = blank(), blank()
        base = PLAYER.start
        b[base + 0x32:base + 0x36] = (74).to_bytes(4, 'little')
        b[base + 0xB0:base + 0xB2] = (-2).to_bytes(2, 'little', signed=True)
        b[base + 0x321:base + 0x323] = b'\x1f\x46'
        got = {f['field']: f['after'] for f in diff_saves(bytes(a), bytes(b))['regions'][0]['elements'][0]['fields']}
        self.assertEqual(got, {'treasury_bc': 74, 'food_net': -2, 'research_target': 0x1F,
                               'research_target_aux': 0x46})

    def test_player_diplomacy_fields(self):
        a, b = blank(), blank()
        base = PLAYER.start
        b[base + 0x585] = 1                               # contact with empire 1
        b[base + 0x628] = 5                               # treaty state with empire 1
        b[base + 0x619] = 0x9F                            # attitude with empire 2 (signed)
        b[base + 0x691:base + 0x693] = (-210).to_bytes(2, 'little', signed=True)
        b[base + 0xE5A] = 0x40
        b[base + 0xE60] = 0x06
        a[base + 0x899] = 0xFF                            # no pending war declaration (0xFF), then declared (0)
        got = {f['field']: f['after'] for f in diff_saves(bytes(a), bytes(b))['regions'][0]['elements'][0]['fields']}
        self.assertEqual(got, {'contact_1': 1, 'treaty_state_1': 5, 'attitude_2': -97, 'relation_mod0_1': -210,
                               'spy_mode_3': 0x40, 'ignore_mask': 6, 'war_pending_2': 0})

    def test_player_design_slot(self):
        a, b = blank(), blank()
        base = PLAYER.start + 0x326 + 99 * 2          # design slot 2
        b[base:base + 6] = b'Tester'
        b[base + 0x10] = 2                             # hull
        b[base + 0x1C:base + 0x24] = bytes([0x0E, 0, 2, 2, 0x10, 0x04, 0, 15])   # weapon slot 0
        b[base + 0x5E:base + 0x60] = (385).to_bytes(2, 'little')
        b[base + 0x61:base + 0x63] = (35001).to_bytes(2, 'little')
        el = diff_saves(bytes(a), bytes(b))['regions'][0]['elements'][0]
        got = {f['field']: f['after'] for f in el['fields']}
        self.assertEqual(got, {'design2_name': 'Tester', 'design2_hull': 2, 'design2_w0_id': 14,
                               'design2_w0_count': 2, 'design2_w0_count2': 2, 'design2_w0_arc': 0x10, 'design2_w0_mods': 4,
                               'design2_w0_ammo': 15, 'design2_cost': 385, 'design2_built_x10': 35001})
        self.assertEqual(el['unknown'], [])

    def test_tax_and_treasury_do_not_overlap(self):
        a, b = blank(), blank()
        b[PLAYER.start + 0x31] = 20
        b[PLAYER.start + 0x32:PLAYER.start + 0x36] = (3000).to_bytes(4, 'little')
        got = {f['field']: f['after'] for f in diff_saves(bytes(a), bytes(b))['regions'][0]['elements'][0]['fields']}
        self.assertEqual(got, {'tax_percent': 20, 'treasury_bc': 3000})

    def test_colony_production_fields(self):
        a, b = blank(), blank()
        base = COLONY.start
        b[base + 0x125:base + 0x127] = (6).to_bytes(2, 'little')
        b[base + 0x127] = 1
        b[base + 0x12C:base + 0x12E] = (200).to_bytes(2, 'little')
        el = diff_saves(bytes(a), bytes(b))['regions'][0]['elements'][0]
        self.assertEqual({f['field']: f['after'] for f in el['fields']},
                         {'production_progress': 6, 'tax_bc': 1, 'bought_production': 200})

    def test_leader_record_and_turn_counter(self):
        a, b = blank(), blank()
        base = savecmp.LEADER.start + 18 * 59
        b[base:base + 3] = b'Abc'
        b[base + 36:base + 38] = (63).to_bytes(2, 'little')
        b[base + 58] = 2
        b[0x31C06] = 16
        r = diff_saves(bytes(a), bytes(b))
        by = {reg['name']: reg for reg in r['regions']}
        self.assertEqual(by['leader']['elements'][0]['index'], 18)
        got = {f['field']: f['after'] for f in by['leader']['elements'][0]['fields']}
        self.assertEqual(got, {'name': 'Abc', 'experience': 63, 'employer': 2})
        self.assertEqual(by['turn_counter']['elements'][0]['fields'][0]['after'], 16)
        self.assertEqual(r['raw_ranges'], [])

    def test_leader_table_fills_the_block_before_the_player_count(self):
        self.assertEqual(savecmp.LEADER.end, savecmp.PLAYER_COUNT.start)

    def test_regions_do_not_overlap(self):
        end = 0
        for reg in savecmp.REGIONS:
            self.assertGreaterEqual(reg.start, end, reg.name)
            end = reg.end
        self.assertEqual(savecmp.TAIL_START, 0x21F56)
        self.assertEqual((savecmp.PLAYER.start, savecmp.SHIP.start, savecmp.SHIP.end), (0x1AA0E, 0x21F58, 0x31B4C))

    def test_tail_tables_are_contiguous_up_to_the_reserved_block(self):
        tail = [r for r in savecmp.REGIONS if r.start >= savecmp.SHIP.end]
        self.assertEqual(tail[0].start, savecmp.SHIP.end)
        for a, b in zip(tail, tail[1:]):
            self.assertEqual(a.end, b.start, f'{a.name} -> {b.name}')
        self.assertEqual(tail[-1].end, 0x32898)         # then 1000 reserved bytes up to the file size
        self.assertEqual(tail[-1].end + 1000, savecmp.EXPECTED_SIZE)

    def test_event_invader_and_leader_fields(self):
        a, b = blank(), blank()
        ev = savecmp.EVENT.start + 9 * 0x13
        b[ev + 1], b[ev + 2] = 4, 20
        b[ev + 7:ev + 9] = (-3).to_bytes(2, 'little', signed=True)
        b[savecmp.INVADERS.start + 0x18 + 2 * 4] = 3
        lead = savecmp.LEADER.start + 5 * 59
        b[lead + 57], b[lead + 58] = 4, 2
        r = diff_saves(bytes(a), bytes(b))
        by = {reg['name']: reg for reg in r['regions']}
        got = {f['field']: f['after'] for f in by['event']['elements'][0]['fields']}
        self.assertEqual(got, {'state': 4, 'timer': 20, 'amount_b': -3})
        self.assertEqual(by['event']['elements'][0]['index'], 0x13)
        self.assertEqual(by['invaders']['elements'][0]['fields'][0]['field'], 'offense_ships4')
        got = {f['field']: f['after'] for f in by['leader']['elements'][0]['fields']}
        self.assertEqual(got, {'status': 4, 'employer': 2})
        self.assertEqual(r['raw_ranges'], [])

    def test_fields_fit_their_element_and_do_not_overlap(self):
        for reg in savecmp.REGIONS:
            used = {}
            for f in reg.fields:
                self.assertLessEqual(f.off + f.size, reg.elem_size, f'{reg.name}.{f.name} leaves the element')
                for i in range(f.off, f.off + f.size):
                    self.assertNotIn(i, used, f'{reg.name}.{f.name} overlaps {used.get(i)}')
                    used[i] = f.name

    def test_save5_colony_star_and_ship_fields(self):
        a, b = blank(), blank()
        c = COLONY.start + 3 * 0x169
        b[c + 1], b[c + 0x129], b[c + 0x136 + 8], b[c + 0x4C] = 2, 1, 1, 7
        b[c + 0x167:c + 0x169] = (35010).to_bytes(2, 'little')
        s = STAR.start + 2 * 0x71
        b[s + 0x29], b[s + 0x38], b[s + 0x1F] = 9, 4, 0x10
        sh = savecmp.SHIP.start + 5 * 0x81
        b[sh + 0x11], b[sh + 0x1C], b[sh + 0x72], b[sh + 0x80] = 1, 3, 20, 1
        r = diff_saves(bytes(a), bytes(b))
        by = {reg['name']: reg for reg in r['regions']}
        names = lambda reg: {f['field'] for f in by[reg]['elements'][0]['fields']}
        self.assertEqual(names('colony'), {'reserved_for_empire', 'auto_build', 'building8', 'pop_job16',
                                           'last_scrap_stardate_x10'})
        self.assertEqual(names('star'), {'wormhole_partner', 'colonized_mask', 'lane_blocked_bits'})
        self.assertEqual(names('ship'), {'ship_kind', 'w0_id', 'crew_experience', 'new_this_turn'})
        self.assertEqual([e['unknown'] for reg in r['regions'] for e in reg['elements']], [[], [], []])


if __name__ == '__main__':
    unittest.main()
