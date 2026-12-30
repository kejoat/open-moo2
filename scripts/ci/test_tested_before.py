# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Which earlier run lets a push to main skip the builds (#52, #2507): made-up repositories and answers, nothing is asked on the net."""
import contextlib
import io
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import tested_before as before  # noqa: E402

GREEN = ("guard (x)", "tests", "windows")


class TestedBefore(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.addCleanup(tmp.cleanup)
        self.repo, self.output = Path(tmp.name) / "repo", Path(tmp.name) / "output"
        self.repo.mkdir()
        self.runs, self.jobs = [], {}
        self.git("init", "-q", "-b", "main")
        self.tip = self.commit({"src/a.cpp": "a\n" * 30, "website/a.md": "a\n"})
        self.batch = self.commit({"src/b.cpp": "b\n"})  # what the run of the batch tested

    def git(self, *args):
        env = {**os.environ, "GIT_CONFIG_GLOBAL": os.devnull, "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.com",
               "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@example.com"}
        r = subprocess.run(["git", *args], cwd=self.repo, capture_output=True, text=True, env=env, check=False)
        self.assertEqual(0, r.returncode, r.stderr)
        return r.stdout.strip()

    def commit(self, files, remove=()):
        for name, text in files.items():
            (self.repo / name).parent.mkdir(parents=True, exist_ok=True)
            (self.repo / name).write_text(text, encoding="utf-8", newline="\n")
        for name in remove:
            (self.repo / name).unlink()
        self.git("add", "-A")
        self.git("commit", "-q", "--allow-empty", "-m", "x")
        return self.git("rev-parse", "HEAD")

    def run_of(self, sha, jobs=GREEN, bad=None, total=None, **more):
        """A run by hand of this commit; bad = {job: conclusion}, total = how many jobs GitHub says there are."""
        run = {"id": 100 + len(self.runs), "head_sha": sha, "head_branch": "int-batch7", "event": "workflow_dispatch", "conclusion": "success", **more}
        self.runs.insert(0, run)
        found = [{"name": n, "conclusion": (bad or {}).get(n, "success")} for n in jobs]
        self.jobs[run["id"]] = {"total_count": len(found) if total is None else total, "jobs": found}
        return run["id"]

    def answer(self, path):
        """GitHub, made up. The list of runs leaves nothing out by itself: the script has to look at every one."""
        if m := re.match(r"actions/runs/(\d+)/jobs", path):
            return self.jobs[int(m[1])]
        only = re.search(r"head_sha=(\w+)", path)
        return {"workflow_runs": [r for r in self.runs if not only or r["head_sha"] == only[1]][:100]}

    def outputs(self, sha, event="push", ref="refs/heads/main", ask=None):
        """What the job gets: (dup, site)."""
        self.output.write_text("", encoding="utf-8")
        env = {"GITHUB_SHA": sha, "GITHUB_EVENT_NAME": event, "GITHUB_REF": ref, "GITHUB_REPOSITORY": "x/y", "GITHUB_OUTPUT": str(self.output)}
        here = os.getcwd()
        os.chdir(self.repo)
        try:
            with mock.patch.dict(os.environ, env), mock.patch.object(before, "ask", ask or self.answer), contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(0, before.main())
        finally:
            os.chdir(here)
        found = dict(line.split("=") for line in self.output.read_text(encoding="utf-8").split())
        self.assertEqual({"dup", "site"}, set(found))
        return found["dup"], found["site"]

    def test_the_same_commit(self):
        self.run_of(self.batch)
        self.assertEqual(("true", "false"), self.outputs(self.batch))

    def test_the_same_commit_among_many_runs(self):
        """GitHub shows 100 runs at a time; one of exactly this commit is found behind them."""
        self.run_of(self.batch)
        for _ in range(100):
            self.run_of(self.tip, head_branch="join-7")
        self.assertEqual(("true", "false"), self.outputs(self.batch))

    def test_nothing_is_known(self):
        self.assertEqual(("false", "false"), self.outputs(self.batch))

    def test_only_the_website_differs(self):
        self.run_of(self.batch)
        new = self.commit({"website/a.md": "new\n", "website/src/data/fixes.json": "{}\n", "website/\u00e4.md": "x\n"})
        self.assertEqual(("true", "true"), self.outputs(new))

    def test_put_on_top_of_a_website_commit(self):
        """As it really happens: main got a commit of the website, the batch was put on top of it."""
        self.run_of(self.batch)
        self.git("checkout", "-q", "--detach", self.tip)
        self.commit({"website/a.md": "meanwhile\n"})
        self.git("cherry-pick", self.batch)
        self.assertEqual(("true", "true"), self.outputs(self.git("rev-parse", "HEAD")))

    def test_one_other_file_and_everything_runs(self):
        self.run_of(self.batch)
        for name in ("docs/a.md", "README.md", "src/a.cpp", "data/rules/a.rules", "scripts/ci/x.py", ".github/workflows/ci.yml", "tests/x.cpp",
                     "websites/a.md", "docs/website/a.md", "\u00e4.md"):
            with self.subTest(name):
                self.git("checkout", "-q", "--detach", self.batch)
                new = self.commit({"website/a.md": "new\n", name: "changed\n"})
                self.assertEqual(("false", "false"), self.outputs(new))

    def test_a_file_that_moved_to_the_website(self):
        """git would show it under its new name only."""
        self.run_of(self.batch)
        new = self.commit({"website/a.cpp": "a\n" * 30}, remove=["src/a.cpp"])
        self.assertEqual("website/a.cpp", self.git("diff", "--name-only", "-M", self.batch, new))
        self.assertEqual(("false", "false"), self.outputs(new))

    def test_runs_that_do_not_count(self):
        site = self.commit({"website/a.md": "new\n"})
        for name, more in (("red job", {"bad": {"tests": "failure"}}), ("skipped job", {"bad": {"tests": "skipped"}}),
                           ("cancelled job", {"bad": {"tests": "cancelled"}}), ("job without a result", {"bad": {"tests": None}}),
                           ("no jobs", {"jobs": ()}), ("more jobs than were shown", {"total": 101}), ("red run", {"conclusion": "failure"}),
                           ("a push", {"event": "push"}), ("another branch", {"head_branch": "join-7"}), ("no branch", {"head_branch": None})):
            for sha in (self.batch, site):
                with self.subTest(name, same=sha == self.batch):
                    self.runs.clear()
                    self.run_of(self.batch, **more)
                    self.assertEqual(("false", "false"), self.outputs(sha))

    def test_a_run_that_does_not_count_hides_no_other(self):
        good = self.run_of(self.batch)
        self.run_of(self.batch, bad={"tests": "failure"})
        new = self.commit({"website/a.md": "new\n"})
        with mock.patch.object(before, "ask", self.answer):
            self.assertEqual((good, self.batch), before.tested(new, str(self.repo)))

    def test_only_a_push_to_main_asks(self):
        self.run_of(self.batch)
        self.assertEqual(("false", "false"), self.outputs(self.batch, event="workflow_dispatch"))
        self.assertEqual(("false", "false"), self.outputs(self.batch, ref="refs/heads/int-batch7"))

    def test_every_doubt_runs_everything(self):
        self.run_of("0" * 40)  # a commit that nobody has any more
        self.run_of("--output=x")
        new = self.commit({"website/a.md": "new\n"})
        self.assertEqual(("false", "false"), self.outputs(new))

        def no_answer(path):
            raise subprocess.CalledProcessError(1, "gh")
        self.assertEqual(("false", "false"), self.outputs(new, ask=no_answer))
        self.assertEqual(("false", "false"), self.outputs(new, ask=lambda path: {"message": "rate limit"}))

    def test_an_error_of_git_is_no_empty_difference(self):
        self.assertTrue(before.only_website(self.batch, self.batch, str(self.repo)))
        self.assertFalse(before.only_website(self.batch, "0" * 40, str(self.repo)))
        self.assertFalse(before.only_website(self.batch, self.batch, str(self.repo.parent)))


class Workflow(unittest.TestCase):
    """What ci.yml does with the answer."""

    def job(self, name):
        parts = re.split(r"^  ([\w-]+):[ ]*\n", (ROOT / ".github/workflows/ci.yml").read_text(encoding="utf-8").partition("\njobs:\n")[2], flags=re.M)
        return dict(zip(parts[1::2], parts[2::2]))[name]

    def test_the_checks_that_read_the_website_always_run(self):
        self.assertIn("run: python3 -I scripts/ci/tested_before.py ||", self.job("changes"))
        self.assertIn("site: ${{ steps.dup.outputs.site }}\n", self.job("changes"))
        self.assertIn("if: needs.changes.outputs.code == 'true' || needs.changes.outputs.site == 'true'\n", self.job("tests"))
        self.assertNotRegex(self.job("guard"), r"(?m)^    (if|needs):")
        for check in ("check_website_numbers.py", "check_fix_register.py", "check_balance.py", "unittest discover scripts/ci"):
            self.assertIn(check, self.job("tests"))

    # website as a part of a path or as a whole name: website/x, "../website", ${ROOT}/website)
    PATH = re.compile(r"""website[/\\]|[/\\"']website["')]""")

    def test_the_pattern_finds_every_way_to_write_it(self):
        for text in ("website/a.md", "'website'", '"../website"', '"/website"', "${CMAKE_SOURCE_DIR}/website)", 'root / "website" / "x"', r"..\website\a"):
            self.assertRegex(text, self.PATH)
        for text in ("what the website says", "// The page of the website (#1)", "a website."):
            self.assertNotRegex(text, self.PATH)

    def test_builds_and_tests_of_the_game_read_nothing_of_the_website(self):
        """The rule of #2507 stands on this: a file there that the build or a test of the game reads ends it."""
        files = [ROOT / x for x in ("CMakeLists.txt", "CMakePresets.json", "vcpkg.json", "build.sh", "build.ps1")]
        kinds = (".cpp", ".hpp", ".h", ".c", ".inc", ".cmake", ".in", ".txt", ".json", ".py", ".lua", ".rules", ".sh", ".ps1")
        for folder in ("src", "tests", "cmake", "data", "original/tools"):
            files += [f for f in (ROOT / folder).rglob("*") if f.suffix in kinds]
        # The scripts that ctest starts. Of test_packaging.py it runs one class only, which builds nothing of the website.
        cmake = (ROOT / "tests/CMakeLists.txt").read_text(encoding="utf-8")
        started = set(re.findall(r"scripts/[\w/]+\.py", cmake)) | {f"scripts/ci/{x}" for x in re.findall(r"-p (test_\w+\.py)", cmake)}
        self.assertIn("test_packaging.py -k BuildScriptTest)", cmake)
        self.assertGreater(len(started), 4)
        files += [ROOT / x for x in started - {"scripts/ci/test_packaging.py"}]
        self.assertGreater(len(files), 1000)
        found = [f.relative_to(ROOT).as_posix() for f in files if f.is_file() and self.PATH.search(f.read_text(encoding="utf-8", errors="replace"))]
        self.assertEqual([], found, "a file of the build or of the game's tests names a file below website/: see scripts/ci/tested_before.py")


if __name__ == "__main__":
    unittest.main()
