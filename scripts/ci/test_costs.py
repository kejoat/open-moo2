# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Renews tests/test_costs.cmake: the list of the long tests, which ctest then starts first (docs/ci-runners.md, "Long tests first").

ctest starts tests in the order of their numbers unless it knows what each one costs, and a fresh checkout knows nothing: the
long ones then start late, and at the end a few of them run while the other cores wait. The list gives them the property COST.

Run: python3 -I scripts/ci/test_costs.py --run NUMBER      times of the jobs on the owner's machines in that CI run (needs gh)
     python3 -I scripts/ci/test_costs.py LOG [LOG ...]      times from saved ctest output or job logs
A test gets the longest time seen for its name. Give the logs of whole test sets: the list is replaced, not added to.
Exit code 0 = written, 1 = a log or the run gave too few times (nothing is changed).
"""
import argparse
import hashlib
import logging
import re
import subprocess
import sys
from pathlib import Path

log = logging.getLogger("test_costs")

LIST = Path("tests/test_costs.cmake")
REPO = "kejoat/open-moo2"
JOBS = ("windows (windows-debug)", "linux (linux-clang-sanitize)")  # the two jobs on the owner's machines
# "  12/5177 Test   #16: a name ......   Passed   12.34 sec" (also "***Failed", "***Timeout", "***Skipped")
RESULT = re.compile(r"Test +#\d+: (.+?) \.+(?:\s{3}|\*\*\*)\S.*? +([\d.]+) sec\s*$")


def times(text: str) -> dict[str, float]:
    """Name of each test in this output and its seconds; a test run twice keeps the longer time."""
    found: dict[str, float] = {}
    for line in text.splitlines():
        match = RESULT.search(line)
        if match:
            name, seconds = match[1], float(match[2])
            found[name] = max(seconds, found.get(name, 0.0))
    return found


def render(seconds_of: dict[str, float], least: float, source: str) -> str:
    """The text of the list: longest first, one line for each test of at least `least` seconds."""
    lines = [
        "# SPDX-License-Identifier: AGPL-3.0-only",
        "# SPDX-FileCopyrightText: 2026 kejo.at",
        "# The long tests, so that ctest starts them first. Written by scripts/ci/test_costs.py, do not edit by hand.",
        "# One line: set(openmoo2_cost_<MD5 of the test's name> <seconds>)  # name. A line of a test that is gone does nothing.",
        f"# Times from: {source}",
    ]
    for name, seconds in sorted(seconds_of.items(), key=lambda item: (-item[1], item[0])):
        if seconds >= least:
            key = hashlib.md5(name.encode("utf-8"), usedforsecurity=False).hexdigest()
            lines.append(f"set(openmoo2_cost_{key} {round(seconds)})  # {name}")
    return "\n".join(lines) + "\n"


def gh(*args: str) -> str:
    """What `gh api` answers; a refused question ends the script with its message."""
    result = subprocess.run(["gh", "api", *args], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if result.returncode:
        raise SystemExit(f"test_costs: gh api {args[-1]}: exit code {result.returncode}: {result.stderr.strip()[:300]}")
    return result.stdout


def logs_of_run(run: int) -> list[tuple[str, str]]:
    """(job name, log) of the jobs of this CI run whose tests run on the owner's machines: three questions to GitHub."""
    jq = '.jobs[] | [.id, .name, .conclusion] | @tsv'
    jobs = [line.split("\t") for line in gh("--jq", jq, f"repos/{REPO}/actions/runs/{run}/jobs?per_page=50").splitlines()]
    wanted = [(name, job) for job, name, conclusion in jobs if name in JOBS and conclusion in ("success", "failure")]
    if len(wanted) != len(JOBS):
        raise SystemExit(f"test_costs: run {run} has {len(wanted)} finished jobs of {', '.join(JOBS)}")
    return [(name, gh("--allow-escape-sequences", f"repos/{REPO}/actions/jobs/{job}/logs")) for name, job in wanted]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("logs", nargs="*", type=Path, help="files with ctest output")
    ap.add_argument("--run", type=int, help="number of a CI run (ci.yml)")
    ap.add_argument("--least", type=float, default=30.0, help="seconds from which a test is listed (default 30)")
    ap.add_argument("--fewest", type=int, default=1000, help="results a log must have to count as a whole set (default 1000)")
    ap.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    ap.add_argument("--verbose", action="store_true")
    a = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format="%(message)s")
    if bool(a.logs) == bool(a.run):
        ap.error("give --run NUMBER or log files")
    inputs = logs_of_run(a.run) if a.run else [(p.name, p.read_text(encoding="utf-8", errors="replace")) for p in a.logs]
    longest: dict[str, float] = {}
    for label, text in inputs:
        found = times(text)
        log.debug("%s: %d results, %.0f s together", label, len(found), sum(found.values()))
        if len(found) < a.fewest:
            log.error("test_costs: %s has %d results, fewer than %d; nothing written", label, len(found), a.fewest)
            return 1
        for name, seconds in found.items():
            longest[name] = max(seconds, longest.get(name, 0.0))
    source = f"CI run {a.run}" if a.run else ", ".join(label for label, _ in inputs)
    text = render(longest, a.least, source)
    (a.root / LIST).write_text(text, encoding="utf-8", newline="\n")
    log.info("test_costs: %d tests of %.0f s and more in %s", text.count("\nset("), a.least, LIST.as_posix())
    return 0


if __name__ == "__main__":
    sys.exit(main())
