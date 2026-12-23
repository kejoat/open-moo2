# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI check against raw empire numbers in src/sim and src/save (docs/design/more-empires.md, #434).

A game may later have 13 empires, then 8 is an empire and no longer the invaders. So the code asks
`layout_of(players)` (openmoo2/sim/empire_layout.hpp) and never compares an owner, a side or a kind of people with a
number from 7 to 15, nor cuts an empire's number with `& 7`. The check goes by the names of the variables; loops are
left out (their arrays are step 6 of the plan). A line that means something else ends with `// not an empire`.
Run: python3 -I scripts/ci/check_empire_codes.py [--verbose]. Exit code 1 lists every line.
"""
import argparse
import logging
import re
import sys
from pathlib import Path

log = logging.getLogger("empire-codes")

FOLDERS = ("src/sim", "src/save")
SOURCE_SUFFIXES = {".cpp", ".hpp"}
MARKER = "// not an empire"
# Variables that hold an empire's number, an owner code, a side of a battle or a kind of people.
NAMES = (r"(?:\w*owner|\w*attacker|\w*defender|(?:attacker|defender)_player|side|foe|killer|builder|origin|empire"
         r"|player|viewer|race|emp|ctl|p|o)")
FIELDS = r"(?:(?:sf|qf)::(?:original_)?owner|kSh(?:ip)?Owner)\)"
NUMBER = r"(?:[7-9]|1[0-5]|0x0?[7-9A-Fa-f])U?\b"
OPERATOR = r"(?:==|!=|<=|>=|<|>)"
RULES = (
    ("an owner, side or kind compared with a number",
     re.compile(rf"(?:\b{NAMES}|\b{FIELDS})\)? {OPERATOR} {NUMBER}")),
    ("an owner or side set to a number", re.compile(rf"\b{NAMES} = {NUMBER}[;,)]")),
    ("the kind of a people word compared with a number",
     re.compile(rf"& (?:0xFU?|kPopRace)\) {OPERATOR} {NUMBER}")),
    ("an empire's number cut to three bits", re.compile(rf"\b(?:{NAMES}|{FIELDS}) & 7U?\b")),
)
LOOP = re.compile(r"\bfor \(")


def check_text(text: str) -> list[tuple[int, str, str]]:
    """(line number, what is wrong, the line) of every raw code in a source file."""
    found = []
    for number, line in enumerate(text.splitlines(), 1):
        code = line.split("//", 1)[0]
        if MARKER in line or LOOP.search(code):
            continue
        for what, pattern in RULES:
            if pattern.search(code):
                found.append((number, what, line.strip()))
                break
    return found


def check(root: Path) -> list[str]:
    """All findings below `root`, as readable lines."""
    problems = []
    for folder in FOLDERS:
        for path in sorted((root / folder).rglob("*")):
            if path.suffix in SOURCE_SUFFIXES and path.name != "empire_layout.hpp":
                for number, what, line in check_text(path.read_text(encoding="utf-8")):
                    problems.append(f"{path.relative_to(root).as_posix()}:{number}: {what}: {line}")
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")
    problems = check(args.root)
    for p in problems:
        log.error("empire codes: %s", p)
    if problems:
        log.error("empire codes: use layout_of(players) of openmoo2/sim/empire_layout.hpp, or end the line with '%s'",
                  MARKER)
    log.info("empire codes: %s", f"FAILED ({len(problems)} lines)" if problems else "ok")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
