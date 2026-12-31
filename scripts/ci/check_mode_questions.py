# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI check that src/app asks the right one of its two modes (issue #1515, docs/design/modes.md).

A game of the Remake can be loaded in Classic, so the mode of the program and the mode of the game differ. What the
player sees, hears and presses asks `program_is_classic()` / `program_is_remake()`, and everybody may ask that. What
the game calculates and stores asks `game_is_classic()` / `game_is_remake()`: only the functions listed here, each with
its reason and its number of places: one more question in a large function has to be looked at as well. The fields
behind the questions, the mode of a companion file and the start parameter `presentation` are read by nobody else but
the functions listed here.
Run: python3 -I scripts/ci/check_mode_questions.py [--verbose]. Exit code 1 lists every violation.
"""
import argparse
import logging
import re
import sys
from pathlib import Path

log = logging.getLogger("modes")

# (file under src/app, function or class at the left edge): how many times it asks for the mode of the game, and why not
# for that of the program.
GAME_ASKED = {
    ("include/openmoo2/app/app.hpp", "Session"): (3, "the questions themselves"),
    ("src/app.cpp", "make_sidecar"): (2, "what the save holds, the number of the turn's calculation in it"),
    ("src/app.cpp", "write_game_save"): (2, "the format of the save"),
    ("src/app.cpp", "game_save_path"): (1, "the suffix of the save"),
    ("src/data_names.cpp", "names_written"): (1, "only a save of the Remake says the language of its names (#2149)"),
    ("src/app.cpp", "prepare_end_of_game"): (1, "the prices the final score counts"),
    ("src/hotseat.cpp", "seat_rows"): (1, "the same for the score beside a name"),
    ("src/app.cpp", "prepare_turn"): (1, "the sales held back take effect in the turn (#2099)"),
    ("src/app.cpp", "zoom_of_turn"): (1, "the turn of a Classic game reads the zoom of the map"),
    ("src/app.cpp", "issue_command"): (2, "which orders of a build screen the journal and the recording keep (#2137); a sale held back between the seats is stored so and recorded so (#2099)"),
    ("src/app.cpp", "end_turn"): (2, "the order in which several people are calculated; what the colonies list leaves for the turn of a Classic game (#2049)"),
    ("src/app.cpp", "read_build_view"): (1, "which records new ships get: at the click in a Classic game (#2128)"),
    ("src/app.cpp", "open_colonies_list"): (1, "an order that notes the visit for the turn of a Classic game (#2049)"),
    ("src/empire_records.cpp", "RecordedTurn"): (1, "what the save holds: a game of the Remake notes its records also while Classic plays it (#2416)"),
    ("src/crash_info.cpp", "note_running_game"): (1, "the line of the crash report says which rules the game has"),
    ("src/hotseat.cpp", "open_next_player"): (1, "who is still to be told that he fell stands in the save"),
    ("src/kept_games.cpp", "Keeping"): (1, "which states of a game are kept: a Remake game loses none"),
    ("src/hotseat.cpp", "begin_seat"): (1, "which marks a turn's news leave in the game"),
    ("src/moved_settings.cpp", "ship_initiative"): (1, "a rule of a Remake game, a setting of Classic"),
    ("src/moved_settings.cpp", "take_over_settings"): (1, "the rules stored in the save"),
    ("src/new_game.cpp", "unreadable_game"): (1, "whether the format of the save can hold the game"),
    ("src/new_game.cpp", "start_new_game"): (2, "what the save holds: a Remake game always has its rules with it"),
    ("src/open_windows.cpp", "unread_window"): (1, "which state of the game is saved"),
    ("src/open_windows.cpp", "waiting_window_lines"): (1, "what the save holds"),
    ("src/replay_record.cpp", "can_record"): (1, "the recording in the save"),
    ("src/rules_of_game.cpp", "play_rules"): (1, "whether large numbers are kept whole: the game's calculation"),
    ("src/running_rules.cpp", "change_running_rules"): (1, "the same for the game after the change"),
    ("src/rules_of_game.cpp", "original_ways"): (1, "which way the game calculates where no switch says"),
    ("src/rules_of_game.cpp", "largest_design_of"): (1, "which design of the largest class the game gets"),
    ("src/saved_seats.cpp", "saved_seat_lines"): (1, "what the save holds"),
    ("src/save_slots.cpp", "write_over_file"): (1, "a game of the Remake never replaces an original save"),
    ("src/save_slots.cpp", "kept_question"): (1, "asked before a state of a Remake game is lost"),
    ("src/save_slots.cpp", "hides_behind_twin"): (1, "a game of Classic writes over its own older states without a copy"),
    ("src/save_slots.cpp", "remember_loaded_state"): (1, "a look at a Remake game takes the place of no state"),
    ("src/save_slots.cpp", "nothing_played"): (1, "the same"),
    ("src/save_slots.cpp", "not_saved_text"): (1, "the reason write_over_file refuses"),
    ("src/settings_host.cpp", "shown_rules"): (1, "the rules of the running game"),
    ("src/turn_record.cpp", "turn_record_lines"): (1, "what the save holds"),
    ("src/turn_reports.cpp", "gather_turn_news"): (2, "how many random numbers the news draw, how a number is kept"),
    ("src/turn_reports.cpp", "keep_for_news"): (1, "what the save holds"),
    ("src/turn_run.cpp", "TurnBattlesScreen"): (1, "the rules of a battle played fast"),
}
# The same for the two fields themselves.
FIELD_READ = {
    ("include/openmoo2/app/app.hpp", "Session"): (7, "the fields and the questions"),
    ("src/app.cpp", "make_sidecar"): (2, "writes the mode into the save"),
    ("src/app.cpp", "run_once"): (2, "takes over the mode of the start parameter"),
    ("src/app.cpp", "calculate_mended"): (1, "a loaded game is put right by its own rules"),
    ("src/app.cpp", "open_saved_game"): (6, "takes a save of the original over into the Remake, puts a game of the Remake right"),
    ("src/new_game.cpp", "start_new_game"): (1, "writes the mode into the save"),
    ("src/running_session.hpp", "RunningGame"): (4, "puts the game back when a load has failed"),
}

# The start parameter: the mode of the program before there is a session, and what belongs to its window.
STARTED = {
    ("src/app.cpp", "open_tactical_battle"): (1, "--tactical, a battle without a game"),
    ("src/app.cpp", "pointer_place"): (1, "where the mouse points in the window"),
    ("src/app.cpp", "run_once"): (4, "the start of the program: settings, log, hall of fame, mode of the session"),
    ("src/app.cpp", "video_fit"): (1, "how a film fills the window"),
    ("src/display_store.cpp", "picture_resolution"): (1, "the size of the window"),
    ("src/file_notices.cpp", "no_data_screen_text"): (1, "the words about the data folder in place of the main menu, without any data"),
    ("src/first_start.cpp", "first_start_warning"): (1, "the words about the data folder in the import screen, before any session"),
    ("src/first_start.cpp", "run_first_start"): (1, "Ctrl with a click in the import screen, before any session"),
    ("src/main_entry.cpp", "mode_name"): (1, "the log of the start"),
    ("src/options.cpp", "option_conflict"): (8, "options that do not go together"),
    ("src/options.cpp", "pointer_style"): (1, "the pointer of the window"),
    ("src/wide_stage.cpp", "run_scaling"): (1, "the picture in the window"),
    ("src/wide_stage.cpp", "uses_wide_stage"): (1, "the picture in the window"),
}

ASKS = re.compile(r"\bgame_is_(?:classic|remake)\(")
# `x.game_mode = value` sets the mode of a session, which is allowed; everything else reads it. A companion file knows
# the mode of its game, too, and who compares anything with a SidecarMode asks for a mode by whatever way he got it.
FIELD = re.compile(
    r"(?:(?<!save::)(?<!set_)\b(?:program|game)_mode\b"
    r"|(?:\bsidecar\b|\bmake_sidecar\()[^;=]*?(?:->|\.)mode\b"
    r"|(?:->|\.)mode\(\))(?!\s*=[^=])(?!\()(?:\s*[=!]=\s*(?:save::)?SidecarMode::)?"
    r"|[=!]=\s*(?:save::)?SidecarMode::|SidecarMode::\w+\s*[=!]=")
PRESENTATION = re.compile(r"(?:->|\.)presentation\b(?!\s*=[^=])")
# These have a field of the same name, the original's kind of game (one player, several, network).
OTHER_KIND = re.compile(r"(?:\bslot|\bslots\[row\]|\bstate|\bts)(?:\.|->)game_mode\b|std::uint8_t game_mode\b")
NO_START = ("namespace", "using", "template", "extern", "static_assert")
START = re.compile(
    r"(?:.*?\b(?:class|struct)\s+(?P<type>\w+)|[^(=]*?\b(?P<value>\w+)\s*=[^=]|[^(=]*?(?P<function>[\w:~]+)\()")


def outer(line: str) -> str | None:
    """The function or class that begins with this line; None for a line that begins nothing."""
    if not line or line[0] in " \t#/}{)" or line.startswith(NO_START):
        return None
    m = START.match(line)
    return (m["type"] or m["value"] or m["function"].split("::")[-1]) if m else None


def places(root: Path, pattern: re.Pattern[str]):
    """Every (file, function, line number, line) in src/app whose code matches, once for each match."""
    base = root / "src" / "app"
    for path in sorted([*base.rglob("*.cpp"), *base.rglob("*.hpp")]):
        name = ""
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            name = outer(line) or name
            code = OTHER_KIND.sub("", line.split("//")[0])
            for _ in pattern.finditer(code):
                yield path.relative_to(base).as_posix(), name, number, line.strip()


def check(root: Path) -> list[str]:
    """One text for every place that is not listed, and for every entry with another number of places."""
    problems = []
    for pattern, allowed, advice in (
        (ASKS, GAME_ASKED, "what one sees, hears or presses asks program_is_classic(); else list it with its reason"),
        (FIELD, FIELD_READ, "ask program_is_classic() or game_is_classic(), not the field"),
        (PRESENTATION, STARTED, "where there is a session ask program_is_classic(), not the start parameter"),
    ):
        found: dict[tuple[str, str], list[str]] = {}
        for file, name, number, line in places(root, pattern):
            if (file, name) in allowed:
                found.setdefault((file, name), []).append(str(number))
                log.debug("%s:%d %s: %s", file, number, name, allowed[file, name][1])
            else:
                problems.append(f"src/app/{file}:{number} ({name}): {line}: {advice}")
        for (file, name), (count, why) in sorted(allowed.items()):
            lines = found.get((file, name), [])
            if len(lines) != count:
                where = f" (lines {', '.join(lines)})" if lines else ""
                problems.append(f"src/app/{file} ({name}): {len(lines)} places{where}, listed are {count} for: {why}; "
                                f"look at each: {advice}")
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
