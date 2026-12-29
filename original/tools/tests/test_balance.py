# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the difficulty measurement (balance.py) with made-up games."""
import argparse
import contextlib
import io
import json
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

    def test_reads_whole_games_only(self):
        with tempfile.TemporaryDirectory() as folder:
            text = "\n".join([line("O", 50, 0, 10), line("O", 50, 1, 30), "so-far g0 O 50 0 0 0 0 4 2",
                              line("R", 50, 0, 20), line("R", 50, 1, 99, 0), "so-far g0 R 50 0 0 0 0 4 2"])
            Path(folder, "g0.out").write_text(text + "\n", encoding="utf-8")
            with self.assertRaises(SystemExit):  # nothing whole there: never an empty answer
                balance.read(folder)
            Path(folder, "g0.out").write_text(text + "\ndone g0\n", encoding="utf-8")
            arms = balance.read(folder)["g0"][1]
            self.assertEqual(balance.measures(arms["O"][50], False)["people"], 20)
            fallen = balance.measures(arms["R"][50], False)  # a beaten empire counts as nothing
            self.assertEqual((fallen["people"], fallen["living"]), (10, 0.5))

    def test_a_broken_game_is_never_whole(self):
        end = "end g0 O 300 0 0 0 0 1 1 900 0 turns | -"
        self.assertTrue(balance.is_whole("g0", f"{end}\ndone g0\n"))
        self.assertFalse(balance.is_whole("g0", ""))
        self.assertFalse(balance.is_whole("g0", end + "\n"))
        self.assertFalse(balance.is_whole("g0", f"{end}\nbroken g0\n"))
        self.assertFalse(balance.is_whole("g0", "nogame g0 O no room\ndone g0\n"))
        self.assertFalse(balance.is_whole("g0", "end g0 O 7 0 0 0 0 1 1 900 0 error end turn: x | -\ndone g0\n"))

    def test_a_folder_belongs_to_one_program(self):
        with tempfile.TemporaryDirectory() as root:
            one, two, folder = Path(root, "one"), Path(root, "two"), Path(root, "games")
            one.write_bytes(b"1")
            two.write_bytes(b"2")
            balance.begin(folder, one, ["O=none", "R=rec"], 300, [0, 1])
            balance.begin(folder, one, ["O=none", "R=rec"], 300, [1, 2])
            self.assertEqual(balance.record_of(folder)["games"], [0, 1, 2])
            for program, arms, turns in ((two, ["O=none", "R=rec"], 300), (one, ["O=none"], 300), (one, ["O=none", "R=rec"], 50)):
                with self.assertRaises(SystemExit):
                    balance.begin(folder, program, arms, turns, [0])
            Path(root, "g0.out").write_text("done g0\n", encoding="utf-8")
            with self.assertRaises(SystemExit):  # games there, but nobody knows of which program
                balance.begin(Path(root), one, ["O=none", "R=rec"], 300, [0])

    def folder_of(self, root, people=20, taken=8, games=30, turns=balance.TURNS):
        """A folder with made-up whole games; PEOPLE and TAKEN are those of the recommended rules."""
        program = Path(root, "program")
        program.write_bytes(b"1")
        folder = Path(root, "games")
        balance.begin(folder, program, ["O=none", "R=rec"], 300, range(games))
        for n in range(games):
            empire = "1 {} " + " ".join(["9"] * (len(balance.FIELDS) - 2))
            # "-way.original" is the mark every new game has since batch 156: no switch
            text = [f"rules g{n} O -way.original,", f"rules g{n} R -way.original,fix.ai.design_rival,opt.galaxy.half_more_stars,"]
            for arm, many, lost in (("O", 20, 8), ("R", people, taken)):
                for t in turns:
                    text += [f"at g{n} {arm} {t} {p} {empire.format(many)}" for p in (0, 1)] + [f"so-far g{n} {arm} {t} 1 5 {lost} 0 6 7"]
                text.append(f"end g{n} {arm} 300 1 5 {lost} 0 6 7 900 0 turns | -")
            Path(folder, f"g{n}.out").write_text("\n".join([*text, f"done g{n}", ""]), encoding="utf-8")
        return folder

    def guarded(self, folder, kept=None):
        """What the guard says and its exit code."""
        file = Path(folder).parent / "kept.json"
        file.write_text(json.dumps(kept or {"accepted": {}, "batches": {}}), encoding="utf-8")
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            code = balance.guard(argparse.Namespace(dir=str(folder), file=str(file), source=None))
        return code, said.getvalue()

    @unittest.mock.patch.object(balance, "ENOUGH", 30)
    def test_guard_says_fine_only_with_every_game(self):
        with tempfile.TemporaryDirectory() as root:
            folder = self.folder_of(root)
            code, said = self.guarded(folder)
            self.assertEqual(code, 0, said)
            self.assertIn("30 games", said)
            Path(folder, "g7.out").unlink()
            with self.assertRaisesRegex(SystemExit, "g7"):
                self.guarded(folder)
        with tempfile.TemporaryDirectory() as root:  # no folder, no record, too few games, no number at a turn
            with self.assertRaises(SystemExit):
                self.guarded(Path(root, "mistyped"))
        with tempfile.TemporaryDirectory() as root:
            with self.assertRaisesRegex(SystemExit, "only 29 games"):
                self.guarded(self.folder_of(root, games=29))
        with tempfile.TemporaryDirectory() as root:
            with self.assertRaisesRegex(SystemExit, "turn 300"):
                self.guarded(self.folder_of(root, turns=balance.TURNS[:-1]))

    def test_a_refusal_ends_with_2(self):
        with tempfile.TemporaryDirectory() as root, contextlib.redirect_stderr(io.StringIO()) as said:
            Path(root, "kept.json").write_text('{"accepted": {}, "batches": {}}', encoding="utf-8")
            with unittest.mock.patch.object(sys, "argv", ["balance.py", "guard", str(Path(root, "no")), "--file", str(Path(root, "kept.json"))]):
                self.assertEqual(balance.run_program(), 2)
        self.assertIn("nothing can be said", said.getvalue())

    @unittest.mock.patch.object(balance, "ENOUGH", 30)
    def test_guard_sees_a_change(self):
        with tempfile.TemporaryDirectory() as root:
            code, said = self.guarded(self.folder_of(root, people=21))
            self.assertEqual(code, 1)
            self.assertRegex(said, r"outside\s+people turn 300: \+5\.0")

    @unittest.mock.patch.object(balance, "ENOUGH", 30)
    def test_keep_takes_the_switches_of_the_program(self):
        with tempfile.TemporaryDirectory() as root:
            folder, file = self.folder_of(root), Path(root, "kept.json")
            with contextlib.redirect_stdout(io.StringIO()):
                balance.keep(argparse.Namespace(dir=str(folder), file=str(file), batch="156"))
                kept = json.loads(file.read_text(encoding="utf-8"))
                self.assertEqual(kept["batches"]["156"]["switches"], "fix.ai.design_rival")
                self.assertEqual(kept["batches"]["156"]["games"], 30)
                # the source has other switches than those measured: that is not "fine"
                self.assertEqual(balance.guard(argparse.Namespace(dir=None, file=str(file), source=None)), 2)

    def test_batch_refuses_the_same_program_as_the_one_before(self):
        with tempfile.TemporaryDirectory() as root:
            folder = self.folder_of(root, games=3)
            args = argparse.Namespace(dir=str(Path(root, "new")), before=str(folder), program=str(Path(root, "program")), games=3, jobs=1)
            with self.assertRaisesRegex(SystemExit, "same program"):
                balance.batch(args)

    def test_rare_things_are_not_guarded(self):
        def look(people, taken):
            empire = dict.fromkeys(balance.FIELDS, 1) | {"people": people}
            return [{0: empire, 1: empire}, dict.fromkeys(balance.SO_FAR, 1) | {"taken": taken}]
        games = {f"g{n}": (["g", "2", "0", "0", "1", "300", "person"],
                           {"O": {t: look(20, n % 9 == 0) for t in balance.TURNS}, "R": {t: look(21, 0) for t in balance.TURNS}})
                 for n in range(60)}
        with unittest.mock.patch.object(balance, "read", return_value=games):
            found, rare = balance.numbers("-")
        self.assertEqual(found["all.people"]["50"], [5.0, 0.0, 60])
        self.assertNotIn("person.person_taken", found)  # 7 colonies in 60 games
        self.assertIn("person_taken 50 (7 and 0 times)", rare)  # but it is named

    def test_a_rare_thing_that_becomes_frequent_is_seen(self):
        for before, sign in ((0, None), (1, 900)):
            def look(taken):
                empire = dict.fromkeys(balance.FIELDS, 1)
                return [{0: empire, 1: empire}, dict.fromkeys(balance.SO_FAR, 1) | {"taken": taken}]
            games = {f"g{n}": (["g", "2", "0", "0", "1", "300", "person"],
                               {"O": {t: look(before) for t in balance.TURNS}, "R": {t: look(10) for t in balance.TURNS}}) for n in range(50)}
            with unittest.mock.patch.object(balance, "read", return_value=games):
                found = balance.numbers("-")[0]["person.person_taken"]["300"]
            self.assertEqual(found[0], sign)

    def test_verdict(self):
        self.assertEqual(balance.verdict(1.0, 0.5), "inside")
        self.assertEqual(balance.verdict(1.0, 1.5), "open")
        self.assertEqual(balance.verdict(-5.0, 1.5), "outside")
        self.assertEqual(balance.verdict(-5.0, 2.0), "open")  # 19 in 20 is not enough among 50 numbers
        self.assertEqual(balance.verdict(-5.0, 0.8, accepted=-5.5), "inside")


if __name__ == "__main__":
    unittest.main()
