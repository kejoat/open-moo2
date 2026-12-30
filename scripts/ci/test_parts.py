# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Proves that the parts of a test run ran every test once (docs/ci-runners.md, "Sanitizer tests in three parts", #2496).

On GitHub's machines the tests of linux-clang-sanitize run in several jobs side by side: part k of n takes every n-th test
(ctest -I k,,n). Each part writes down what it ran and the whole list of tests; a last job compares.

Run: python3 -I scripts/ci/test_parts.py record BUILD_DIR --ran RAN.xml --part 1 --of 3 --commit SHA --out part-1.json
         after the tests: the names in the result file of ctest (--output-junit), and all that this build has (ctest -N)
     python3 -I scripts/ci/test_parts.py compare FOLDER --of 3
         all part-*.json below FOLDER: every part there, all of one commit with one and the same list of tests, together that list
Exit code 0 = written, or every test ran once; 1 = not, with the reason.
"""
import argparse
import json
import logging
import subprocess
import sys
import xml.etree.ElementTree as ElementTree
from collections import Counter
from pathlib import Path

log = logging.getLogger("test_parts")
SHOWN = 20  # names of each kind of fault that are printed


class Wrong(Exception):
    """The reason is for the reader of the log."""


def ran_names(result: Path) -> list[str]:
    """The names of the tests in the result file that ctest wrote at its end."""
    if not result.is_file():
        raise Wrong(f"{result} is not there: ctest did not run to its end")
    try:
        return [case.attrib["name"] for case in ElementTree.parse(result).getroot().iter("testcase")]
    except (ElementTree.ParseError, KeyError) as e:
        raise Wrong(f"{result} cannot be read: {e!r}") from e


def all_names(build: Path) -> list[str]:
    """The names of all tests of this build, in the order of their numbers; no test is started."""
    # JSON, not `ctest -N`: that one is made for people, and a name may hold anything.
    command = ["ctest", "--test-dir", str(build), "--show-only=json-v1"]
    result = subprocess.run(command, capture_output=True, text=True, encoding="utf-8")
    if result.returncode:
        raise Wrong(f"{' '.join(command)}: exit code {result.returncode}: {result.stderr.strip()[:300]}")
    return [test["name"] for test in json.loads(result.stdout)["tests"]]


def faults(parts: list[dict], of: int) -> list[str]:
    """What is wrong with these lists; empty when every test ran exactly once."""
    numbers = sorted(part["part"] for part in parts)
    if numbers != list(range(1, of + 1)) or any(part["of"] != of for part in parts):
        return [f"parts 1 to {of} are needed, there are: {[(part['part'], part['of']) for part in parts]}"]
    found = []
    commits = {part["commit"] for part in parts}
    if len(commits) != 1 or not all(commits):
        found.append(f"the parts are not of one commit: {sorted(commits)}")
    whole = parts[0]["all"]
    for part in parts:
        if not part["ran"]:
            found.append(f"part {part['part']} ran no test")
        if not part["all"]:
            found.append(f"part {part['part']} has an empty list of all tests")
        if part["all"] != whole:  # the order, too: the parts are chosen by number
            found.append(f"part {part['part']} has another list of all tests ({len(part['all'])}) than part {parts[0]['part']} ({len(whole)})")
    wanted, ran = Counter(whole), Counter(name for part in parts for name in part["ran"])
    for what, names in (("ran in no part", wanted - ran), ("ran too often, or is not in the list of all tests", ran - wanted)):
        found += [f"{what}: {name}" for name in sorted(names)[:SHOWN]]
        if len(names) > SHOWN:
            found.append(f"{what}: {len(names) - SHOWN} more")
    return found


def record(a: argparse.Namespace) -> None:
    part = {"part": a.part, "of": a.of, "commit": a.commit, "all": all_names(a.build), "ran": ran_names(a.ran)}
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps(part, indent=1), encoding="utf-8")
    log.info("test_parts: part %d of %d ran %d of %d tests", a.part, a.of, len(part["ran"]), len(part["all"]))


def compare(a: argparse.Namespace) -> None:
    parts = [json.loads(file.read_text(encoding="utf-8")) for file in sorted(a.folder.rglob("part-*.json"))]
    for part in parts:
        log.info("test_parts: part %d of %d ran %d of %d tests", part["part"], part["of"], len(part["ran"]), len(part["all"]))
    found = faults(parts, a.of)
    if found:
        raise Wrong("not every test ran once\n  " + "\n  ".join(found))
    log.info("test_parts: all %d tests ran, each in one part", len(parts[0]["all"]))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--verbose", action="store_true")
    commands = ap.add_subparsers(dest="command", required=True)
    one = commands.add_parser("record", help="write down what this part ran")
    one.add_argument("build", type=Path)
    one.add_argument("--ran", type=Path, required=True)
    one.add_argument("--part", type=int, required=True)
    one.add_argument("--of", type=int, required=True)
    one.add_argument("--commit", required=True)
    one.add_argument("--out", type=Path, required=True)
    one.set_defaults(call=record)
    last = commands.add_parser("compare", help="compare all parts with the whole list")
    last.add_argument("folder", type=Path)
    last.add_argument("--of", type=int, required=True)
    last.set_defaults(call=compare)
    a = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format="%(message)s")
    try:
        a.call(a)
    except Wrong as e:
        log.error("test_parts: %s", e)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
