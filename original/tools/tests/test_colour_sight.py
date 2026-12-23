# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests for colour_sight.py with made-up colours and pictures (no game data)."""
import contextlib
import io
import json
import sys
import tempfile
import unittest
from itertools import combinations
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import colour_sight as S  # noqa: E402
import lbxgfx  # noqa: E402
import turncmp  # noqa: E402  (colour_sight adds its folder)


def run(*args):
    """Exit code, standard output and error output of one command."""
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = S.main([str(a) for a in args])
    return code, out.getvalue(), err.getvalue()


class Measure(unittest.TestCase):
    def test_published_pairs(self):
        """Pairs of the test data of Sharma, Wu and Dalal (2005)."""
        for p, q, want in (((50, 2.6772, -79.7751), (50, 0, -82.7485), 2.0425), ((50, 2.5, 0), (73, 25, -18), 27.1492),
                           ((50, 2.5, 0), (61, -5, 29), 22.8977), ((50, 0, 0), (50, -1, 2), 2.3669),
                           ((2.0776, 0.0795, -1.1350), (0.9033, -0.0636, -0.5514), 0.9082)):
            self.assertAlmostEqual(S.ciede2000(p, q), want, 4)
            self.assertAlmostEqual(S.ciede2000(q, p), want, 4)

    def test_greys_stay_grey(self):
        for eye in S.EYES:
            for a, b in zip(S.seen((128, 128, 128), eye), (128, 128, 128)):
                self.assertAlmostEqual(a, b, delta=1)

    def test_known_confusions(self):
        red, green, blue, orange = (200, 60, 40), (110, 130, 40), (60, 120, 220), (240, 150, 20)
        self.assertGreater(S.distance(red, green), 40)
        self.assertLess(S.distance(red, green, "deutan"), 20)
        for eye in S.COLOUR_EYES:
            self.assertGreater(S.distance(blue, orange, eye), 40)
        self.assertEqual(len(set(S.seen(red, "mono"))), 1)

    def test_six_bit_colours(self):
        self.assertEqual(S.from_vga((0, 50, 63)), (0, 202, 255))


class Search(unittest.TestCase):
    def test_equals_trying_everything(self):
        steps = (0, 120, 250)
        pool = [(r, g, b) for r in steps for g in steps for b in steps]
        fixed = [(250, 0, 0), (0, 0, 0)]
        weights = dict.fromkeys(S.COLOUR_EYES, 1.0)
        least, group = S.farthest(fixed, pool, 3, weights)

        def worst(g):
            pairs = [*combinations(g, 2), *((a, b) for a in g for b in fixed)]
            return min(S.distance(a, b, e) for a, b in pairs for e in S.COLOUR_EYES)

        best = max(worst(g) for g in combinations([c for c in pool if c not in fixed], 3))
        self.assertAlmostEqual(least, best, delta=0.06)
        self.assertGreaterEqual(worst(group), least)

    def test_also_counts_for_normal_sight_only(self):
        red, green = (200, 60, 40), (110, 130, 40)  # alike for deutan eyes only
        eyes = {"normal": 1.0, "deutan": 1.0}
        self.assertLess(S.farthest([red], [green], 1, eyes)[0], 20)
        self.assertGreater(S.farthest([], [green], 1, eyes, also=[red])[0], 40)

    def test_too_few(self):
        with self.assertRaisesRegex(ValueError, "too few"):
            S.farthest([], [(1, 2, 3)], 2, {"normal": 1.0})


class Commands(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dir = Path(folder.name)
        self.png = self.dir / "in.png"
        lbxgfx.write_png(self.png, 2, 1, bytes((200, 60, 40, 255, 110, 130, 40, 255)))

    def test_picture(self):
        code, _, _ = run("picture", self.png, self.dir / "out.png", "--eyes", "normal,deutan")
        self.assertEqual(code, 0)
        w, h, rgb = turncmp.read_png(self.dir / "out.png")
        self.assertEqual((w, h), (2, 2))
        self.assertEqual(rgb[:6], bytes((200, 60, 40, 110, 130, 40)))
        self.assertEqual(rgb[6:9], bytes(S.seen((200, 60, 40), "deutan")))

    def test_confused(self):
        code, out, _ = run("confused", self.png, "--pixels", 1, "--least", 20, "--eyes", "deutan,tritan", "--json")
        self.assertEqual(code, 0)
        self.assertEqual([r["eye"] for r in json.loads(out)], ["deutan"])

    def test_distance_and_search(self):
        code, out, _ = run("distance", "FF0000", "#0000FF", "--json")
        self.assertEqual((code, len(json.loads(out))), (0, len(S.EYES)))
        (self.dir / "a.txt").write_text("000000 black\n")
        (self.dir / "b.txt").write_text("202020\nFFFFFF\n\n")
        code, out, _ = run("search", "--fixed", self.dir / "a.txt", "--from", self.dir / "b.txt", "--count", 1, "--json")
        self.assertEqual((code, json.loads(out)[0]["colours"]), (0, ["FFFFFF"]))

    def test_wrong_input(self):
        (self.dir / "bad.txt").write_text("red\n")
        code, _, err = run("search", "--fixed", self.dir / "bad.txt", "--from", self.dir / "bad.txt")
        self.assertEqual(code, 2)
        self.assertIn("'red' is not a colour", err)
        self.assertEqual(run("picture", self.dir / "none.png", self.dir / "o.png")[0], 2)
        code, _, err = run("confused", self.dir / "bad.txt")
        self.assertEqual(code, 2)
        self.assertIn("is not a PNG", err)


if __name__ == "__main__":
    unittest.main()
