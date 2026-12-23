# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the turn sequence tools (synthetic recordings, no game data).
Run: py -3 -I -m unittest discover original/tools/tests"""
import csv
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS))
import turn_seq_annotate as A  # noqa: E402
import turn_seq_steps as S  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

LABELS = TOOLS.parents[1] / 'docs' / 're' / 'labels.csv'
ROUTINES = TOOLS.parents[1] / 'docs' / 're' / 'turn-sequence-routines.csv'


class StepTableTest(unittest.TestCase):
    def test_sites_unique_and_ordered(self):
        sites = [s.site for s in S.STEPS]
        self.assertEqual(len(sites), len(set(sites)))
        self.assertEqual(sites, sorted(sites))
        self.assertEqual(len(S.STEPS), 51)

    def test_labels_exist_for_known_routines(self):
        labels = {int(r['address'], 16): r['name'] for r in csv.DictReader(open(LABELS, encoding='utf8'))}
        for s in S.STEPS:
            self.assertEqual(labels.get(s.target), s.label, f'{s.target:#x}')

    def test_routines_csv_covers_every_step_target(self):
        r = A.Routines(ROUTINES)
        for s in S.STEPS:
            row = r.find(s.target)
            self.assertIsNotNone(row, f'{s.target:#x}')
            self.assertEqual(row[2], s.label)


def synthetic(draw_in_wrong_step: bool = False, break_chain: bool = False) -> list[str]:
    """Two steps: the diplomacy turn begin (0x136FC, routine 0x5090C) and the research check (0x1376F, 0xE4F49)."""
    rng = Moo2Rng(0x12345678)
    lines = ['H stardate 35001 mode 0 rng 12345678 players 1000 2 colonies 2000 1']
    lines.append('M 136fc 1')
    rng.rnd(5)
    lines.append(f'R 5 {0x50dac + 0x10:x} {rng.state:08x}')
    lines.append('M 1376f 1')
    rng.rnd(100)
    st = rng.state ^ (1 if break_chain else 0)
    caller = 0x50dac + 0x10 if draw_in_wrong_step else 0xe44e0 + 0x20
    lines.append(f'R 100 {caller:x} {st:08x}')
    lines.append('M 1381b 1')
    return lines


class AnnotateTest(unittest.TestCase):
    def run_check(self, lines):
        """Runs the check on a temporary tree."""
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / 'rec.txt'
            p.write_text('\n'.join(lines) + '\n')
            head, ev = A.parse(p)
        runs, draws = A.annotate(head, ev, A.Routines(ROUTINES))
        return head, ev, runs, draws

    def test_steps_and_routines(self):
        head, ev, runs, draws = self.run_check(synthetic())
        self.assertEqual([r['step'] for r in runs], [8, 31, 51])
        self.assertEqual([d['routine'] for d in draws], ['diplomacy_relax_relations', 'research_turn_check'])
        self.assertEqual(A.check(head, ev, runs, draws), [])

    def test_wrong_step_is_reported(self):
        head, ev, runs, draws = self.run_check(synthetic(draw_in_wrong_step=True))
        errs = A.check(head, ev, runs, draws)
        self.assertEqual(len(errs), 1)
        self.assertIn('not in the static call tree', errs[0])

    def test_draw_after_the_last_step_is_not_an_error(self):
        lines = synthetic()
        rng = Moo2Rng(0)
        # a draw of a routine outside every step tree (the news screen) after the last step marker
        probe = Moo2Rng(int(lines[-2].split()[-1], 16))
        probe.rnd(4)
        lines.append(f'R 4 {0x21371 + 0x10:x} {probe.state:08x}')
        head, ev, runs, draws = self.run_check(lines)
        self.assertTrue(draws[-1]['after_turn'])
        self.assertEqual(A.check(head, ev, runs, draws), [])
        del rng

    def test_broken_chain_is_reported(self):
        head, ev, runs, draws = self.run_check(synthetic(break_chain=True))
        self.assertTrue(any('chain broken' in e for e in A.check(head, ev, runs, draws)))

    def test_record_names(self):
        head = {'players': (0x1000, 5), 'colonies': (0x9000, 3)}
        self.assertEqual(A.record_name(head, 0x1000 + 2 * 0xEA9), 'player2')
        self.assertEqual(A.record_name(head, 0x9000 + 0x169), 'colony1')
        self.assertEqual(A.record_name(head, 0x1234567), '1234567')


class RingDrainTest(unittest.TestCase):
    """The wrapping ring of turn_seq_record.py with a fake memory (no game, no DOSBox)."""

    def setUp(self):
        try:
            import turn_seq_record as R
        except Exception as e:      # the harness import needs the owner's install
            self.skipTest(f'recorder not importable here: {e}')
        self.R = R

    def fake(self, n_written: int, cap: int):
        """Puts records into a fake ring buffer."""
        R = self.R
        R.CAP = cap
        mem = bytearray(0x20 + cap * 12)
        for s in range(n_written):
            off = 0x10 + (s % cap) * 12
            mem[off:off + 12] = bytes([s & 255]) * 12
        mem[4:8] = n_written.to_bytes(4, 'little')

        class Inst:
            def mem(self, addr, n):
                return bytes(mem[addr - R.RING:addr - R.RING + n])
        return R.Drain(Inst())

    def test_reads_the_whole_ring_in_order(self):
        d = self.fake(10, 16)
        self.assertEqual(d.poll(), 10)
        self.assertEqual([e[0] & 255 for e in d.ev], list(range(10)))
        self.assertEqual(d.lost, 0)

    def test_wrapped_ring_keeps_the_newest_and_counts_lost(self):
        d = self.fake(40, 16)
        d.poll()
        self.assertEqual([e[0] & 255 for e in d.ev], list(range(24, 40)))
        self.assertEqual(d.lost, 24)

    def test_stub_wraps_the_slot_index(self):
        code = self.R.rec_block(b'', b'')
        self.assertIn(self.R.CAP.to_bytes(4, 'little'), code)
        self.assertIn(bytes.fromhex('FF05') + (self.R.RING + 4).to_bytes(4, 'little'), code)


class VersionOrderTest(unittest.TestCase):
    """Step orders of the other builds (#152): same call sites, other targets."""

    def test_every_version_maps_each_step_once(self):
        for name, idx in (('131', A.STEP_INDEX), ('140b23', A.STEP_INDEX_140), ('150', A.STEP_INDEX_150)):
            self.assertEqual(sorted(idx.values()), list(range(1, 52)), name)

    def test_140b23_runs_the_economy_step_first_of_the_ten(self):
        order = [A.STEP_INDEX_140[s.site] for s in S.STEPS[21:31]]
        self.assertEqual(order, [31, 22, 23, 24, 25, 26, 27, 28, 29, 30])

    def test_150_moves_two_calls(self):
        order = [A.STEP_INDEX_150[s] for s in sorted(A.STEP_INDEX_150)]
        self.assertEqual(order[order.index(4) - 1], 25)      # picks restore after the battle search
        self.assertEqual(order[order.index(30) + 1], 31)     # first economy pass right before the economy step
        self.assertEqual(A.STEP_INDEX_150[0x13765], 27)

    def test_annotate_uses_the_version_index(self):
        lines = ['M 13742 1', 'M 13747 1']
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / 'rec.txt'
            p.write_text('\n'.join(lines) + '\n')
            head, ev = A.parse(p)
        runs, _ = A.annotate(head, ev, A.Routines(ROUTINES), A.STEP_INDEX_140)
        self.assertEqual([r['step'] for r in runs], [31, 22])
        self.assertEqual(A.check(head, ev, runs, []), [])


if __name__ == '__main__':
    unittest.main()


class ExportTest(unittest.TestCase):
    def test_export_groups_draws_by_step_run(self):
        import turn_seq_export as X
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / 'rec.txt'
            p.write_text('\n'.join(synthetic()) + '\n')
            text = X.export(p)
        lines = text.splitlines()
        self.assertEqual(lines[0], 'turn 35001 12345678')
        self.assertIn('step 8', lines)
        self.assertIn('step 31', lines)
        self.assertEqual([x.split()[1] for x in lines if x.startswith('d ')], ['5', '100'])
        self.assertLess(lines.index('step 8'), lines.index('step 31'))

    def test_export_needs_the_start_state(self):
        import turn_seq_export as X
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / 'rec.txt'
            p.write_text('H stardate 35001 mode 0 players 1000 2\nM 136fc 1\n')
            with self.assertRaises(ValueError):
                X.export(p)


class CppStepTableTest(unittest.TestCase):
    def test_cpp_step_table_matches_the_step_table(self):
        """src/sim/src/turn.cpp lists the 51 steps with the same numbers and labels as turn_seq_steps.py."""
        import re
        text = (TOOLS.parents[1] / 'src' / 'sim' / 'src' / 'turn.cpp').read_text(encoding='utf8')
        rows = re.findall(r'^\s*\{(\d+), "([a-z0-9_]+)", K::', text, re.M)
        self.assertEqual(len(rows), 51)
        for (num, label), (n, step) in zip(rows, enumerate(S.STEPS, 1)):
            self.assertEqual((int(num), label), (n, step.label))
