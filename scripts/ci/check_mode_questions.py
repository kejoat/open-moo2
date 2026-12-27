# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI check that src/app asks the right one of its two modes (issue #1515, docs/design/modes.md).

A game of the Remake can be loaded in Classic, so the mode of the program and the mode of the game differ. What the
player sees, hears and presses asks `program_is_classic()` / `program_is_remake()`, and everybody may ask that. What
the game calculates and stores asks `game_is_classic()` / `game_is_remake()`: only the functions listed here, each with
its reason. The two fields behind the questions are read by nobody else but the functions listed here.
Run: python3 -I scripts/ci/check_mode_questions.py [--verbose]. Exit code 1 lists every violation.
"""
import argparse
import logging
import re
import sys
from pathlib import Path

log = logging.getLogger("modes")

# (file under src/app, function or class at the left edge): why it asks for the mode of the game, not of the program.
GAME_ASKED = {
    ("src/app.cpp", "make_sidecar"): "what the save holds",
    ("src/app.cpp", "write_game_save"): "the format of the save",
    ("src/app.cpp", "game_save_path"): "the suffix of the save",
    ("src/app.cpp", "zoom_of_turn"): "the turn of a Classic game reads the zoom of the map",
    ("src/app.cpp", "end_turn"): "the order in which several people are calculated",
    ("src/app.cpp", "open_build_screen"): "an order that makes a design",
    ("src/crash_info.cpp", "note_running_game"): "the line of the crash report says which rules the game has",
    ("src/hotseat.cpp", "begin_seat"): "which marks a turn's news leave in the game",
    ("src/job_memory.cpp", "jobs_of_game"): "the rating the game calculates",
    ("src/moved_settings.cpp", "ship_initiative"): "a rule of a Remake game, a setting of Classic",
    ("src/moved_settings.cpp", "take_over_settings"): "the rules stored in the save",
    ("src/open_windows.cpp", "unread_window"): "which state of the game is saved",
    ("src/open_windows.cpp", "waiting_window_lines"): "what the save holds",
    ("src/replay_record.cpp", "can_record"): "the recording in the save",
    ("src/save_slots.cpp", "write_over_file"): "a game of the Remake never replaces an original save",
    ("src/save_slots.cpp", "not_saved_text"): "the reason write_over_file refuses",
    ("src/settings_host.cpp", "shown_rules"): "the rules of the running game",
    ("src/turn_record.cpp", "turn_record_lines"): "what the save holds",
    ("src/turn_reports.cpp", "collect_turn_reports"): "how many random numbers the news draw",
    ("src/turn_run.cpp", "TurnBattlesScreen"): "the rules of a battle played fast",
}
# The same for the two fields themselves.
FIELD_READ = {
    ("include/openmoo2/app/app.hpp", "Session"): "the fields and the questions",
    ("src/app.cpp", "make_sidecar"): "writes the mode into the save",
    ("src/app.cpp", "run_once"): "takes over the mode of the start parameter",
    ("src/app.cpp", "open_galaxy_map"): "takes a save of the original over into the Remake",
    ("src/new_game.cpp", "start_new_game"): "writes the mode into the save",
    ("src/save_slots.cpp", "RunningGame"): "puts the game back when a load has failed",
}

ASKS = re.compile(r"\bgame_is_(?:classic|remake)\(")
# `x.game_mode = value` sets the mode of a session, which is allowed; everything else reads it. The companion file of
# the running game knows its mode, too.
FIELD = re.compile(r"(?:(?<!save::)(?<!set_)\b(?:program|game)_mode|\bsidecar(?:->|\.)mode)\b(?!\s*=[^=])(?!\()")
# These have a field of the same name, the original's kind of game (one player, several, network).
OTHER_KIND = re.compile(r"(?:\bslot|\bslots\[row\]|\bstate|\bts)(?:\.|->)game_mode\b|std::uint8_t game_mode\b")
START = re.compile(r"(?:.*?\b(?:class|struct)\s+(?P<type>\w+)|[^(=]*?(?P<function>[\w:~]+)\()")


def outer(line: str) -> str | None:
    """The function or class that begins with this line; None for a line that begins nothing."""
    if not line or line[0] in " \t#/}{)" or line.startswith(("namespace", "using", "template", "extern", "static_assert")):
        return None
    m = START.match(line)
    return (m["type"] or m["function"].split("::")[-1]) if m else None


def places(root: Path, pattern: re.Pattern[str]):
    """Every (file, function, line number, line) in src/app whose code matches."""
    base = root / "src" / "app"
    for path in sorted([*base.rglob("*.cpp"), *base.rglob("*.hpp")]):
        name = ""
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            name = outer(line) or name
            code = OTHER_KIND.sub("", line.split("//")[0])
            if pattern.search(code):
                yield path.relative_to(base).as_posix(), name, number, line.strip()


def check(root: Path) -> list[str]:
    """One text for every place that is not listed, and for every entry that no place needs any more."""
    problems = []
    for pattern, allowed, advice in (
        (ASKS, GAME_ASKED, "what one sees, hears or presses asks program_is_classic(); else list it with its reason"),
        (FIELD, FIELD_READ, "ask program_is_classic() or game_is_classic(), not the field"),
    ):
        used = set()
        for file, name, number, line in places(root, pattern):
            if file.endswith("app/app.hpp") and name == "Session":
                used.add((file, name))
                continue
            if (file, name) in allowed:
                used.add((file, name))
                log.debug("%s:%d %s: %s", file, number, name, allowed[file, name])
            else:
                problems.append(f"src/app/{file}:{number} ({name}): {line}: {advice}")
        problems += [f"{file} ({name}): is listed but asks no more" for file, name in sorted(allowed.keys() - used)]
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")
    problems = check(args.root)
    for p in problems:
        log.error("mode check: %s", p)
    log.info("mode check: %s", "FAILED (%d violations)" % len(problems) if problems else "ok")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
