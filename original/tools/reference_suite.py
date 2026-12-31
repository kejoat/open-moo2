#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Runs the tests that compare the remake with the original (issue #230) with all reference cases.

About 60 C++ tests skip themselves unless environment variables point to the player's data and to reference cases
made from the original (saves, DOSBox captures, results of the original's own routines). No CI machine has them, so
this command runs them on the owner's PC before every merge to `main`. It sets the variables from the table
`reference_suite.json` (variable -> folder or file under `local/refs`, or the installed game), runs the test program
headless and muted in a few processes side by side, and prints how many tests ran, passed, failed and skipped, with the
reason of every skip. A skip that is not on the table's short list of allowed skips counts as an error: a silent
skip is how a broken match with the original went unnoticed. So does a list of cases that got shorter (#1191):
`reference_cases.json` holds the number of cases of every reference, written by `--write-counts`, never by hand.
Runs with "alone" in the table measure real time: they start one after the other when all others are done. One that is
red all the same (somebody else keeps the PC busy) runs once more, and the report names what came out both times.
Runs with "if_installed" need game data that not every place has (#2849): without them the report says "skipped" and
why; with them it says how many tests ran, and the run is red when none did.

Examples:
    py -3 -I original/tools/reference_suite.py --build-dir local/build/windows-debug
    py -3 -I original/tools/reference_suite.py --build-dir local/build/linux-gcc-debug --only battles
    py -3 -I original/tools/reference_suite.py --build-dir local/build/windows-debug --json > suite.json
    py -3 -I original/tools/reference_suite.py --list          (the table: runs, variables, exclusions)
    py -3 -I original/tools/reference_suite.py --write-counts  (after new cases: notes how many there are now)
    py -3 -I original/tools/reference_suite.py --write-counts --fewer    (cases were taken away on purpose)
    py -3 -I C:/Repository/game-moo2/local/tmp/heavy.py -- py -3 -I original/tools/reference_suite.py --build-dir ...

Exit codes: 0 all ran and passed, nothing unexpected skipped; 1 a test failed or crashed, or a test skipped that is
not allowed; 2 setup error (no test program, a reference missing, bad table or arguments).
The reference cases are made once by the tools named in `local/refs/README.md` and are never changed by this command.
Everything it writes goes to a temporary folder that is removed at the end (`--keep` keeps it).
"""
from __future__ import annotations

import argparse
import concurrent.futures
import json
import logging
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field
from pathlib import Path

log = logging.getLogger("reference_suite")

REPO = Path(__file__).resolve().parents[2]


def main_checkout() -> Path:
    """The folder that holds local/refs and original/install: this checkout, or the main one when run in a worktree."""
    given = os.getenv("MOO2_REPO_ROOT")
    for c in ([Path(given)] if given else []) + [REPO, *REPO.parents]:
        if (c / "local" / "refs").is_dir() or (c / "original" / "install").is_dir():
            return c
    return REPO


MAIN = main_checkout()
TABLE = Path(__file__).with_name("reference_suite.json")
COUNTS = Path(__file__).with_name("reference_cases.json")
DEFAULT_JOBS = 4
MAX_JOBS = 32
MOST_FINDS = 500  # so many red checks of one test are kept in one run; the number of the others is told
NO_XML = re.compile("[\x00-\x08\x0b\x0c\x0e-\x1f\ud800-\udfff\ufffe\uffff]")
ONLY_FIRST = "only the first red check of this test is known, there may be more"
CUT_OFF = "the list of the red checks ends in the middle, there may be more"
EXIT_OK, EXIT_FAIL, EXIT_SETUP = 0, 1, 2


class SetupError(Exception):
    """A problem with the arguments, the table or the references; the message names the path or value involved."""


@dataclass
class TestResult:
    """Outcome of one test case of one run."""
    name: str
    status: str  # passed | failed | skipped
    detail: str = ""  # failure text or skip reason
    run: str = ""
    seconds: float = 0.0
    finds: list[str] = field(default_factory=list)  # every failed check, one line each (detail holds only the first)
    said: str = ""  # the last of what the test itself printed (its measured numbers)


@dataclass
class RunResult:
    """Outcome of one run of the test program: exit code, time and its test cases."""
    run_id: str
    exit_code: int = 0
    seconds: float = 0.0
    assertions: int = 0
    tests: list[TestResult] = field(default_factory=list)
    problem: str = ""  # the whole run failed: crash, nothing matched, no report
    first_try: RunResult | None = None  # of a run with "alone" that was red at first: that result, this one is the second
    finds: list[str] = field(default_factory=list)  # red checks of a run that has no result of its tests
    counted: bool = False  # a run with "if_installed": the report says how many of its tests ran
    absent: str = ""  # such a run on a place without its data: why it did not start

    def ran(self) -> int:
        return sum(1 for t in self.tests if t.status != "skipped")


def load_table(path: Path = TABLE) -> dict:
    """Reads and checks the table of runs (JSON); SetupError when it cannot be used."""
    try:
        table = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise SetupError(f"cannot read the table {path}: {exc}") from exc
    for key in ("runs", "excluded", "allowed_skips"):
        if key not in table:
            raise SetupError(f"{path}: the key '{key}' is missing")
    ids = [r.get("id") for r in table["runs"]]
    if len(ids) != len(set(ids)) or None in ids:
        raise SetupError(f"{path}: run ids must be present and unique: {ids}")
    return table


def table_variables(table: dict) -> set[str]:
    """Every environment variable the table sets or deliberately leaves out."""
    names = set(table["excluded"])
    for run in table["runs"]:
        names.update(run.get("env", {}))
    return names


def resolve_value(spec: str, refs: Path, game: Path, scratch: Path, run_id: str) -> tuple[str, list[Path]]:
    """Turns a table value into the string for the variable and the paths that must exist.

    Kinds: game (the installed game), install:NAME (another install next to it), edition:NAME (an untouched
    snapshot in original/editions), refs:PATH (under local/refs),
    tmp:NAME (a fresh output folder), lit:TEXT; several parts joined by ';' give a ';' list."""
    values, must_exist = [], []
    for part in spec.split(";"):
        kind, _, rest = part.partition(":")
        if kind == "game":
            values.append(str(game))
            must_exist.append(game)
        elif kind == "install":
            path = game.parent / rest
            values.append(str(path))
            must_exist.append(path)
        elif kind == "edition":  # an untouched edition snapshot under original/editions
            path = game.parent.parent / "editions" / rest
            values.append(str(path))
            must_exist.append(path)
        elif kind == "refs":
            path = refs / rest
            values.append(str(path))
            must_exist.append(path)
        elif kind == "tmp":  # an output folder the test writes to
            path = scratch / run_id / rest
            path.mkdir(parents=True, exist_ok=True)
            values.append(str(path))
        elif kind == "lit":
            values.append(rest)
        else:
            raise SetupError(f"table value '{part}': unknown kind '{kind}' (use game, install:NAME, edition:NAME, refs:PATH, tmp:NAME or lit:TEXT)")
    return ";".join(values), must_exist


def references_of(runs: list[dict]) -> dict[str, list[str]]:
    """Every reference under local/refs the runs use, with the ids of those runs."""
    found: dict[str, list[str]] = {}
    for run in runs:
        recorded = run.get("recorded")
        for spec in [*run.get("env", {}).values(), *([recorded["series"]] if recorded else [])]:
            for part in spec.split(";"):
                kind, _, rest = part.partition(":")
                if kind == "refs" and run["id"] not in found.setdefault(rest, []):
                    found[rest].append(run["id"])
    return found


def case_count(path: Path) -> int:
    """How much there is to compare: the lines of a list (no blank ones, no comments), the files of a folder (no notes, no
    lists that wait to be joined), the bytes of a .bin file; any other file is one case."""
    if path.is_dir():
        return sum(1 for f in path.rglob("*")
                   if f.is_file() and f.suffix.lower() not in (".txt", ".md") and not f.name.startswith("pending-"))
    if path.suffix.lower() == ".txt":
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        return sum(1 for ln in lines if ln.strip() and not ln.lstrip().startswith("#"))
    return path.stat().st_size if path.suffix.lower() == ".bin" else 1


def load_counts(path: Path = COUNTS) -> dict[str, int]:
    """The noted number of cases per reference."""
    try:
        counts = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise SetupError(f"cannot read the numbers of cases {path}: {exc} (write it with --write-counts)") from exc
    bad = [k for k, v in counts.items() if not isinstance(v, int) or v < 1]
    if bad:
        raise SetupError(f"{path}: not a number of cases: {bad}")
    return counts


def compare_counts(runs: list[dict], refs: Path, counts: dict[str, int]) -> tuple[dict[str, str], list[str]]:
    """Run id -> what is wrong with its references (fewer cases than noted, or no number); and those that have more."""
    wrong: dict[str, str] = {}
    more = []
    for ref, ids in references_of(runs).items():
        now, noted = case_count(refs / ref), counts.get(ref)
        if noted is None:
            text = f"no number of cases for {ref} (now {now}) in {COUNTS.name}: write it with --write-counts"
        elif now < noted:
            text = f"{ref} has {now} cases, {noted} are noted in {COUNTS.name}: {noted - now} are gone"
        else:
            more += [f"{ref}: {now} cases, noted {noted}"] if now > noted else []
            continue
        for run_id in ids:
            wrong[run_id] = f"{wrong[run_id]}; {text}" if run_id in wrong else text
    return wrong, more


def write_counts(runs: list[dict], refs: Path, fewer: bool, path: Path = COUNTS) -> list[str]:
    """Writes the number of cases of every reference of the table; the changes, one line each. Fewer than noted needs `fewer`."""
    old = load_counts(path) if path.exists() else {}
    new = {ref: case_count(refs / ref) for ref in sorted(references_of(runs))}
    lost = [f"{ref}: {old[ref]} -> {n}" for ref, n in new.items() if n < old.get(ref, 0)]
    if lost and not fewer:
        raise SetupError("fewer cases than noted, nothing written. Taken away on purpose? Then add --fewer:\n  " + "\n  ".join(lost))
    path.write_text(json.dumps(new, indent=1) + "\n", encoding="utf-8", newline="\n")
    return [f"{ref}: {old.get(ref, 0)} -> {new.get(ref, 0)}" for ref in sorted(old.keys() | new.keys()) if old.get(ref) != new.get(ref)]


def catch_filter(items: list[str]) -> str:
    """Catch2 test spec: items starting with '[' or '~' are tags, others are test names (escaped; a trailing * stays)."""
    parts = []
    for item in items:
        if item[:1] in "[~":
            parts.append(item)
            continue
        star = item.endswith("*")
        body = item[:-1] if star else item
        body = re.sub(r"([,\[\]\\])", r"\\\1", body)
        parts.append(f'"{body}{"*" if star else ""}"')
    return ",".join(parts)


def find_test_program(build_dir: Path) -> Path:
    """The test program in a build folder (or the given file itself)."""
    for rel in ("tests/openmoo2_tests.exe", "tests/openmoo2_tests", "openmoo2_tests.exe", "openmoo2_tests"):
        candidate = build_dir / rel
        if candidate.is_file():
            return candidate
    if build_dir.is_file():
        return build_dir
    raise SetupError(f"no test program 'openmoo2_tests' under {build_dir} (build it first; the build folder is a parameter)")


def parse_junit(path: Path, run_id: str) -> tuple[list[TestResult], int]:
    """Test cases and assertion count from Catch2's JUnit report."""
    root = ET.parse(path).getroot()
    assertions = sum(int(s.get("tests", "0")) for s in root.iter("testsuite"))
    out = []
    for case in root.iter("testcase"):
        name = case.get("name", "?")
        seconds = float(case.get("time", "0") or 0)
        failure = case.find("failure")
        if failure is None:
            failure = case.find("error")
        skipped = case.find("skipped")
        if failure is not None:
            text = (failure.text or failure.get("message") or "").strip()
            out.append(TestResult(name, "failed", text[:1200], run_id, seconds))
        elif skipped is not None:
            lines = [ln.strip() for ln in (skipped.text or "").strip().splitlines()]
            lines = [ln for ln in lines if ln and ln != "SKIPPED" and not ln.startswith("at ")]
            out.append(TestResult(name, "skipped", " ".join(lines) or "(no reason given)", run_id, seconds))
        else:
            out.append(TestResult(name, "passed", "", run_id, seconds))
        out[-1].said = " | ".join((case.findtext("system-out") or "").strip().splitlines()[-5:])[:600]
    return out, assertions


def parse_finds(path: Path) -> tuple[dict[str, list[str]], bool]:
    """Every failed check of every test, one line each, from Catch2's own XML report, and whether that report is whole. The JUnit report
    names only one for each test case (#2492); a test that compares many cases would hide all the others. A line holds the notes of the
    check (its case) first. The checks of a section stand under the name that the JUnit report gives it: test/section/section.
    The file is written while the tests run and read piece by piece, so a program that ended in the middle still tells what it had found."""
    def one_line(text: str | None, most: int = 300) -> str:
        words = " ".join((text or "").split())
        return words if len(words) <= most else words[:most] + " ..."

    finds: dict[str, list[str]] = {}
    left_out: dict[str, int] = {}
    where: list[str] = []  # the test and its sections
    notes: list[str] = []
    inside = 0  # an exception may stand inside of a check

    def note(e: ET.Element) -> None:
        said = one_line(e.text)
        if e.tag == "Expression":
            said = f"{e.get('type')}( {one_line(e.findtext('Original'))} ) with {one_line(e.findtext('Expanded'))}"
            said += "".join(f", {x.tag}: {one_line(x.text)}" for x in e if x.tag not in ("Original", "Expanded"))
        place = f"{Path(e.get('filename', '?').replace(chr(92), '/')).name}({e.get('line', '?')})"
        mine = finds.setdefault("/".join(where), [])
        if len(mine) < MOST_FINDS:
            mine.append(" | ".join([*filter(None, notes), f"{e.tag if e.tag != 'Expression' else ''} {said} at {place}".strip()]))
        else:
            left_out["/".join(where)] = left_out.get("/".join(where), 0) + 1

    parser, whole = ET.XMLPullParser(("start", "end")), True
    try:
        with path.open(encoding="utf-8", errors="replace") as f:
            while piece := f.read(1 << 16):
                parser.feed(NO_XML.sub("?", piece))  # a check may show any sign, also one that XML does not allow
                for event, e in parser.read_events():
                    if e.tag in ("TestCase", "Section"):
                        notes.clear()
                        if event == "start":
                            where.append((e.get("name") or "?").strip())
                        else:
                            where.pop()
                            e.clear()
                    elif e.tag == "Expression" and event == "start":
                        inside = 1
                    elif event == "end" and e.tag in ("Info", "Warning"):
                        notes.append(one_line(e.text))
                        e.clear()
                    elif event == "end" and (e.tag == "Expression" or not inside and e.tag in ("Exception", "FatalErrorCondition", "Failure")):
                        if e.get("success") != "true":
                            note(e)
                        notes.clear()
                        inside = 0
                        e.clear()
        parser.close()
    except ET.ParseError:
        whole = False
    for name, more in left_out.items():
        finds[name].append(f"... and {more} more")
    return finds, whole


def add_finds(result: "RunResult", report: Path) -> None:
    """Gives every red test all its red checks. Without a result of the tests (a crash, the time limit) the run itself gets what was found until then."""
    if not result.problem and not any(t.status == "failed" for t in result.tests):
        return
    try:
        finds, whole = parse_finds(report)
    except OSError as exc:
        finds, whole = {}, False
        log.warning("run %s: the list of all red checks cannot be read: %s", result.run_id, exc)
    for t in result.tests:
        if t.status == "failed":
            t.finds = [*(finds.get(t.name) or [ONLY_FIRST]), *([] if whole else [CUT_OFF])]
    if not result.tests:
        result.finds = [f"{name}: {x}" for name, lines in finds.items() for x in lines]


def find_game_program(tests: Path) -> Path:
    """The game program of the same build as the test program: beside it, or in the build folder's src/app."""
    name = "openmoo2" + tests.suffix
    for candidate in (tests.with_name(name), tests.parent.parent / "src" / "app" / name):
        if candidate.is_file():
            return candidate
    raise SetupError(f"no game program '{name}' beside {tests} nor in src/app of its build folder")


def clean_environment() -> dict[str, str]:
    """The caller's environment without variables of the project: a stray one must not change a run."""
    return {k: v for k, v in os.environ.items() if not k.startswith(("MOO2_", "OPENMOO2_"))}


def run_recorded(run: dict, exe: Path, refs: Path, game: Path, scratch: Path, timeout: int) -> RunResult:
    """A run with "recorded": plays a recorded game of the original with the game program and one of the tools in
    turncmp ("tool": human_cmp.py or series_cmp.py, "series": where the game lies, "args": more arguments)."""
    recorded, result = run["recorded"], RunResult(run["id"])
    tool = Path(__file__).resolve().parent / "turncmp" / recorded["tool"]
    series = resolve_value(recorded["series"], refs, game, scratch, run["id"])[0]
    cmd = [sys.executable, "-I", str(tool), str(find_game_program(exe)), str(game), series, str(scratch / f"{run['id']}-out"),
           "--rules", str(REPO / "data" / "rules"), *recorded.get("args", [])]
    started = time.monotonic()
    try:
        proc = subprocess.run(cmd, env=clean_environment(), capture_output=True, text=True, timeout=run.get("timeout", timeout),
                              stdin=subprocess.DEVNULL)
    except subprocess.TimeoutExpired:
        result.problem, result.exit_code = f"timeout after {run.get('timeout', timeout)} s", -1
        return result
    result.seconds, result.exit_code = time.monotonic() - started, proc.returncode
    said = "\n".join((proc.stdout + proc.stderr).strip().splitlines()[-20:])
    status = "passed" if proc.returncode == 0 else "failed"
    result.tests = [TestResult(f"recorded game: {run['id']}", status, "" if proc.returncode == 0 else said, run["id"], result.seconds)]
    return result


def run_one(run: dict, exe: Path, refs: Path, game: Path, scratch: Path, timeout: int) -> RunResult:
    """Starts the test program for one run of the table, with its environment variables, and reads the report."""
    if "recorded" in run:
        return run_recorded(run, exe, refs, game, scratch, timeout)
    run_id = run["id"]
    result = RunResult(run_id)
    env = dict(os.environ)
    # headless and muted: no window, no sound
    env.update({"SDL_VIDEODRIVER": "offscreen", "SDL_AUDIODRIVER": "dummy", "OPENMOO2_MUTE": "1",
                "OPENMOO2_RULES_DIR": str(REPO / "data" / "rules")})  # the rule tables of the checkout being checked
    for var in [k for k in env if k.startswith(("MOO2_", "OPENMOO2_")) and k not in ("OPENMOO2_MUTE", "OPENMOO2_RULES_DIR")]:
        del env[var]  # a stray variable of the caller must not change a run
    for var, spec in run.get("env", {}).items():
        env[var] = resolve_value(spec, refs, game, scratch, run_id)[0]
    workdir = scratch / (run_id + "-cwd")  # own working folder: the crash tests write their scratch folders there
    workdir.mkdir(parents=True, exist_ok=True)
    report, every = scratch / f"{run_id}.xml", scratch / f"{run_id}-finds.xml"
    cmd = [str(exe), "-r", f"junit::out={report}", "-r", f"xml::out={every}"]
    spec = catch_filter(run["tests"])
    cmd.append(spec)
    timeout = run.get("timeout", timeout)  # a slow run of the table has its own
    log.debug("run %s: start, filter %s, variables %s", run_id, spec, ",".join(sorted(run.get("env", {}))) or "none")
    started = time.monotonic()
    try:
        proc = subprocess.run(cmd, env=env, cwd=str(workdir), capture_output=True, text=True, timeout=timeout,
                              stdin=subprocess.DEVNULL)
    except subprocess.TimeoutExpired as exc:
        # There is no report then; a test that tells its finds at once has written them to the standard error.
        said = exc.stderr.decode("utf-8", "replace") if isinstance(exc.stderr, bytes) else exc.stderr or ""
        said = " | ".join(said.strip().splitlines()[-20:])
        result.problem = f"timeout after {timeout} s" + (f"; said so far: {said}" if said else "")
        result.exit_code = -1
        add_finds(result, every)
        return result
    result.seconds = time.monotonic() - started
    result.exit_code = proc.returncode
    if report.is_file() and report.stat().st_size > 0:
        try:
            result.tests, result.assertions = parse_junit(report, run_id)
        except ET.ParseError as exc:
            result.problem = f"the report {report} is damaged: {exc}"
    log.debug("run %s: exit code %d, %d tests, %.1f s", run_id, result.exit_code, len(result.tests), result.seconds)
    tail = (proc.stdout + proc.stderr).strip().splitlines()[-6:]
    if not result.tests and not result.problem and run.get("optional"):
        log.warning("run %s: no test matched %s (optional: %s)", run_id, spec, run["optional"])
    elif not result.tests and not result.problem:
        result.problem = f"no test ran (exit code {proc.returncode}, filter {spec}): " + " | ".join(tail)
    elif proc.returncode not in (0,) and not any(t.status == "failed" for t in result.tests):
        result.problem = f"the program ended with exit code {proc.returncode} without a failed test: " + " | ".join(tail)
    add_finds(result, every)
    return result


def not_installed(run: dict, refs: Path, game: Path, scratch: Path) -> str:
    """Why a run with "if_installed" cannot start here: the installs that are missing, and the reason of the table; else ''."""
    if "if_installed" not in run:
        return ""
    paths = [resolve_value(part, refs, game, scratch, run["id"])[1][0] for spec in run["env"].values()
             for part in spec.split(";") if part.startswith("install:")]
    missing = [str(p) for p in paths if not p.is_dir()]
    return f"no game data in {', '.join(missing)} ({run['if_installed']})" if missing else ""


def count_ran(run: dict, result: RunResult) -> None:
    """A run with "if_installed" tells how many tests ran. None = red: the same tests pass in another run with other
    data, so nobody would notice."""
    result.counted = "if_installed" in run
    if result.counted and not result.problem and result.ran() == 0:
        why = result.tests[0].detail if result.tests else "nothing matched"
        result.problem = f"none of its {len(result.tests)} tests ran, the first says: {why}"


def is_red(result: RunResult) -> bool:
    return bool(result.problem) or any(t.status == "failed" for t in result.tests)


def run_alone(run: dict, exe: Path, refs: Path, game: Path, scratch: Path, timeout: int) -> RunResult:
    """A run that measures real time, while no other one of the suite works; red = once more, and that result counts."""
    first = run_one(run, exe, refs, game, scratch, timeout)
    if not is_red(first):
        return first
    second_scratch = scratch / "second"  # nothing of the first try lies in the way
    second_scratch.mkdir(exist_ok=True)
    second = run_one(run, exe, refs, game, second_scratch, timeout)
    second.first_try = first
    return second


def run_all(runs: list[dict], exe: Path, refs: Path, game: Path, scratch: Path, timeout: int, jobs: int) -> list[RunResult]:
    """All runs, `jobs` side by side, then those with "alone", one after the other. The results in the order of `runs`."""
    results: dict[str, RunResult] = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = {r["id"]: pool.submit(run_one, r, exe, refs, game, scratch, timeout) for r in runs if not r.get("alone")}
        for run_id, f in futures.items():
            results[run_id] = f.result()
    for r in runs:
        if r.get("alone"):
            results[r["id"]] = run_alone(r, exe, refs, game, scratch, timeout)
    return [results[r["id"]] for r in runs]


def both_tries(result: RunResult) -> dict | None:
    """What came out at the first and at the second try of a run that was red at first, for the tests that were red in
    one of them; None = it ran only once."""
    first = result.first_try
    if first is None:
        return None
    red = {t.name for r in (first, result) for t in r.tests if t.status == "failed"}

    def told(r: RunResult) -> list[str]:
        lines = [f"problem: {r.problem}"] if r.problem else []
        for t in r.tests:
            if t.name in red:
                what = " / ".join(ln.strip() for ln in t.detail.splitlines()[:6])[:400]
                lines.append(f"{t.status}: {t.name}" + "".join(f"; {x}" for x in (what, t.said) if x))
        return lines or ["passed"]
    return {"run": result.run_id, "first": told(first), "second": told(result)}


def allowed_skip(name: str, table: dict) -> str | None:
    """The reason from the table if this test may be skipped, else None."""
    for entry in table["allowed_skips"]:
        if name.startswith(entry["test"]):
            return entry["reason"]
    return None


def combine(results: list[RunResult], table: dict) -> dict:
    """One status per test over all runs: failed if any run failed it, passed if some run passed it, else skipped."""
    per_test: dict[str, list[TestResult]] = {}
    for res in results:
        for t in res.tests:
            per_test.setdefault(t.name, []).append(t)
    failed, passed, skipped = [], [], []
    failed_runs: dict[str, list[str]] = {}
    finds: dict[str, dict[str, list[str]]] = {}  # test -> run -> its red checks: the same test in German data is red for other cases
    for name, entries in per_test.items():
        fails = [e for e in entries if e.status == "failed"]
        if fails:
            failed.append(fails[0])
            failed_runs[name] = [e.run for e in fails]
            finds[name] = {e.run: e.finds for e in fails if e.finds}
        elif any(e.status == "passed" for e in entries):
            passed.append(next(e for e in entries if e.status == "passed"))
        else:
            skipped.append(entries[0])
    unexpected = [t for t in skipped if allowed_skip(t.name, table) is None]
    return {"failed": failed, "passed": passed, "skipped": skipped, "unexpected": unexpected,
            "failed_runs": failed_runs, "finds": finds}


def build_report(results: list[RunResult], combined: dict, table: dict, seconds: float) -> dict:
    """Totals over all runs as one dict (also the --json output)."""
    return {
        "ran": len(combined["passed"]) + len(combined["failed"]),
        "passed": len(combined["passed"]),
        "failed": len(combined["failed"]),
        "skipped": len(combined["skipped"]),
        "unexpected_skips": len(combined["unexpected"]),
        "assertions": sum(r.assertions for r in results),
        "seconds": round(seconds, 1),
        "runs": [{"id": r.run_id, "seconds": round(r.seconds, 1), "tests": len(r.tests), "problem": r.problem,
                  **({"ran": r.ran()} if r.counted else {}), **({"absent": r.absent} if r.absent else {})}
                 for r in results],
        "failures": [{"test": t.name, "run": t.run, "runs": combined["failed_runs"][t.name], "detail": t.detail,
                      "finds": combined["finds"][t.name]} for t in combined["failed"]],
        "skips": [{"test": t.name, "reason": t.detail, "allowed": allowed_skip(t.name, table)} for t in combined["skipped"]],
        "problems": [{"run": r.run_id, "problem": r.problem, "finds": r.finds} for r in results if r.problem],
        "repeats": [tries for r in results if (tries := both_tries(r))],
    }


def print_report(rep: dict, out=None) -> None:
    """Prints the summary: totals, failures and the skips that are not allowed."""
    stream = out or sys.stdout

    def emit(text: str) -> None:
        print(text, file=stream)

    emit(f"reference suite: ran {rep['ran']}, passed {rep['passed']}, failed {rep['failed']}, skipped {rep['skipped']} "
          f"({rep['assertions']} assertions, {rep['seconds']} s)")
    for run in rep["runs"]:
        if run.get("absent"):
            emit(f"  run {run['id']}: skipped, {run['absent']}")
            continue
        emit(f"  run {run['id']}: {run['tests']} tests, {run['seconds']} s" + (f", {run['ran']} of them ran" if "ran" in run else ""))
    for p in rep["problems"]:
        emit(f"PROBLEM in run {p['run']}: {p['problem']}")
        for line in p["finds"]:
            emit(f"      red before that: {line}")
    for f in rep["failures"]:
        first = " / ".join(ln.strip() for ln in f["detail"].splitlines()[:6])
        emit(f"FAILED [{', '.join(f['runs'])}] {f['test']}\n    {first[:600]}")
        every = [f"{run}: {find}" for run, finds in f["finds"].items() for find in finds]
        if len(every) > 1 or ONLY_FIRST in "".join(every):
            emit("    every red check of this test:")
            for line in every:
                emit(f"      {line}")
    for r in rep["repeats"]:
        emit(f"RAN TWICE, alone: {r['run']} (red at first; the second try counts)")
        for words, lines in (("first", r["first"]), ("second", r["second"])):
            for line in lines:
                emit(f"    {words} try: {line}")
    for s in rep["skips"]:
        tag = f"allowed: {s['allowed']}" if s["allowed"] else "NOT ALLOWED"
        emit(f"SKIPPED ({tag}) {s['test']}\n    reason: {s['reason']}")
    verdict = "OK" if not (rep["failed"] or rep["unexpected_skips"] or rep["problems"]) else "NOT OK"
    emit(f"result: {verdict}")


def check_references(runs: list[dict], refs: Path, game: Path, scratch: Path) -> None:
    """Stops before any run when a reference file or folder named in the table is missing."""
    missing = []
    for run in runs:
        recorded = {"recorded": run["recorded"]["series"]} if "recorded" in run else {}
        for var, spec in {**run.get("env", {}), **recorded}.items():
            _, paths = resolve_value(spec, refs, game, scratch, run["id"])
            missing += [f"{var} ({run['id']}): {p}" for p in paths if not p.exists()]
    if missing:
        raise SetupError("reference missing (see local/refs/README.md for how to make it again):\n  " + "\n  ".join(missing))


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build-dir", type=Path, help="build folder of the tests (the program is tests/openmoo2_tests[.exe] in it)")
    ap.add_argument("--refs", type=Path, default=MAIN / "local" / "refs", help="reference folder (default local/refs)")
    ap.add_argument("--game", type=Path, default=MAIN / "original" / "install" / "1.31-en", help="installed game data")
    ap.add_argument("--only", help="only the runs whose id contains this text")
    ap.add_argument("--slow", action="store_true", help="also the runs marked as slow in the table (once a day, not before every merge)")
    ap.add_argument("--slow-only", action="store_true", help="only the runs marked as slow, every one of them: the second part of the daily run")
    ap.add_argument("--jobs", type=int, default=DEFAULT_JOBS, help=f"processes side by side (1 to {MAX_JOBS}, default {DEFAULT_JOBS})")
    ap.add_argument("--timeout", type=int, default=1500, help="seconds per run before it counts as hung (default 1500)")
    ap.add_argument("--json", action="store_true", help="print the report as JSON on stdout (the text goes to stderr)")
    ap.add_argument("--list", action="store_true", help="print the table (runs, variables, exclusions) and exit")
    ap.add_argument("--keep", action="store_true", help="keep the temporary folder with the reports")
    ap.add_argument("--write-counts", action="store_true", help=f"write the number of cases of every reference into {COUNTS.name} and exit")
    ap.add_argument("--fewer", action="store_true", help="with --write-counts: also numbers smaller than the noted ones")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args(argv)
    for stream in (sys.stdout, sys.stderr):  # a name in another script must not end the report in the middle
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="backslashreplace")
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    try:
        table = load_table()
        if args.list:
            for run in table["runs"]:
                what = f"recorded game {run['recorded']}" if "recorded" in run else f"tests {run['tests']}"
                print(f"{run['id']}{' (slow)' if run.get('slow') else ''}{' (alone)' if run.get('alone') else ''}: {what}; {run.get('why', '')}")
                for var, spec in run.get("env", {}).items():
                    print(f"    {var} = {spec}")
            for var, why in sorted(table["excluded"].items()):
                print(f"excluded {var}: {why}")
            for a in table["allowed_skips"]:
                print(f"allowed skip '{a['test']}': {a['reason']}")
            return EXIT_OK
        if args.write_counts:
            with tempfile.TemporaryDirectory() as empty:
                where = args.refs.resolve(), args.game.resolve(), Path(empty)
                check_references([r for r in table["runs"] if not not_installed(r, *where)], *where)
            changes = write_counts(table["runs"], args.refs.resolve(), args.fewer)
            print("\n".join(changes) or "every number stands already")
            return EXIT_OK
        if args.build_dir is None:
            raise SetupError("--build-dir is required (e.g. --build-dir local/build/windows-debug)")
        if not 1 <= args.jobs <= MAX_JOBS:
            raise SetupError(f"--jobs {args.jobs}: use 1 to {MAX_JOBS}")
        exe = find_test_program(args.build_dir.resolve())
        refs, game = args.refs.resolve(), args.game.resolve()
        runs = [r for r in table["runs"] if not args.only or args.only in r["id"]]
        if not runs:
            raise SetupError(f"--only '{args.only}' matches no run id; --list shows them")
        slow = args.slow or args.slow_only
        left_out = [r["id"] for r in runs if r.get("slow") and not slow]
        runs = [r for r in runs if (slow or not r.get("slow")) and (r.get("slow") or not args.slow_only)]
        if left_out:
            print(f"slow runs left out (--slow takes them): {', '.join(left_out)}", file=sys.stderr)
        if not runs:
            raise SetupError("no slow run matches" if args.slow_only else "only slow runs match; give --slow")
        part = bool(args.only)  # tests of the other runs are not expected to have run
        temp = MAIN / "local" / "tmp"  # everything of the project stays in its folder
        temp.mkdir(parents=True, exist_ok=True)
        scratch = Path(tempfile.mkdtemp(prefix="refsuite-", dir=temp))
        try:
            absent = {r["id"]: why for r in runs if (why := not_installed(r, refs, game, scratch))}
            chosen, runs = runs, [r for r in runs if r["id"] not in absent]
            check_references(runs, refs, game, scratch)
            if any("recorded" in r for r in runs):
                find_game_program(exe)  # a build without it is told before anything runs
            wrong, more = compare_counts(runs, refs, load_counts())
            for line in more:
                log.warning("more cases than noted, note them with --write-counts: %s", line)
            started = time.monotonic()
            done = {r.run_id: r for r in run_all(runs, exe, refs, game, scratch, args.timeout, args.jobs)}
            for run in runs:
                count_ran(run, done[run["id"]])
            results = [done[r["id"]] if r["id"] in done else RunResult(r["id"], absent=absent[r["id"]]) for r in chosen]
            for r in results:  # after the run, so that the other cases are compared all the same
                r.problem = "; ".join(t for t in (wrong.get(r.run_id, ""), r.problem) if t)
            rep_table = table if not args.only else {**table, "allowed_skips": table["allowed_skips"]}
            combined = combine(results, rep_table)
            if part:
                combined["unexpected"] = []
            report = build_report(results, combined, table, time.monotonic() - started)
        finally:
            if args.keep:
                print(f"reports kept in {scratch}", file=sys.stderr)
            else:
                shutil.rmtree(scratch, ignore_errors=True)
    except SetupError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return EXIT_SETUP
    if args.json:
        print(json.dumps(report, indent=2))
        print_report(report, sys.stderr)
    else:
        print_report(report)
    bad = report["failed"] or report["problems"] or (report["unexpected_skips"] and not part)
    return EXIT_FAIL if bad else EXIT_OK


if __name__ == "__main__":
    sys.exit(main())
