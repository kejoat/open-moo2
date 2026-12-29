# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI check: every switch of the Rules window is asked for by a test (#2317).

A switch can stop working without any test turning red: its id is misspelt where the program asks, or the flag it sets
is read by nobody. Three things are looked at, with the implemented switches of src/sim/src/rule_options.cpp:
1. each is named by a test, not only by a test that handles ids as a list and not only by a test with game data
   (the server has none, such a test is skipped there),
2. each that src/app, src/ui or src/campaign asks by name is named by a test of app, ui or campaign,
3. each flag that src/sim/src/rule_fixes.cpp sets from a switch is read somewhere.
A switch that needs none stands in the list below with its reason; an entry that is no longer needed is a fault, too.
Of the flags it sees those written `x.y = on("...")`, not the ones chosen among several switches (distance,
black_hole_tie) or set through `one_by_one_on`.
It cannot see whether the test that names a switch really looks at what the switch does, and it takes flags by name:
two tables with a flag of one name count as read when one of them is.
Comments do not count. Run: python3 -I scripts/ci/check_switch_tests.py [--verbose]. Exit code 1 lists every fault.
"""
import argparse
import logging
import re
import sys
from pathlib import Path

log = logging.getLogger("switch-tests")

REGISTRY = "src/sim/src/rule_options.cpp"
FIXES = "src/sim/src/rule_fixes.cpp"
# Files that only keep ids in lists: naming one there neither asks the program nor looks at what it does.
PROGRAM_LISTS = {REGISTRY, "src/sim/src/rule_lines.cpp", "src/sim/src/remembered_rules.cpp",
                 "src/sim/src/running_rules.cpp", "src/core/src/config_old_texts.cpp"}
TEST_LISTS = {"tests/sim/rule_options_test.cpp", "tests/sim/remembered_rules_test.cpp",
              "tests/app/settings_store_test.cpp"}  # searches a settings file for ids
SCREEN_SOURCES = ("src/app/", "src/ui/", "src/campaign/")
SCREEN_TESTS = ("tests/app/", "tests/ui/", "tests/campaign/")

BY_STEP = "a step of a galaxy setting that tests/sim/galaxy_generator_test.cpp turns on by its number"
# Switches that no test names (rule 1), with the reason.
UNNAMED = {
    "fix.ui.modem_info_button_disabled": "the remake never had the fault, the switch changes nothing",
    "fix.ui.no_false_vesa_message": "the remake never had the fault, the switch changes nothing",
    "fix.ui.redraw_bounds_checks": "the remake never had the fault, the switch changes nothing",
    "fix.fleets.chain_bounds": "the remake never had the fault, the switch changes nothing",
    "fix.fleets.consumed_ship_revive": "the remake never had the fault, the switch changes nothing",
    "opt.galaxy.fewer_specials": BY_STEP,
    "opt.galaxy.harsher_climates": BY_STEP,
    "opt.galaxy.lots_of_planets": BY_STEP,
    "opt.galaxy.lots_of_specials": BY_STEP,
    "opt.galaxy.poorer_minerals": BY_STEP,
    "opt.galaxy.rare_planets": BY_STEP,
    "opt.galaxy.rare_specials": BY_STEP,
}
ONLY_DATA = "only a test with game data turns it on (#2343)"
# Switches the program asks at a screen or an order that no test of app, ui or campaign names (rule 2), with the reason.
UNASKED = {
    "fix.leaders.discovery_first": ONLY_DATA,
    "fix.ui.race_selection_custom_button": ONLY_DATA,
    "fix.ui.right_button_after_load": ONLY_DATA,
    "opt.research.keep_surplus": ONLY_DATA,
    "fix.combat.explosion_draws": "the list needed_switches() of game_list.cpp: several computers need it for the same game",
    "fix.combat.screen_independent_rules": "the list needed_switches() of game_list.cpp: several computers need it for the same game",
    "fix.design.refit_value": "the list needed_switches() of game_list.cpp: several computers need it for the same game",
    "fix.galaxy.generator_quirks": "the frozen list of campaign/src/checks.cpp (tests/campaign/options_test.cpp)",
    "fix.galaxy.home_planet_minimum": "the frozen list of campaign/src/checks.cpp",
    "fix.galaxy.lone_wormhole": "the frozen list of campaign/src/checks.cpp",
    "fix.galaxy.nebula_kind_repeat": "the frozen list of campaign/src/checks.cpp",
    "fix.galaxy.neighbour_promise": "the frozen list of campaign/src/checks.cpp",
    "fix.newgame.advanced_start_lists": "the frozen list of campaign/src/checks.cpp",
}

HOW = ("How to repair: docs/design/rule-options.md, 'A test asks for every switch'; the lists UNNAMED and UNASKED "
       "stand in scripts/ci/check_switch_tests.py.")
# A test case with the tag [data] needs the player's game files and is skipped on the server: from its head to the
# closing brace at the margin.
DATA_CASE = re.compile(r'^(TEST_CASE\((?:"(?:[^"\\\n]|\\.)*"|[^"{])*)\{.*?^\}', re.DOTALL | re.MULTILINE)
TOKEN = re.compile(r'"(?:[^"\\\n]|\\.)*"|\'(?:[^\'\\\n]|\\.)+\'|//[^\n]*|/\*.*?\*/', re.DOTALL)
ENTRY = re.compile(r'\{\s*"((?:fix|opt)\.[\w.-]+)",\s*[FO],\s*(?:true|false),\s*(true|false)')
ID = re.compile(r'(?<![\w.])(?:fix|opt)\.\w+\.[\w-]+')
SET_FLAG = re.compile(r'\b\w+(?:\.\w+)*?\.(\w+)\s*=\s*on\("((?:fix|opt)\.[\w.-]+)"\)')


def code(text: str) -> str:
    """The source without its comments."""
    return TOKEN.sub(lambda m: " " if m[0].startswith("/") else m[0], text)


def sources(root: Path, top: str) -> dict[str, str]:
    """Every C++ file below `top` as path from the root -> its code."""
    return {p.relative_to(root).as_posix(): code(p.read_text(encoding="utf-8"))
            for p in sorted((root / top).rglob("*")) if p.suffix in {".cpp", ".hpp"}}


def check(root: Path, unnamed: dict[str, str], unasked: dict[str, str]) -> list[str]:
    """Every fault as one sentence."""
    src, tests = sources(root, "src"), sources(root, "tests")
    implemented = [i for i, done in ENTRY.findall(src.get(REGISTRY, "")) if done == "true"]
    if not implemented:
        return [f"no switch found in {REGISTRY}"]
    tests = {path: DATA_CASE.sub(lambda m: " " if "[data]" in m[1] else m[0], text)
             for path, text in tests.items() if not path.endswith("_data_test.cpp")}
    named: set[str] = set()
    asked: set[str] = set()
    for path, text in tests.items():
        if path not in TEST_LISTS:
            ids = ID.findall(text)
            named.update(ids)
            if path.startswith(SCREEN_TESTS):
                asked.update(ids)
    places: dict[str, str] = {}
    for path, text in src.items():
        if path.startswith(SCREEN_SOURCES) and path not in PROGRAM_LISTS:
            for i in ID.findall(text):
                places.setdefault(i, path)
    faults = []
    for i in implemented:
        if i not in named and i not in unnamed:
            faults.append(f"{i}: no test names it (a test that turns it on, or an entry of UNNAMED with the reason)")
        elif i in places and i not in asked and i not in unasked and i not in unnamed:
            faults.append(f"{i}: {places[i]} asks for it, no test of app, ui or campaign does")
    for listed, where, done, name in ((unnamed, implemented, named, "UNNAMED"),
                                      (unasked, [i for i in implemented if i in places], asked, "UNASKED")):
        for i in listed:
            if i not in where:
                faults.append(f"{i}: stands in {name}, but is no switch this list is about")
            elif i in done:
                faults.append(f"{i}: stands in {name}, but a test names it now")
    # Without the texts: the id of a switch holds the name of its flag.
    others = {p: re.sub(r'"(?:[^"\\\n]|\\.)*"', '""', t) for p, t in src.items() if p != FIXES}
    for flag, i in SET_FLAG.findall(src.get(FIXES, "")):
        # Every mention of the name that is neither its declaration nor a value given to it.
        written = re.compile(rf"\b(?:bool|auto|int|std::\w+)\s+{flag}\b|\b{flag}\s*=(?!=)")
        if not any(flag in t and re.search(rf"\b{flag}\b", written.sub(" ", t)) for t in others.values()):
            faults.append(f"{i}: {FIXES} sets the flag {flag}, and nothing reads it")
    log.debug("%d implemented switches, %d asked at screens, %d named by tests", len(implemented), len(places),
              len(named & set(implemented)))
    return faults


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")
    faults = check(args.root, UNNAMED, UNASKED)
    for fault in faults:
        log.error("%s", fault)
    if faults:
        log.error(HOW)
    log.info("switch tests: %d fault(s)", len(faults))
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main())
