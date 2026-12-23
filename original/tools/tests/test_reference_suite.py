# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The table of original/tools/reference_suite.py must name every environment variable that a test in tests/ reads, so
that a new data-gated test cannot go unnoticed by the run before a merge (#230). Plus unit tests of the helpers."""
import io
import re
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import reference_suite as S  # noqa: E402

REPO = Path(__file__).resolve().parents[3]
VARIABLE = re.compile(r'"((?:MOO2|OPENMOO2)_[A-Z0-9_]+)"')
# read by the program itself or set by the suite, not reference data of a test
NOT_TEST_INPUT = {"OPENMOO2_MUTE", "OPENMOO2_LOG", "OPENMOO2_LOG_SCOPE", "OPENMOO2_JOBS", "MOO2_REPO_ROOT"}


def variables_read_by_tests() -> set[str]:
    """Environment variables the C++ tests read."""
    found = set()
    for path in [*(REPO / "tests").rglob("*.cpp"), *(REPO / "tests").rglob("*.hpp")]:
        found.update(VARIABLE.findall(path.read_text(encoding="utf-8", errors="replace")))
    return found - NOT_TEST_INPUT


class Table(unittest.TestCase):
    def setUp(self):
        self.table = S.load_table()

    def test_every_variable_of_the_tests_is_in_the_table(self):
        missing = sorted(variables_read_by_tests() - S.table_variables(self.table))
        self.assertEqual(missing, [], "add these to a run's env or to 'excluded' (with the reason) in reference_suite.json")

    def test_table_names_no_variable_the_tests_do_not_read(self):
        pending = {v for r in self.table["runs"] if r.get("optional") for v in r.get("env", {})}  # test not merged yet
        stale = sorted(S.table_variables(self.table) - variables_read_by_tests() - pending)
        self.assertEqual(stale, [], "these variables are no longer read by any test in tests/")

    def test_a_variable_is_not_both_set_and_excluded(self):
        set_in_runs = {v for r in self.table["runs"] for v in r.get("env", {})}
        self.assertEqual(sorted(set_in_runs & set(self.table["excluded"])), [])

    def test_every_value_has_a_known_kind(self):
        for run in self.table["runs"]:
            for var, spec in run.get("env", {}).items():
                S.resolve_value(spec, Path("refs"), Path("game"), Path(tempfile.gettempdir()) / "ref-suite-test", "t")

    def test_every_skip_allowance_has_a_reason(self):
        for entry in self.table["allowed_skips"]:
            self.assertTrue(entry["test"] and entry["reason"], entry)

    def test_every_excluded_variable_has_a_reason(self):
        for var, why in self.table["excluded"].items():
            self.assertTrue(why.strip(), var)


class Helpers(unittest.TestCase):
    def test_filter_escapes_names_and_keeps_tags(self):
        self.assertEqual(S.catch_filter(["[data]~[smk]", "a, b [x]*", "plain"]),
                         '[data]~[smk],"a\\, b \\[x\\]*","plain"')

    def test_junit_status(self):
        xml = ('<testsuites><testsuite tests="7"><testcase name="ok" time="0.5"/>'
               '<testcase name="bad"><failure message="m">text</failure></testcase>'
               '<testcase name="sk"><skipped type="SKIP">\nSKIPPED\nX is not set\nat f.cpp(1)\n</skipped></testcase>'
               '</testsuite></testsuites>')
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "r.xml"
            p.write_text(xml, encoding="utf-8")
            tests, assertions = S.parse_junit(p, "run")
        self.assertEqual([(t.name, t.status) for t in tests], [("ok", "passed"), ("bad", "failed"), ("sk", "skipped")])
        self.assertEqual(tests[2].detail, "X is not set")
        self.assertEqual(assertions, 7)

    def test_combine_skip_in_one_run_is_covered_by_a_pass_in_another(self):
        a = S.RunResult("a", tests=[S.TestResult("t1", "skipped", "no data", "a"), S.TestResult("t2", "skipped", "no data", "a")])
        b = S.RunResult("b", tests=[S.TestResult("t1", "passed", "", "b")])
        c = S.combine([a, b], {"allowed_skips": []})
        self.assertEqual([t.name for t in c["passed"]], ["t1"])
        self.assertEqual([t.name for t in c["unexpected"]], ["t2"])

    def test_a_failure_in_any_run_wins(self):
        a = S.RunResult("a", tests=[S.TestResult("t", "passed", "", "a")])
        b = S.RunResult("b", tests=[S.TestResult("t", "failed", "boom", "b")])
        self.assertEqual([t.name for t in S.combine([a, b], {"allowed_skips": []})["failed"]], ["t"])

    def test_every_failing_run_of_a_test_is_named(self):
        runs = [S.RunResult(r, tests=[S.TestResult("t", "failed", "x", r, 0.0)]) for r in ("r1", "r2")]
        combined = S.combine(runs, {"allowed_skips": []})
        out = io.StringIO()
        S.print_report(S.build_report(runs, combined, {"allowed_skips": []}, 1.0), out)
        self.assertIn("FAILED [r1, r2] t", out.getvalue())


if __name__ == "__main__":
    unittest.main()
