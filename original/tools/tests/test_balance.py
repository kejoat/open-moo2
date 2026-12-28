# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the difficulty measurement (balance.py) with made-up games."""
import sys
import tempfile
import unittest
import unittest.mock
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import balance  # noqa: E402

RULES = Path(__file__).resolve().parents[3] / "src/sim/src/rule_options.cpp"


def line(arm, turn, empire, people, alive=1):
    """An "at" line with PEOPLE and ones everywhere else."""
    return f"at g0 {arm} {turn} {empire} {alive} {people} " + " ".join(["1"] * (len(balance.FIELDS) - 2))


class Balance(unittest.TestCase):
    def test_every_recommended_switch_has_a_group(self):
        ids = balance.recommended(RULES.read_text(encoding="utf-8"))
        self.assertGreater(len(ids), 100)
        self.assertNotIn("fix.ai.ships_on_order", ids)  # held back
        self.assertNotIn("opt.galaxy.wide", ids)  # an option without the flag
        self.assertIn("fix.ai.design_rival", ids)
        self.assertEqual([i for i in ids if balance.group_of(i) == "other"], [])

    def test_arms(self):
        ids = ["fix.ai.a", "fix.galaxy.b", "fix.ui.c"]
        self.assertEqual(balance.arms_of("sum", ids), ["O=none", "R=rec"])
        self.assertIn("map=rec,-fix.galaxy.b", balance.arms_of("without", ids))
        self.assertEqual(balance.arms_of("switches", ids, "screens"), ["O=none", "fix.ui.c=none,+fix.ui.c"])
        with self.assertRaises(SystemExit):
            balance.arms_of("switches", ids, "leaders")

    def test_games_are_spread_evenly(self):
        games = [balance.game(n, 300).split() for n in range(400)]
        self.assertEqual(games[7], balance.game(7, 300).split())
        for level in range(5):
            self.assertEqual(sum(g[3] == str(level) for g in games), 80)
        for size in range(4):
            self.assertEqual(sum(g[2] == str(size) for g in games), 100)
        self.assertEqual(sum("person" in g[6] for g in games), 200)
        self.assertEqual({int(g[1]) for g in games}, set(range(2, 14)))

    def test_difference(self):
        percent, spread, mean = balance.difference([(100, 103), (200, 206), (50, 51.5)])
        self.assertAlmostEqual(percent, 3)
        self.assertAlmostEqual(spread, 0)
        self.assertAlmostEqual(mean, 350 / 3)
        self.assertGreater(balance.difference([(100, 150), (100, 50)])[1], 50)
        self.assertIsNone(balance.difference([(0, 1), (0, 1)]))

    def test_reads_complete_games_only(self):
        with tempfile.TemporaryDirectory() as folder:
            text = "\n".join([line("O", 50, 0, 10), line("O", 50, 1, 30), "so-far g0 O 50 0 0 0 0 4 2",
                              line("R", 50, 0, 20), line("R", 50, 1, 99, 0), "so-far g0 R 50 0 0 0 0 4 2"])
            Path(folder, "g0.out").write_text(text + "\n", encoding="utf-8")
            self.assertEqual(balance.read(folder), {})
            Path(folder, "g0.out").write_text(text + "\ndone g0\n", encoding="utf-8")
            arms = balance.read(folder)["g0"][1]
            self.assertEqual(balance.measures(arms["O"][50], False)["people"], 20)
            fallen = balance.measures(arms["R"][50], False)  # a beaten empire counts as nothing
            self.assertEqual((fallen["people"], fallen["living"]), (10, 0.5))

    def test_rare_things_are_not_guarded(self):
        def look(people, taken):
            empire = dict.fromkeys(balance.FIELDS, 1) | {"people": people}
            return [{0: empire, 1: empire}, dict.fromkeys(balance.SO_FAR, 1) | {"taken": taken}]
        games = {f"g{n}": (["g", "2", "0", "0", "1", "300", "person"],
                           {"O": {t: look(20, n % 9 == 0) for t in balance.TURNS}, "R": {t: look(21, 0) for t in balance.TURNS}})
                 for n in range(60)}
        with unittest.mock.patch.object(balance, "read", return_value=games):
            found = balance.numbers("-")
        self.assertEqual(found["all.people"]["50"], [5.0, 0.0, 60])
        self.assertNotIn("person.person_taken", found)  # 7 colonies in 60 games

    def test_verdict(self):
        self.assertEqual(balance.verdict(1.0, 0.5), "inside")
        self.assertEqual(balance.verdict(1.0, 1.5), "open")
        self.assertEqual(balance.verdict(-5.0, 1.5), "outside")
        self.assertEqual(balance.verdict(-5.0, 1.0, accepted=-5.5), "inside")


if __name__ == "__main__":
    unittest.main()
