# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI check against raw empire numbers in src/sim, src/save, src/app, src/ui and src/render (docs/design/more-empires.md, #434).

A game may later have 13 empires, then 8 is an empire and no longer the invaders. So the code asks
`layout_of(players)` (openmoo2/sim/empire_layout.hpp) and never compares an owner, a side or a kind of people with a
number from 7 to 15 or with a constant of such a value (`pop.empire == kNatives`), neither keeps such a number in a constant (`kControlSide = 11`) nor writes it into a record, nor cuts an empire's number with `& 7`. The check goes by the names of the variables. What the
program keeps per empire while it runs is a `PerEmpire<T>` or an `EmpireMask`, and a loop over it ends at the game's own
number: arrays of eight, loops of eight over an empire, constants with the number of empires and the layout of eight
empires by name are refused. Fields with an entry or a bit per empire (the lists in
openmoo2/sim/empire_fields.hpp) are read and written with `u8_of`, `mask` and so on, never at a plain offset: the
empires from 8 on have their entries elsewhere. The tables of the computer players have a row or an entry per empire;
only `AiRows` (openmoo2/sim/ai_rows.hpp) knows their length, so the row lengths of 8 empires are refused in the files
that use these tables. The bit of an empire is never cut to 8 bits. A line that means something else ends with
`// not an empire`. In src/ui and src/render an array of eight is no fault: there are eight colours of a letter, and the
eight colours of the player's data have tables of their own (ui/empire_look.hpp).
Run: python3 -I scripts/ci/check_empire_codes.py [--verbose]. Exit code 1 lists every line.
"""
import argparse
import logging
import re
import sys
from pathlib import Path

log = logging.getLogger("empire-codes")

FOLDERS = ("src/sim", "src/save", "src/app", "src/ui", "src/render")
DRAWING = ("src/ui", "src/render")  # folders whose arrays of eight are colours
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
    ("a side written into a record as a number",
     re.compile(rf"\.w(?:8|16)\([^;]*\b(?:\w+::)*\w*[oO]wner, {NUMBER}\)")),
    ("a side with a constant of its own", re.compile(
        rf"\bconstexpr [^;(]*\bk\w*(?:Side|Owner|Monster|Guardian|Invader|Antaran)s? = {NUMBER}")),
    ("an empire's number cut to three bits", re.compile(rf"\b(?:{NAMES}|{FIELDS}) & 7U?\b")),
)
# An empire, an owner or a side beside a constant, on either side; not a race: there are 13 of them in every game.
COMPARED = NAMES.replace("|race", "")
WITH_CONSTANT = re.compile(rf"(?:\b{COMPARED}|\b{FIELDS}\)?) {OPERATOR} (?:\w+::)*(k[A-Z]\w*)\b"
                           rf"|\b(k[A-Z]\w*) {OPERATOR} (?:\w+(?:\.|->))*{COMPARED}\b")
NUMBERED = re.compile(rf"\b(k[A-Z]\w*)(?: = |\{{){NUMBER}(?= ?[,;}}])")
CUT_BIT = re.compile(r"(?:1U? << (?![^;]*special_index)[^;]*& 0xFFU?\b"
                     r"|static_cast<std::uint8_t>\([^;]*1U? << \(?(?:owner|o|p|foe|empire)\b)")

EIGHT_PLACES = "an array with eight places"
# What lives only while the program runs. `k` is left out of the loops: it counts weapons, picks and bits as well.
RUN_TIME_RULES = (
    ("a loop over the empires with a fixed end",
     re.compile(r"\bfor \([^;]*; [^;]*\b(?:p|q|e|o|empire|player|owner|viewer) (?:<|<=) (?:7|8|12|13)U?\b")),
    (EIGHT_PLACES, re.compile(
        r"std::array<(?:bool|int|I|std::u?int(?:8|16|32|64)_t|std::string|std::vector<[^;]*>|SeatView|MapNotes), 8>")),
    ("a list with eight entries", re.compile(r"std::vector<[^;(]*> \w+\((?:7|8), ")),
    ("a mask of empires cut to 8 bits", re.compile(r"static_cast<std::uint8_t>\((?:sim::)?empire_mask\(")),
    ("the layout of eight empires by name", re.compile(r"\bkLayout8\b")),
)
COUNT = re.compile(r"\bconstexpr [^;]*?\b(k\w*(?:Empire|Player)\w*) = (?:7|8|12|13)\b")
# Numbers of empires with a reason: the original's record table and save, an empty battle, the new-game window.
COUNTS = {"kPlayerSlotCount", "kPlayerSlots", "kTailEmpires", "kTacticalPlayers", "kMaxPlayersChoice"}
# Files the run-time rules leave out: the named fields of a save and the others tell the
# original's places from the additional ones. Rule tables (`*_rules.hpp`) have rows of eight per government or size.
RUN_TIME_YET = re.compile(r"^(?:save\.hpp|ai_rows\.hpp|tactical_text\.cpp|\w+_rules\.hpp)$")
LOOP = re.compile(r"\bfor \(")

# The files that read or write the tables of the computer players, and what must not stand there: a product with the
# length of a row for 8 empires (8 entries of 1, 2 or 4 bytes, 8 x 10 turns, the records per star and per empire, a row
# per foe and turn) next to an empire's or a foe's entry.
TABLE_FILES = re.compile(r"^(?:ai(?:_\w+)?|leaders_ai|battles)\.(?:cpp|hpp)$")
ROW = r"(?:8|16|80|0x20|0x31|0x3A|0x50|0x140|0xA00|0x28800|0xA200|0x2D000)U?\b(?!\.)"
TABLE_INDEX = re.compile(rf"\* {ROW}[^;]*\+ [^;]*\b(?:{NAMES}|p_|q|e|me|other|victim|rival)\b")
TABLE_RULES = (
    ("a row of an AI table with a fixed length", TABLE_INDEX),
    ("a size of an AI table with a fixed length", re.compile(rf"\bassign\([^;]*\* {ROW}")),
)
ROWS_HEADER = "ai_rows.hpp"

FIELD_LISTS = "src/sim/include/openmoo2/sim/empire_fields.hpp"
CONSTANT = re.compile(r"\b([a-z]\w*) = (0x[0-9A-Fa-f]+|(?:\w+::)*[a-z]\w*)\b")
# A plain read or write of a table, `table.u8(record, offset`, and of a save record, `x.raw[offset`.
TABLE_ACCESS = re.compile(
    r"\b(\w+)\.[uiw](?:8|16|32)\((?:[^(),;]|\([^()]*\))+, ?([\w:]+)\b(?!\()", re.I)
# A short name for a table: `auto& sr = st().stars;`, `const RecordTable& T = s_.colony_tab;`.
ALIAS = re.compile(r"(?:auto|RecordTable)& (\w+) = [\w.()>-]*?\b(\w+);")
TABLE_KINDS = (("star", "star"), ("player", "player"), ("coloni", "colony"), ("colony_tab", "colony"))
RAW_ACCESS = re.compile(r"\b(\w+)\[(?:\w+::)*(k(Star|Player|Colony|Growth)\w*)\b")
# Another name for the bytes of a save record: `const auto& me = save.players[viewer].raw;` (#930).
RAW_ALIAS = re.compile(r"\b(\w+) = [^;=]*(?:\.|->)raw;")


def field_offsets(header: str) -> dict[str, set[int]]:
    """The offsets of the fields per empire of the star, player and colony records, from the lists in the header."""
    def numbers(name: str) -> set[int]:
        block = re.search(rf"\b{name}\{{([^;]*)\}};", header)
        if block is None:
            raise ValueError(f"{FIELD_LISTS}: no list {name}")
        return {int(x, 16) for x in re.findall(r"0x[0-9A-F]+", block.group(1))}
    array = re.search(r"kStarMaskArray = (0x[0-9A-F]+)", header)
    if array is None:
        raise ValueError(f"{FIELD_LISTS}: no kStarMaskArray")
    return {"star": numbers("kStarArrays") | numbers("kStarMasks") | {int(array.group(1), 16)},
            "player": numbers("kPlayerArrays") | numbers("kPlayerMasks"),
            "colony": numbers("kColonyArrays")}


def constants(text: str, known: dict[str, int]) -> dict[str, int]:
    """The offsets with a name in a source file (`kPlTreaty = 0x627`, `kFirst = dip::kContact`), with those known."""
    found = dict(known)
    for name, value in CONSTANT.findall(text):
        if value.startswith("0x"):
            found[name] = int(value, 16)
        elif value.split("::")[-1] in known:
            found[name] = known[value.split("::")[-1]]
    return found


def table_kind(name: str) -> str | None:
    """Which record a table of this name holds; None for ships, planets and so on."""
    return next((kind for part, kind in TABLE_KINDS if part in name.lower()), None)


def check_fields(text: str, fields: dict[str, set[int]], known: dict[str, int]) -> list[tuple[int, str, str]]:
    """(line number, what is wrong, the line) of every plain access to a field per empire."""
    names = constants(text, known)
    aliases: dict[str, set[str]] = {}
    for alias, table in ALIAS.findall(text):
        if kind := table_kind(table):
            aliases.setdefault(alias, set()).add(kind)
    lines = text.splitlines()
    code = "\n".join(line.split("//", 1)[0] for line in lines)
    found = []

    def test(kind: str, offset: str, at: int) -> None:
        value = int(offset, 16) if offset.startswith("0x") else names.get(offset.split("::")[-1], -1)
        number = code.count("\n", 0, at) + 1
        if value in fields[kind] and MARKER not in lines[number - 1]:
            found.append((number, f"a {kind}'s field per empire at a plain offset", lines[number - 1].strip()))

    for m in TABLE_ACCESS.finditer(code):
        own = table_kind(m.group(1))
        for kind in {own} if own else aliases.get(m.group(1), set()):
            test(kind, m.group(2), m.start(2))
    raw = {"raw"} | set(RAW_ALIAS.findall(code))
    for m in RAW_ACCESS.finditer(code):
        if m.group(1) in raw:
            test({"star": "star", "player": "player"}.get(m.group(3).lower(), "colony"), m.group(2), m.start(2))
    return found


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


def numbered(text: str) -> set[str]:
    """The constants with a value from 7 to 15."""
    return {name for line in text.splitlines() for name in NUMBERED.findall(line.split("//", 1)[0])}


def check_constants(text: str, known: set[str]) -> list[tuple[int, str, str]]:
    """(line number, what is wrong, the line) of every empire compared with a constant from 7 to 15."""
    names = known | numbered(text)
    found = []
    for number, line in enumerate(text.splitlines(), 1):
        code = line.split("//", 1)[0]
        if MARKER in line or LOOP.search(code):
            continue
        if any(names & set(match) for match in WITH_CONSTANT.findall(code)):
            found.append((number, "an owner or side compared with a constant for a number", line.strip()))
    return found


def check_bits(text: str) -> list[tuple[int, str, str]]:
    """(line number, what is wrong, the line) of every bit of an empire in a mask cut to 8 bits."""
    return [(number, "an empire's bit cut to 8 bits", line.strip()) for number, line in enumerate(text.splitlines(), 1)
            if CUT_BIT.search(line.split("//", 1)[0]) and MARKER not in line]


def check_run_time(text: str, arrays: bool = True) -> list[tuple[int, str, str]]:
    """(line number, what is wrong, the line) of every array (unless left out), loop and count of eight empires."""
    found = []
    for number, line in enumerate(text.splitlines(), 1):
        code = line.split("//", 1)[0]
        what = next((w for w, pattern in RUN_TIME_RULES if pattern.search(code) and (arrays or w != EIGHT_PLACES)), None)
        count = COUNT.search(code)
        if count and count.group(1) not in COUNTS:
            what = "a number of empires of its own"
        if what and MARKER not in line:
            found.append((number, what, line.strip()))
    return found


def check_tables(text: str) -> list[tuple[int, str, str]]:
    """(line number, what is wrong, the line) of every row length of 8 empires in a file with AI tables."""
    found = []
    for number, line in enumerate(text.splitlines(), 1):
        code = line.split("//", 1)[0]
        what = next((w for w, pattern in TABLE_RULES if pattern.search(code)), None)
        if what and MARKER not in line:
            found.append((number, what, line.strip()))
    return found


def check(root: Path) -> list[str]:
    """All findings below `root`, as readable lines."""
    problems = []
    fields = field_offsets((root / FIELD_LISTS).read_text(encoding="utf-8"))
    known: dict[str, int] = {}
    numbers: set[str] = set()
    for folder in FOLDERS:
        for path in sorted((root / folder).rglob("*.hpp")):
            header = path.read_text(encoding="utf-8")
            known.update(constants(header, {}))
            numbers |= numbered(header)
    for folder in FOLDERS:
        for path in sorted((root / folder).rglob("*")):
            if path.suffix in SOURCE_SUFFIXES and path.name not in ("empire_layout.hpp", "empire_fields.hpp"):
                text = path.read_text(encoding="utf-8")
                tables = TABLE_FILES.match(path.name) and path.name != ROWS_HEADER
                for number, what, line in check_text(text) + check_constants(text, numbers) + check_fields(
                        text, fields, known) + (
                        check_tables(text) if tables else []) + (
                        check_bits(text)) + (
                        [] if RUN_TIME_YET.match(path.name) else check_run_time(text, folder not in DRAWING)):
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
        log.error("empire codes: use layout_of(players) of openmoo2/sim/empire_layout.hpp, and u8_of(), mask() ... of "
                  "record_table.hpp for a field per empire, AiRows for a table of the computer players, PerEmpire and EmpireMask for the rest, or end the line "
                  "with '%s'", MARKER)
    log.info("empire codes: %s", f"FAILED ({len(problems)} lines)" if problems else "ok")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
