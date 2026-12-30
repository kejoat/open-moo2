# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The comparison of the parts of a test run is red for every way to lose a test, and both workflows use it (#2496)."""
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_parts  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
WORKFLOWS = ROOT / ".github" / "workflows"
NAMES = [f"case {i}: [ä] <\"&'>  two spaces" for i in range(1, 11)]


def three():
    """Three good parts of NAMES, chosen as `ctest -I k,,3` does."""
    return [{"part": k, "of": 3, "commit": "c", "all": list(NAMES), "ran": NAMES[k - 1::3]} for k in (1, 2, 3)]


class FaultsTest(unittest.TestCase):
    def red(self, parts, word, of=3):
        found = test_parts.faults(parts, of)
        self.assertTrue(any(word in line for line in found), found)

    def test_every_test_once_is_green(self):
        self.assertEqual(test_parts.faults(three(), 3), [])
        self.assertEqual(test_parts.faults(three()[::-1], 3), [])

    def test_a_test_taken_out_of_a_part(self):
        parts = three()
        lost = parts[1]["ran"].pop()
        self.red(parts, f"ran in no part: {lost}")

    def test_a_test_in_two_parts(self):
        parts = three()
        parts[0]["ran"].append(parts[1]["ran"][0])
        self.red(parts, "ran too often")

    def test_a_test_nobody_knows(self):
        parts = three()
        parts[2]["ran"].append("new")
        self.red(parts, "not in the list of all tests: new")

    def test_a_part_missing_twice_there_or_of_another_split(self):
        self.red(three()[:2], "parts 1 to 3 are needed")
        self.red([], "parts 1 to 3 are needed")
        self.red(three() + three()[:1], "parts 1 to 3 are needed")
        self.red(three(), "parts 1 to 4 are needed", of=4)
        parts = three()
        parts[0]["of"] = 4
        self.red(parts, "parts 1 to 3 are needed")

    def test_empty_lists(self):
        parts = three()
        parts[0]["ran"] = []
        self.red(parts, "part 1 ran no test")
        self.red([{**part, "all": [], "ran": []} for part in three()], "empty list of all tests")

    def test_builds_that_differ(self):
        parts = three()
        parts[2]["all"] = NAMES[::-1]
        self.red(parts, "another list of all tests")
        parts = three()
        parts[2]["commit"] = "d"
        self.red(parts, "not of one commit")

    def test_many_lost_tests_are_counted(self):
        parts = [{**part, "all": NAMES + [f"x{i}" for i in range(50)]} for part in three()]
        self.red(parts, "ran in no part: 30 more")


class ProgramTest(unittest.TestCase):
    def compare(self, parts):
        with tempfile.TemporaryDirectory() as tmp:
            for i, part in enumerate(parts):
                file = Path(tmp) / f"list-{i}" / f"part-{part['part']}.json"
                file.parent.mkdir()
                file.write_text(json.dumps(part), encoding="utf-8")
            return subprocess.run([sys.executable, "-I", str(ROOT / "scripts/ci/test_parts.py"), "compare", tmp, "--of", "3"], capture_output=True).returncode

    def test_exit_code(self):
        self.assertEqual(self.compare(three()), 0)
        self.assertEqual(self.compare(three()[1:]), 1)
        self.assertEqual(self.compare([]), 1)

    def test_result_file_of_ctest(self):
        with tempfile.TemporaryDirectory() as tmp:
            file = Path(tmp) / "ran.xml"
            with self.assertRaises(test_parts.Wrong):
                test_parts.ran_names(file)
            file.write_text('<testsuite><testcase name="a [b] &lt;&quot;  c" status="run"/><testcase name="d" status="fail"/></testsuite>', encoding="utf-8")
            self.assertEqual(test_parts.ran_names(file), ['a [b] <"  c', "d"])
            file.write_text("<testsuite><testcase", encoding="utf-8")
            with self.assertRaises(test_parts.Wrong):
                test_parts.ran_names(file)


class WorkflowTest(unittest.TestCase):
    def test_ci_has_all_parts_or_one_job(self):
        text = (WORKFLOWS / "ci.yml").read_text(encoding="utf-8")
        # one plain line: the owner's landing tool reads the presets from it
        presets = re.search(r"\n        preset: \[([a-z, -]+)\]\n", text)[1].split(", ")
        self.assertEqual(presets, ["linux-clang-sanitize", "linux-gcc-release", "linux-gcc-debug"])
        line = next(x for x in text.splitlines() if x.startswith("        part: ${{ fromJSON(vars.USE_SELF_HOSTED == 'true' && "))
        own, github = (json.loads(x) for x in re.findall(r"'(\[[0-9, ]+\])'", line))
        left_out = [(preset, int(part)) for preset, part in re.findall(r"\n          - \{ preset: ([a-z-]+), part: (\d) \}", text)]
        jobs = [[(x, k) for x in presets for k in parts if (x, k) not in left_out] for parts in (own, github)]
        self.assertEqual(jobs[0], [(x, 0) for x in presets])
        self.assertEqual(jobs[1], [(presets[0], 1), (presets[0], 2), (presets[0], 3), (presets[1], 1), (presets[2], 1)])

    def test_no_job_of_ci_is_skipped_on_our_own_machine(self):
        # A run with a skipped job is no proof for a second one (step dup): the comparison says "one job" there instead.
        text = (WORKFLOWS / "ci.yml").read_text(encoding="utf-8")
        self.assertIn("\n    name: linux-parts (every test once)\n    needs: [changes, linux]\n"
                      "    if: ${{ !cancelled() && needs.changes.outputs.code == 'true' }}\n", text)

    def test_the_verdict_of_ci_needs_the_comparison(self):
        text = (WORKFLOWS / "ci.yml").read_text(encoding="utf-8")
        self.assertIn("\n    needs: [changes, guard, tests, format, linux, linux-parts, windows]\n", text)

    def test_both_workflows_choose_record_and_compare(self):
        for name, choice in (("ci.yml", "env.PART && format('-I {0},,3 --output-junit {1}/ran.xml', env.PART, runner.temp)"),
                             ("build-branch.yml", "format('-I {0},,{1} --output-junit {2}/ran.xml', matrix.part, matrix.of, runner.temp)")):
            text = (WORKFLOWS / name).read_text(encoding="utf-8")
            with self.subTest(workflow=name):
                self.assertIn(choice, text)
                self.assertEqual(len(re.findall(r"test_parts\.py\"? record ", text)), 1)
                self.assertEqual(len(re.findall(r"test_parts\.py\"? compare ", text)), 1)


if __name__ == "__main__":
    unittest.main()
