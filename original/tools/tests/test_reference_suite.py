# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The table of original/tools/reference_suite.py must name every environment variable that a test in tests/ reads, so
that a new data-gated test cannot go unnoticed by the run before a merge (#230). Plus unit tests of the helpers."""
import contextlib
import io
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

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

    def test_what_runs_alone_has_a_reason(self):
        alone = {r["id"]: r["alone"] for r in self.table["runs"] if "alone" in r}
        self.assertIn("beside-run", alone)
        for run, why in alone.items():
            self.assertTrue(isinstance(why, str) and why.strip(), run)

    def test_every_excluded_variable_has_a_reason(self):
        for var, why in self.table["excluded"].items():
            self.assertTrue(why.strip(), var)


class Counts(unittest.TestCase):
    """A list of cases that gets shorter turns the comparison red (#1191)."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.refs = Path(folder.name) / "refs"
        (self.refs / "steps").mkdir(parents=True)
        self.counts = Path(folder.name) / "counts.json"
        self.write("list.txt", "# a comment\ncase 1\n\n  case 2\n   # another\ncase 3\n")
        for name in ("a.GAM", "a.steps", "b.GAM", "b.steps"):
            self.write(f"steps/{name}", "x")
        self.runs = [{"id": "one", "env": {"L": "refs:list.txt", "G": "game"}},
                     {"id": "two", "env": {"L": "refs:list.txt;refs:steps", "T": "tmp:x"}}]

    def write(self, name, text):
        (self.refs / name).write_text(text, encoding="utf-8")

    def test_every_reference_of_the_table_has_its_number(self):
        table = S.load_table()
        self.assertEqual(sorted(S.references_of(table["runs"])), sorted(S.load_counts()),
                         "write them on the PC with the references: reference_suite.py --write-counts")

    def test_what_counts(self):
        self.write("steps/readme.txt", "notes")
        self.write("steps/pending-7.case", "waits to be joined")
        self.write("one.GAM", "xyz")
        self.write("cases.bin", "12345")
        self.assertEqual([S.case_count(self.refs / n) for n in ("list.txt", "steps", "one.GAM", "cases.bin")], [3, 4, 1, 5])

    def test_fewer_cases_are_wrong_in_every_run_that_uses_them(self):
        S.write_counts(self.runs, self.refs, False, self.counts)
        counts = S.load_counts(self.counts)
        self.assertEqual(counts, {"list.txt": 3, "steps": 4})
        self.assertEqual(S.compare_counts(self.runs, self.refs, counts), ({}, []))
        self.write("list.txt", "case 1\n# case 2\ncase 3\n")
        wrong, more = S.compare_counts(self.runs, self.refs, counts)
        self.assertEqual((sorted(wrong), more), (["one", "two"], []))
        self.assertIn("list.txt has 2 cases, 3 are noted", wrong["one"])
        (self.refs / "steps/b.steps").unlink()
        wrong, _ = S.compare_counts(self.runs, self.refs, counts)
        self.assertNotIn("steps", wrong["one"])
        self.assertIn("steps has 3 cases, 4 are noted", wrong["two"])

    def test_more_cases_are_told_and_a_missing_number_is_wrong(self):
        self.write("list.txt", "1\n2\n3\n4\n")
        wrong, more = S.compare_counts(self.runs, self.refs, {"list.txt": 3})
        self.assertEqual(more, ["list.txt: 4 cases, noted 3"])
        self.assertEqual(list(wrong), ["two"])
        self.assertIn("no number of cases for steps (now 4)", wrong["two"])

    def test_a_smaller_number_is_written_only_on_purpose(self):
        S.write_counts(self.runs, self.refs, False, self.counts)
        self.write("list.txt", "case 1\n")
        with self.assertRaisesRegex(S.SetupError, "list.txt: 3 -> 1"):
            S.write_counts(self.runs, self.refs, False, self.counts)
        self.assertEqual(S.load_counts(self.counts)["list.txt"], 3)
        self.assertEqual(S.write_counts(self.runs, self.refs, True, self.counts), ["list.txt: 3 -> 1"])
        self.assertEqual(S.load_counts(self.counts)["list.txt"], 1)

    def test_a_run_with_fewer_cases_ends_red_although_its_tests_pass(self):
        S.write_counts(self.runs, self.refs, False, self.counts)
        table = {"runs": self.runs, "excluded": {}, "allowed_skips": []}
        passed = lambda run, *_: S.RunResult(run["id"], tests=[S.TestResult("t", "passed", "", run["id"])])  # noqa: E731
        call = ["--build-dir", str(self.refs), "--refs", str(self.refs), "--game", str(self.refs)]
        with mock.patch.multiple(S, load_table=lambda: table, COUNTS=self.counts, run_one=passed, MAIN=self.refs.parent,
                                 find_test_program=lambda d: d, load_counts=lambda: json.loads(self.counts.read_text())):
            for text, code, words in (("1\n2\n3\n", S.EXIT_OK, "result: OK"), ("1\n2\n", S.EXIT_FAIL, "PROBLEM in run one: list.txt has 2")):
                self.write("list.txt", text)
                out = io.StringIO()
                with contextlib.redirect_stdout(out):
                    self.assertEqual(S.main(call), code)
                self.assertIn(words, out.getvalue())

    def test_slow_runs_only_when_asked_for(self):
        table = {"runs": [{"id": "one", "tests": ["a*"]}, {"id": "two", "tests": ["b*"], "slow": True}], "excluded": {}, "allowed_skips": []}
        ran = []

        def passed(run, *_):
            ran.append(run["id"])
            return S.RunResult(run["id"], tests=[S.TestResult("t", "passed", "", run["id"])])
        call = ["--build-dir", str(self.refs), "--refs", str(self.refs), "--game", str(self.refs)]
        with mock.patch.multiple(S, load_table=lambda: table, run_one=passed, MAIN=self.refs.parent, find_test_program=lambda d: d,
                                 load_counts=dict):
            for more, want, code in (([], ["one"], S.EXIT_OK), (["--slow"], ["one", "two"], S.EXIT_OK), (["--only", "two"], [], S.EXIT_SETUP),
                                     (["--slow", "--only", "two"], ["two"], S.EXIT_OK), (["--slow-only"], ["two"], S.EXIT_OK),
                                     (["--slow-only", "--only", "one"], [], S.EXIT_SETUP)):
                ran.clear()
                said = io.StringIO()
                with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(said):
                    self.assertEqual(S.main(call + more), code, said.getvalue())
                self.assertEqual(sorted(ran), want)
                self.assertEqual("two" in said.getvalue(), not {"--slow", "--slow-only"} & set(more))

    def test_a_skipped_slow_test_is_red_in_the_run_of_all_slow_ones(self):
        table = {"runs": [{"id": "slow", "tests": ["a*"], "slow": True}], "excluded": {}, "allowed_skips": []}
        call = ["--build-dir", str(self.refs), "--refs", str(self.refs), "--game", str(self.refs), "--slow-only"]
        for status, code in (("passed", S.EXIT_OK), ("skipped", S.EXIT_FAIL)):
            result = S.RunResult("slow", tests=[S.TestResult("t", status, "no data", "slow")])
            with mock.patch.multiple(S, load_table=lambda: table, run_one=lambda *_, r=result: r, MAIN=self.refs.parent, find_test_program=lambda d: d,
                                     load_counts=dict), contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(S.main(call), code, status)

    def test_a_run_stopped_for_its_time_shows_what_it_said(self):
        late = S.subprocess.TimeoutExpired("x", 7, stderr=b"place: report, secret: spies\n")
        with mock.patch.object(S.subprocess, "run", side_effect=late) as run:
            result = S.run_one({"id": "r", "tests": ["a*"], "timeout": 7}, self.refs, self.refs, self.refs, self.refs, 1500)
        self.assertEqual(run.call_args.kwargs["timeout"], 7)
        self.assertIn("timeout after 7 s", result.problem)
        self.assertIn("place: report, secret: spies", result.problem)


class Alone(unittest.TestCase):
    """Runs that measure real time have the PC for themselves: after all others, one after the other."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dir = Path(folder.name)

    def result(self, run, status="passed", detail="", said=""):
        return S.RunResult(run["id"], tests=[S.TestResult("counts", status, detail, run["id"], said=said)])

    def test_they_come_last_and_one_after_the_other(self):
        runs = [{"id": "time-1", "alone": "why"}, {"id": "a"}, {"id": "b"}, {"id": "time-2", "alone": "why"}, {"id": "c"}, {"id": "d"}]
        lock, both, working, seen = threading.Lock(), threading.Barrier(2), [], []

        def one(run, *_):
            with lock:
                working.append(run["id"])
                seen.append((run["id"], list(working)))
            if run["id"] in ("a", "b"):
                both.wait(30)  # these two work at the same time, else the test would say nothing
            with lock:
                working.remove(run["id"])
            return self.result(run)
        with mock.patch.object(S, "run_one", one):
            results = S.run_all(runs, self.dir, self.dir, self.dir, self.dir, 9, 4)
        self.assertEqual([r.run_id for r in results], [r["id"] for r in runs])
        self.assertEqual(seen[-2:], [("time-1", ["time-1"]), ("time-2", ["time-2"])])
        self.assertEqual(sorted(x[0] for x in seen[:-2]), ["a", "b", "c", "d"])
        self.assertTrue(any(len(with_it) > 1 for _, with_it in seen[:-2]))

    def suite(self, tries, alone=True):
        """The whole command with one run whose tries end like this; exit code and what it said."""
        left, scratches = list(tries), []

        def one(run, exe, refs, game, scratch, timeout):
            scratches.append(scratch)
            return self.result(run, *left.pop(0))
        table = {"runs": [{"id": "time", "tests": ["a*"], **({"alone": "why"} if alone else {})}], "excluded": {}, "allowed_skips": []}
        out = io.StringIO()
        with mock.patch.multiple(S, load_table=lambda: table, run_one=one, MAIN=self.dir, find_test_program=lambda d: d, load_counts=dict), \
                contextlib.redirect_stdout(out):
            code = S.main(["--build-dir", str(self.dir), "--refs", str(self.dir), "--game", str(self.dir)])
        self.assertEqual(len(set(scratches)), len(scratches))  # the second try has a folder of its own
        return code, out.getvalue(), len(left)

    def test_a_red_one_runs_once_more_and_both_numbers_are_told(self):
        red = ("failed", "CHECK( pictures > 400 )\n384 > 400", "384 pictures")
        code, said, left = self.suite([red, ("passed", "", "481 pictures")])
        self.assertEqual((code, left), (S.EXIT_OK, 0))
        for words in ("RAN TWICE, alone: time", "first try: failed: counts; CHECK( pictures > 400 ) / 384 > 400; 384 pictures",
                      "second try: passed: counts; 481 pictures", "failed 0", "result: OK"):
            self.assertIn(words, said)
        code, said, left = self.suite([red, ("failed", "390 > 400", "390 pictures"), ("passed",)])
        self.assertEqual((code, left), (S.EXIT_FAIL, 1))  # not a third time
        self.assertIn("384 pictures", said)
        self.assertIn("second try: failed: counts; 390 > 400; 390 pictures", said)
        self.assertIn("result: NOT OK", said)

    def test_a_green_one_and_one_without_the_mark_run_once(self):
        code, said, left = self.suite([("passed",), ("passed",)])
        self.assertEqual((code, left), (S.EXIT_OK, 1))
        self.assertNotIn("RAN TWICE", said)
        code, said, left = self.suite([("failed", "a real fault"), ("passed",)], alone=False)
        self.assertEqual((code, left), (S.EXIT_FAIL, 1))
        self.assertNotIn("RAN TWICE", said)

    def test_what_a_test_printed_is_kept(self):
        report = self.dir / "r.xml"
        report.write_text('<testsuites><testsuite tests="3"><testcase name="a"><system-out>\nrun: 391 pictures\nrun: 384 pictures\n</system-out>'
                          '<failure>384 > 400</failure></testcase><testcase name="b"/></testsuite></testsuites>', encoding="utf-8")
        tests, _ = S.parse_junit(report, "r")
        self.assertEqual([t.said for t in tests], ["run: 391 pictures | run: 384 pictures", ""])


class Installed(unittest.TestCase):
    """Runs with "if_installed" (#2849): skipped without their data, and red when none of their tests ran."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.install = Path(folder.name) / "original" / "install"
        (self.install / "1.31-en").mkdir(parents=True)
        self.table = {"runs": [{"id": "all", "tests": ["a*"], "env": {"MOO2_LBX_DIR": "game"}},
                               {"id": "all-fr", "tests": ["a*"], "env": {"MOO2_LBX_DIR": "install:1.31-fr"}, "if_installed": "French only"}],
                      "excluded": {}, "allowed_skips": []}
        self.ran = []

    def suite(self, status, *more, count=3):
        """Runs the suite; the tests of the run all-fr end as `status`, those of the other one pass. Exit code, words, report."""
        def run_one(run, *_):
            self.ran.append(run["id"])
            how = status if run["id"] == "all-fr" else "passed"
            return S.RunResult(run["id"], tests=[S.TestResult(f"t{n}", how, "MOO2_LBX_DIR is not set", run["id"]) for n in range(count)])
        out, report = io.StringIO(), io.StringIO()
        call = ["--build-dir", ".", "--refs", ".", "--game", str(self.install / "1.31-en"), "--json", *more]
        with mock.patch.multiple(S, load_table=lambda: self.table, run_one=run_one, MAIN=self.install.parents[1],
                                 find_test_program=lambda d: d, load_counts=dict):
            with contextlib.redirect_stdout(report), contextlib.redirect_stderr(out):
                code = S.main(call)
        return code, out.getvalue(), json.loads(report.getvalue())

    def test_without_the_data_it_is_skipped_and_says_why(self):
        for more in ((), ("--only", "all-fr")):
            self.ran.clear()
            code, words, report = self.suite("failed", *more)
            self.assertEqual(code, S.EXIT_OK, words)
            self.assertNotIn("all-fr", self.ran)
            self.assertIn("run all-fr: skipped, no game data in ", words)
            self.assertIn("1.31-fr (French only)", words)
            self.assertIn("1.31-fr", report["runs"][-1]["absent"])

    def test_with_the_data_it_says_how_many_ran(self):
        (self.install / "1.31-fr").mkdir()
        code, words, report = self.suite("passed")
        self.assertEqual((code, self.ran), (S.EXIT_OK, ["all", "all-fr"]), words)
        self.assertRegex(words, r"run all-fr: 3 tests, [\d.]+ s, 3 of them ran")
        self.assertEqual((report["runs"][1]["ran"], "absent" in report["runs"][1]), (3, False))
        self.assertEqual(self.suite("failed")[0], S.EXIT_FAIL)

    def test_when_none_ran_it_is_red_although_they_pass_in_another_run(self):
        (self.install / "1.31-fr").mkdir()
        code, words, _ = self.suite("skipped")
        self.assertEqual(code, S.EXIT_FAIL, words)
        self.assertIn("PROBLEM in run all-fr: none of its 3 tests ran, the first says: MOO2_LBX_DIR is not set", words)
        del self.table["runs"][1]["if_installed"]  # so it was before: nobody saw it
        self.assertEqual(self.suite("skipped")[0], S.EXIT_OK)

    def test_the_campaigns_run_with_each_of_the_three_languages_and_none_is_left_out(self):
        runs = {r["id"]: r for r in S.load_table()["runs"]}
        every = "[data][campaign]"
        for code in ("fr", "es", "it"):
            quick, slow = runs[f"campaign-{code}"], runs[f"campaign-{code}-long"]
            for run in (quick, slow):
                self.assertEqual(run["env"], {"MOO2_LBX_DIR": f"install:1.31-{code}"})
                self.assertIn("if_installed", run)
            self.assertEqual((quick.get("slow", False), slow.get("slow")), (False, True))
            # What the quick one leaves out is what the slow one takes.
            self.assertTrue(all(t.startswith(every) for t in slow["tests"]), slow["tests"])
            self.assertEqual(quick["tests"], [every + "".join("~" + t.removeprefix(every) for t in slow["tests"])])

    def test_every_run_with_the_mark_has_a_reason_and_an_install(self):
        for run in S.load_table()["runs"]:
            if "if_installed" in run:
                self.assertTrue(isinstance(run["if_installed"], str) and run["if_installed"].strip(), run["id"])
                self.assertIn("install:", " ".join(run["env"].values()), run["id"])


class Recorded(unittest.TestCase):
    """A run that plays a recorded game with one of the tools (#1827)."""

    def test_the_tool_gets_the_game_program_and_its_exit_code_counts(self):
        with tempfile.TemporaryDirectory() as folder:
            tests = Path(folder) / "tests" / "openmoo2_tests.exe"
            game = Path(folder) / "src" / "app" / "openmoo2.exe"
            for p in (tests, game):
                p.parent.mkdir(parents=True)
                p.write_bytes(b"")
            run = {"id": "r", "recorded": {"tool": "human_cmp.py", "series": "refs:games/A", "args": ["--known", "6:orders"]}}
            for code, status in ((0, "passed"), (1, "failed")):
                done = S.subprocess.CompletedProcess([], code, stdout="A: 15 turns\n", stderr="")
                with mock.patch.object(S.subprocess, "run", return_value=done) as called:
                    result = S.run_one(run, tests, Path("refs"), Path("game"), Path(folder), 9)
                command = called.call_args.args[0]
                self.assertEqual(command[2:7], [str(Path(S.__file__).parent / "turncmp" / "human_cmp.py"), str(game), "game",
                                                str(Path("refs") / "games/A"), str(Path(folder) / "r-out")])
                self.assertEqual(command[-2:], ["--known", "6:orders"])
                self.assertEqual([t.status for t in result.tests], [status])
                self.assertEqual("15 turns" in result.tests[0].detail, code == 1)
            self.assertEqual(S.references_of([run]), {"games/A": ["r"]})
            game.unlink()
            with self.assertRaises(S.SetupError):
                S.find_game_program(tests)


    def test_a_build_without_the_game_program_is_told_before_anything_runs(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "refs" / "games").mkdir(parents=True)
            tests = root / "tests" / "openmoo2_tests.exe"
            tests.parent.mkdir()
            tests.write_bytes(b"")
            table = {"runs": [{"id": "one", "tests": ["a*"]}, {"id": "two", "tests": [], "recorded": {"tool": "human_cmp.py", "series": "refs:games"}}],
                     "excluded": {}, "allowed_skips": []}
            ran, said = [], io.StringIO()
            call = ["--build-dir", str(root), "--refs", str(root / "refs"), "--game", str(root)]
            with mock.patch.multiple(S, load_table=lambda: table, run_one=lambda run, *_: ran.append(run["id"]), MAIN=root, load_counts=dict):
                with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(said):
                    self.assertEqual(S.main(call), S.EXIT_SETUP)
            self.assertEqual(ran, [])
            self.assertIn("no game program", said.getvalue())

    def test_a_recorded_game_does_not_see_the_callers_variables(self):
        with mock.patch.dict(S.os.environ, {"OPENMOO2_LOG": "x", "MOO2_LBX_DIR": "y", "PATH_OF_MINE": "z"}):
            env = S.clean_environment()
        self.assertEqual([env.get(k) for k in ("OPENMOO2_LOG", "MOO2_LBX_DIR", "PATH_OF_MINE")], [None, None, "z"])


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

    CATCH = ('<Catch2TestRun><TestCase name="t">{0}<OverallResult success="false"/></TestCase>'
             '<TestCase name="good"><OverallResult success="true"/></TestCase></Catch2TestRun>')
    RED = ('<Info filename="a" line="1">\n  {0} x.GAM\n</Info><Info filename="a" line="2"/><Info filename="a" line="3">{1} pixels</Info>'
           '<Expression success="false" type="CHECK" filename="tests\\app\\a_test.cpp" line="9"><Original>\n best == 0\n</Original><Expanded>{1} == 0</Expanded></Expression>')

    def finds(self, xml):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "r.xml"
            p.write_text(xml, encoding="utf-8")
            return S.parse_finds(p)

    def test_every_red_check_is_read(self):
        """The JUnit report names one of them only (#2492). It calls a section test/section."""
        xml = self.CATCH.format(self.RED.format("leader-offer", 63) + self.RED.format("bombing", 7) +
                                '<Section name=" part "><Info filename="a" line="1">inside</Info><Exception filename="b.cpp" line="4">out of range</Exception>'
                                '<Section name="deeper"><Failure filename="b.cpp" line="7">deep</Failure></Section></Section>'
                                '<Failure filename="b.cpp" line="5">said</Failure><FatalErrorCondition filename="b.cpp" line="6">SIGSEGV</FatalErrorCondition>')
        self.assertEqual(self.finds(xml), ({
            "t": ["leader-offer x.GAM | 63 pixels | CHECK( best == 0 ) with 63 == 0 at a_test.cpp(9)",
                  "bombing x.GAM | 7 pixels | CHECK( best == 0 ) with 7 == 0 at a_test.cpp(9)",
                  "Failure said at b.cpp(5)", "FatalErrorCondition SIGSEGV at b.cpp(6)"],
            "t/part": ["inside | Exception out of range at b.cpp(4)"], "t/part/deeper": ["Failure deep at b.cpp(7)"]}, True))

    def test_an_exception_in_a_check_and_a_good_check(self):
        xml = self.CATCH.format('<Expression success="true" type="CHECK" filename="a.cpp" line="1"><Original>x</Original><Expanded>1</Expanded></Expression>'
                                '<Expression success="false" type="REQUIRE" filename="a.cpp" line="2"><Original>f()</Original><Expanded>f()</Expanded>'
                                '<Exception filename="a.cpp" line="2">broken</Exception></Expression>')
        self.assertEqual(self.finds(xml)[0]["t"], ["REQUIRE( f() ) with f(), Exception: broken at a.cpp(2)"])

    def test_a_list_that_ends_in_the_middle_and_a_very_long_one(self):
        xml = self.CATCH.format(self.RED.format("one", 1) + self.RED.format("two", 2) + self.RED.format("three", 3))
        found, whole = self.finds(xml[:xml.index("three")])
        self.assertEqual((len(found["t"]), whole), (2, False))
        self.assertEqual(self.finds(""), ({}, False))
        self.assertEqual((2, True), (lambda f: (len(f[0]["t"]), f[1]))(self.finds(self.CATCH.format(self.RED.format("odd \x01\uffff", 1) + self.RED.format("two", 2)))))
        lines = self.finds(self.CATCH.format(self.RED.format("x", 1) * (S.MOST_FINDS + 7)))[0]["t"]
        self.assertEqual((len(lines), lines[-1]), (S.MOST_FINDS + 1, "... and 7 more"))

    def report_of(self, *runs):
        out = io.StringIO()
        S.print_report(S.build_report(runs, S.combine(runs, {"allowed_skips": []}), {"allowed_skips": []}, 1.0), out)
        return out.getvalue()

    def test_the_report_names_every_red_check_of_every_run(self):
        """English and German data are two runs of the same test: neither hides the other."""
        runs = [S.RunResult(r, tests=[S.TestResult("t", "failed", "first", r, 0.0, finds)]) for r, finds in (("en", ["case 1", "case 2"]), ("de", ["case 3"]))]
        text = self.report_of(*runs)
        for line in ("every red check", "en: case 1", "en: case 2", "de: case 3"):
            self.assertIn(line, text)
        one = S.RunResult("en", tests=[S.TestResult("t", "failed", "first", "en", 0.0, ["one"])])
        self.assertNotIn("every red check", self.report_of(one))
        one.tests[0].finds = [S.ONLY_FIRST]
        self.assertIn(S.ONLY_FIRST, self.report_of(one))  # whatever hides the others is said

    def run_of(self, body, filters=("t",), timeout=60):
        """The whole way: a stand-in for the test program that writes both reports as Catch2 does. The last argument is the filter."""
        program = ("import sys, time\nfrom pathlib import Path\nout = dict(a.split('::out=') for a in sys.argv if '::out=' in a)\n"
                   "junit, every = Path(out['junit']), Path(out['xml'])\n" + body)
        with tempfile.TemporaryDirectory() as d:
            script, real = Path(d) / "program.py", S.subprocess.run
            script.write_text(program, encoding="utf-8")
            S.subprocess.run = lambda cmd, **kw: real([sys.executable, str(script), *cmd[1:]], **kw)
            try:
                return [S.run_one({"id": f"r{k}", "tests": [t]}, script, Path(d), Path(d), Path(d), timeout) for k, t in enumerate(filters)]
            finally:
                S.subprocess.run = real

    def junit(self, *names):
        cases = "".join(f'<testcase name="{n}"><failure message="m">first</failure></testcase>' for n in names)
        return f"junit.write_text({f'<testsuites><testsuite tests=^2^>{cases}</testsuite></testsuites>'.replace('^', chr(34))!r})\n"

    def test_a_program_with_several_red_checks(self):
        two = self.CATCH.format(self.RED.format("one", 1) + self.RED.format("two", 2))
        whole, without = self.run_of(self.junit("t") + f"if 'WITHOUT' not in sys.argv[-1]: every.write_text({two!r})\nsys.exit(42)\n", ("t", "WITHOUT"))
        self.assertEqual(len(whole.tests[0].finds), 2)
        self.assertIn("two x.GAM", whole.tests[0].finds[1])
        self.assertEqual(without.tests[0].finds, [S.ONLY_FIRST, S.CUT_OFF])

    def test_a_program_with_red_sections(self):
        """A test in parts: the JUnit report has one line for each part, the other report one test with all of them (#2492)."""
        parts = self.CATCH.format("".join(f'<Section name="{p}">{self.RED.format(p, 1)}{self.RED.format(p, 2)}</Section>' for p in ("first", "second")))
        run, = self.run_of(self.junit("t/first", "t/second", "t/unknown") + f"every.write_text({parts!r})\nsys.exit(42)\n")
        self.assertEqual([len(t.finds) for t in run.tests], [2, 2, 1])
        self.assertIn("second x.GAM | 2 pixels", run.tests[1].finds[1])
        self.assertEqual(run.tests[2].finds, [S.ONLY_FIRST])
        text = self.report_of(run)
        for line in ("first x.GAM | 2 pixels", "second x.GAM | 1 pixels", S.ONLY_FIRST):
            self.assertIn(line, text)

    def test_a_program_that_ends_in_the_middle_tells_what_it_found(self):
        half = self.CATCH.format(self.RED.format("one", 1) + self.RED.format("two", 2) + self.RED.format("three", 3))
        half = half[:half.index("three")]
        crash, = self.run_of(f"every.write_text({half!r})\nsys.exit(3)\n")
        slow, = self.run_of(f"every.write_text({half!r})\ntime.sleep(60)\n", timeout=4)
        for run, problem in ((crash, "no test ran (exit code 3"), (slow, "timeout after 4 s")):
            self.assertIn(problem, run.problem)
            self.assertEqual(len(run.finds), 2)
            text = self.report_of(run)
            self.assertIn("red before that: t: two x.GAM | 2 pixels", text)
            self.assertIn("result: NOT OK", text)

    def test_a_name_in_another_script_does_not_end_the_report(self):
        code = "import reference_suite as S\nimport sys\ntry: S.main(['--list'])\nexcept SystemExit: pass\nprint('\\u2192')\nprint('end')\n"
        r = subprocess.run([sys.executable, "-c", code], cwd=Path(S.__file__).parent, capture_output=True, env={**os.environ, "PYTHONIOENCODING": "cp1252"}, check=False)
        self.assertTrue(r.stdout.decode("cp1252").rstrip().endswith("end"), r.stderr[-300:])


if __name__ == "__main__":
    unittest.main()
