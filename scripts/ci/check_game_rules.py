# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI check: the program asks the rules of a game, never the raw tables (docs/design/rule-options.md, #1112).

`app::RulesOfGame` keeps the tables as they were read and gives them only with the switches of a game: `play_rules()`,
`new_game_rules()`. The compiler refuses the direct way. This check refuses the ways around it, which compile:
- the raw tables by name (`content::GameRules`, `load_game_rules`, their header) outside src/content,
- switches put into a copy of a table by hand (`apply_rule_fixes`), or options of a battle or a view made from a list of
  ids of one's own, outside src/sim,
- a default for the options of a view or a battle, so that a call can forget them, and options of a view that nobody
  chose (`{}`, `ViewOptions{}`, a variable without a value),
- a part of `play_rules(...)` kept without its pointer: a reference, a pointer, a span, a loop, an object that takes it.
  It points to something that is there, but to the rules of the moment it was taken, and nobody can see that.
Comments and texts do not count, and a statement may go over several lines. One that means it says why, on any of its
lines: `// raw rules: REASON`.
Run: python3 -I scripts/ci/check_game_rules.py [--verbose]. Exit code 1 lists every place.
"""
import argparse
import logging
import re
import sys
from pathlib import Path

log = logging.getLogger("game-rules")

SOURCE_SUFFIXES = {".cpp", ".hpp"}
MARKER = re.compile(r"// raw rules: \S")
OWNERS = {"src/app/src/rules_of_game.cpp", "src/app/include/openmoo2/app/rules_of_game.hpp"}
TABLES, SIM = "src/content/", "src/sim/"  # reads the tables; has the switches and the options
ACCESS = r"(?:play_rules|new_game_rules|rules_of_file)\s*\((?:[^()]|\([^()]*\))*\)"
PART = r"\s*->\s*\w+(?:\s*\.\s*\w+|\s*\[[^\]]*\])*"
KEPT = "a part of the rules kept without its pointer"
# What is wrong, the folders that may, the pattern. `\s` goes over the end of a line.
RULES = (
    ("the raw rule tables by name", (TABLES,),
     re.compile(r'\bGameRules\b|\bload_game_rules\s*\(|#include "openmoo2/content/rule_set\.hpp"')),
    ("switches put into a table by hand", (SIM,), re.compile(r"\bapply_rule_fixes\s*\(")),
    ("options of a battle or a view made from ids", (SIM,), re.compile(r"\b(?:tactical|view)_options_from\s*\(")),
    ("a default for the options of a view or a battle", (),
     re.compile(r"\b(?:View|Tactical)Options\b(?:\s*&)?(?:\s+\w+)?\s*=\s*(?:(?:\w+::)*\w+\s*)?\{\s*\}\s*[,)]")),
    ("options of a view that nobody chose", (SIM,), re.compile(r"\bViewOptions\s*\{|\bViewOptions\s+\w+\s*(?:;|\{)")),
    (KEPT, (), re.compile(rf"&\s*\w+\s*=\s*(?:\*\s*{ACCESS}|{ACCESS}{PART})\s*;")),
    (KEPT, (), re.compile(rf"=\s*&\s*{ACCESS}")),
    (KEPT, (), re.compile(rf"\bspan<[^;=]*>\s*\w+\s*=\s*{ACCESS}")),
    (KEPT, (), re.compile(rf"\bfor\s*\([^;()]*:\s*{ACCESS}")),
    (KEPT, (), re.compile(rf"(?:^|[;{{}}])\s*(?:const\s+)?(?:\w+::)*[A-Z]\w*\s+\w+\s*\((?:[^;{{}}]*[^\w;{{}}])?{ACCESS}")),
    (KEPT, (), re.compile(rf"&\s*(?:\w+::)*\w+\s*\([^;{{}}]*\)\s*(?:const\s*)?(?:noexcept\s*)?\{{[^{{}}]*\breturn\s+{ACCESS}")),
)
# Views that follow the game's options as their last argument.
VIEWS = re.compile(r"\b(?:to_(?:colonies_list|fleet_panel|fleets|leaders|planets_list)_view(?:_after)?|fleet_panel_of_ship"
                   r"|to_planet_facts|add_system_offers|galaxy_view)\s*\((?!\s*const )")
NOBODY_CHOSE = "a view without the options of the game"

# A comment, a text or a character; a raw text; everything else stays.
WORDS = re.compile(r'//[^\n]*|/\*.*?\*/|R"(\w*)\(.*?\)\1"|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)
NUMBER = re.compile(r"\b\d[\d']*\d\b")  # 1'000 holds no text


def blank(m: re.Match) -> str:
    """As long as before, with its line ends, and nothing in it."""
    return re.sub(r"[^\n]", " ", m.group())


def code_of(text: str) -> str:
    """The program text without comments and texts, every letter at its old place; the names of headers stay."""
    text = NUMBER.sub(lambda m: m.group().replace("'", "0"), text)
    return WORDS.sub(lambda m: m.group() if text[text.rfind("\n", 0, m.start()) + 1:m.start()].strip() == "#include"
                     else blank(m), text)


def last_argument(code: str, start: int) -> str:
    """The last argument of the call whose bracket opens at `start`; empty when it does not close."""
    depth, last = 0, start + 1
    for at in range(start, len(code)):
        c = code[at]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
            if depth == 0:
                return code[last:at].strip()
        elif c == "," and depth == 1:
            last = at + 1
    return ""


def check_text(name: str, text: str) -> list[tuple[int, str, str]]:
    """(line number, what is wrong, the line) of everything the check refuses in the file `name`."""
    if name in OWNERS:
        return []
    code, lines = code_of(text), text.splitlines()
    found: dict[int, str] = {}

    def note(at: int, end: int, what: str) -> None:
        """Unless one of the lines of the statement says that it means it: to its semicolon or the end of its line."""
        at += len(code[at:end]) - len(code[at:end].lstrip(" \n;{}"))
        first = code.count("\n", 0, at)
        stop = code.find(";", max(at, end - 1))
        last = max(first, code.count("\n", 0, stop if stop >= 0 else end))
        if not any(MARKER.search(line) for line in lines[first:last + 1]):
            found.setdefault(first + 1, what)

    asks = re.search(ACCESS, code)  # most files do not, and these patterns look at every statement
    for what, may, pattern in RULES:
        if not name.startswith(may or ("\n",)) and (asks or what != KEPT):
            for m in pattern.finditer(code):
                note(m.start(), m.end(), what)
    for m in VIEWS.finditer(code):
        if re.fullmatch(r"\{\s*\}", last_argument(code, m.end() - 1)):
            note(m.start(), m.end(), NOBODY_CHOSE)
    return [(number, what, lines[number - 1].strip()) for number, what in sorted(found.items())]


def check(root: Path) -> list[str]:
    """All findings below `root`/src, as readable lines."""
    problems = []
    for path in sorted((root / "src").rglob("*")):
        if path.suffix in SOURCE_SUFFIXES:
            name = path.relative_to(root).as_posix()
            problems += [f"{name}:{number}: {what}: {line}"
                         for number, what, line in check_text(name, path.read_text(encoding="utf-8"))]
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")
    problems = check(args.root)
    for p in problems:
        log.error("game rules: %s", p)
    if problems:
        log.error("game rules: take play_rules(session) or new_game_rules(session) of openmoo2/app/rules_of_game.hpp and "
                  "session_view_options(session), keep the pointer when a part is used again, or say on the line "
                  "'// raw rules: REASON'")
    log.info("game rules: %s", f"FAILED ({len(problems)} places)" if problems else "ok")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
