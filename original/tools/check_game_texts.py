#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Report game names (tech, race, star, ship, leader names) found in a diff or in files. Holds no game texts itself.

The name list is read at run time from the name tables of the player's own installed data (every language install
found), so the tool is safe to commit; only the hits it prints on the local console are game data.

usage:
    git diff origin/main | py -3 -I original/tools/check_game_texts.py            # added lines of a unified diff
    git log --format=%B -5 | py -3 -I original/tools/check_game_texts.py --text   # a plain text: every line
    py -3 -I original/tools/check_game_texts.py [--install DIR ...] FILE...        # whole files
    py -3 -I original/tools/check_game_texts.py --self-check                      # how many names were loaded

Standard input is taken as a diff only when it begins like one (`diff --git`, or `---` and `+++` lines); anything
else is a plain text and every line is checked (#474). --text / --diff force one of the two. An empty input, an input
that does not end within --wait seconds (a call without a pipe or file) and --diff with something else are setup errors,
never a pass (#541).

In a diff the files below packaging/licenses/ are left out: licence texts of other projects, word for word, whose authors
may share a name with a leader of the game (#1356). Nothing of ours belongs there.

--install DIR   directory with the .LBX files of one install (repeatable); default: every `1.31-*` and `1.40b*`
                folder of `<repo>/original/install` (repo found via the repo root of this file, the git common
                dir of a worktree, or the environment variable MOO2_REPO_ROOT)
--ignore FILE   extra ordinary words/phrases to skip (one per line, `#` comments); the committed list
                `check_game_texts_ignore.txt` next to this file is always read (generic English words only)

Pick names of the custom-race screen (RACESTUF, CUSTMSTR) are also reported in lower case and inside
identifiers (`snake_case`), except the words marked `exact:word` in the ignore file (ordinary English words, #179).

Matching: whole words or phrases, case-insensitive (space, `_` and `-` match each other inside a phrase). A name of
ONE word is reported only when the text spells it exactly as the game table does (so ordinary lower-case words that
also are names stay quiet) and when it is not on the ignore list. Exit code 1 when anything was found, 2 on setup errors.
"""
from __future__ import annotations

import argparse
import logging
import os
import re
import subprocess
import sys
import threading
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import lbx  # noqa: E402
import lbxtext  # noqa: E402

log = logging.getLogger("check_game_texts")

NAME_ARCHIVES = ("TECHNAME", "RACENAME", "STARNAME", "SHIPNAME", "SKILDESC", "TECHDESC")
HERO_ARCHIVES = ("HERODATA", "HERODATF", "HERODATG", "HERODATI", "HERODATS")
PICK_ARCHIVES = ("RACESTUF", "CUSTMSTR")  # custom-race screen: stat, government and pick names (#179)
ESTRING_ARCHIVES = ("ESTRINGS", "ESTRFREN", "ESTRGERM", "ESTRITAL", "ESTRPOLI", "ESTRSPAN")
RACE_NAMES = range(645, 660)  # race names (and the race 13/guardian names) inside the UI string block, all languages
MAX_NAME_LEN = 40  # longer strings are descriptions, not names
MIN_NAME_LEN = 4
FOREIGN_LICENCES = "packaging/licenses/"  # licence texts of others, left out in a diff (#1356)
NEUTRAL_PHRASES = re.compile(r"Cr[e]ative (?:Commons|Voice)")  # licence name, not the pick of the same word
EXACT_ONLY: set[str] = set()  # words of the ignore file marked `exact:word`: reported only in the table spelling
LOOSE: set[str] = set()  # one-word pick names: also reported in lower case and inside identifiers
# The German fonts show the seven German letters in place of these symbols (docs/re/formats/lbx-text.md).
GERMAN_LETTERS = str.maketrans("]{$[}#|", "\u00c4\u00d6\u00dc\u00e4\u00f6\u00fc\u00df")
PLAIN_LETTERS = str.maketrans({"\u00c4": "Ae", "\u00d6": "Oe", "\u00dc": "Ue", "\u00e4": "ae", "\u00f6": "oe", "\u00fc": "ue", "\u00df": "ss"})
IGNORE_FILE = Path(__file__).with_name("check_game_texts_ignore.txt")


def clean_name(raw: bytes) -> str | None:
    """A table string as a plain name, or None when it is no name (control codes, format characters, too short/long)."""
    if not raw or any(b < 0x20 or b >= 0x7F for b in raw):
        return None
    text = " ".join(raw.decode("ascii").split())
    if not (MIN_NAME_LEN <= len(text) <= MAX_NAME_LEN) or "%" in text or not re.search(r"[A-Za-z]{3}", text):
        return None
    return text


def with_german_letters(names: set[str]) -> set[str]:
    """The names, and those with a German letter also as a person writes them: with the letter and with ae, oe, ue, ss."""
    out = set(names)
    for n in names:
        german = n.translate(GERMAN_LETTERS)
        if german != n:
            out |= {german, german.translate(PLAIN_LETTERS)}
    return out


def archive_names(stem: str, data: bytes) -> set[str]:
    """Names from the entries of one archive (stem = upper case file stem)."""
    try:
        arc = lbx.parse_lbx(data, stem)
    except lbx.NotLbxError:
        return set()
    out: set[str] = set()
    for entry in arc.entries:
        if stem in PICK_ARCHIVES:
            # entries mix text runs with numeric tables. Two layouts: the name block (headings, the 4 government
            # names, a heading, then the picks) and the short block (government + 9 stat labels, then the picks).
            # Only the picks are taken: stat labels and headings are generic words, governments are not picks.
            runs = [r.strip() for r in re.findall(rb"[ -~]{%d,}" % MIN_NAME_LEN, bytes(entry))]
            if len(runs) >= 50:
                chosen = runs[30:]
            elif len(runs) in (31, 32):
                chosen = runs[10:]
            else:
                chosen = []
            names = set(n for n in map(clean_name, chosen) if n and n[0].isalpha())
            out.update(names)
            LOOSE.update(n.lower() for n in names if " " not in n)
        elif stem in ESTRING_ARCHIVES:
            strings = lbxtext.strings_of_entry(stem, entry)
            out.update(n for i in RACE_NAMES if i < len(strings) for n in [clean_name(strings[i])] if n)
        elif stem in HERO_ARCHIVES:
            for leader in lbxtext.parse_leaders(entry):
                out.update(n for n in (clean_name(leader.name), clean_name(leader.title)) if n)
        else:
            for raw in lbxtext.strings_of_entry(stem, entry):
                n = clean_name(raw)
                if n:
                    out.add(n)
    return out


def load_names(install_dirs: list[Path]) -> set[str]:
    """Collects the names from the archives of the given installs."""
    names: set[str] = set()
    for d in install_dirs:
        for p in sorted(d.iterdir()):
            stem = p.stem.upper()
            if p.suffix.upper() == ".LBX" and (stem in NAME_ARCHIVES or stem in HERO_ARCHIVES or stem in ESTRING_ARCHIVES or stem in PICK_ARCHIVES):
                names |= archive_names(stem, p.read_bytes())
    return with_german_letters(names)


def read_ignore(paths: list[Path]) -> set[str]:
    """Names to leave out: one per line, "#" starts a comment."""
    out: set[str] = set()
    for p in paths:
        if p.is_file():
            for line in p.read_text(encoding="utf-8").splitlines():
                line = line.split("#", 1)[0].strip()
                if line:
                    out.add(line.lower())
    return out


def build_matcher(names: set[str], ignore: set[str]):
    """Compile one regex over all names. Returns (regex, {normalized key: original table spelling})."""
    table: dict[str, str] = {}
    for n in names:
        if n.lower() in ignore:
            continue
        table.setdefault(re.sub(r"[ _-]+", " ", n).lower(), n)
    parts = []
    for key in sorted(table, key=len, reverse=True):
        parts.append(r"[ _-]+".join(re.escape(w) for w in key.split(" ")))
    if not parts:
        return None, table
    letter = r"[A-Za-z0-9\u00c4\u00d6\u00dc\u00e4\u00f6\u00fc\u00df]"
    rx = re.compile(rf"(?<!{letter})(?:" + "|".join(parts) + rf")(?!{letter})", re.IGNORECASE)
    return rx, table


def scan_line(line: str, rx, table: dict[str, str]) -> list[str]:
    """Names found in one line (table spelling). One-word names must match the table spelling exactly."""
    hits: list[str] = []
    if rx is None:
        return hits
    line = NEUTRAL_PHRASES.sub("", line)
    for m in rx.finditer(line):
        found = m.group(0)
        key = re.sub(r"[ _-]+", " ", found).lower()
        spelled = table.get(key)
        if spelled is None:
            continue
        if " " not in key and found != spelled and (key not in LOOSE or key in EXACT_ONLY):
            continue
        hits.append(spelled)
    return hits


def scan_text(text: str, label: str, rx, table) -> list[tuple[str, int, str, str]]:
    """All name hits of a text as (label, line number, name, line)."""
    out = []
    for no, line in enumerate(text.splitlines(), 1):
        for name in scan_line(line, rx, table):
            out.append((label, no, name, line.strip()[:160]))
    return out


def scan_diff(text: str, rx, table) -> list[tuple[str, int, str, str]]:
    """Added lines of a unified diff, with file name and new line number."""
    out = []
    cur, no = "<stdin>", 0
    for line in text.splitlines():
        if line.startswith("+++ "):
            cur = line[4:].split("\t")[0]
            cur = cur[2:] if cur.startswith("b/") else cur
        elif line.startswith("@@"):
            m = re.search(r"\+(\d+)", line)
            no = int(m.group(1)) - 1 if m else 0
        elif line.startswith("+"):
            no += 1
            if cur.startswith(FOREIGN_LICENCES):
                continue
            for name in scan_line(line[1:], rx, table):
                out.append((cur, no, name, line[1:].strip()[:160]))
        elif not line.startswith("-") and not line.startswith("\\"):
            no += 1
    return out


def is_diff(text: str) -> bool:
    """Whether a text begins like a unified diff. Everything else is checked line by line."""
    first = text.lstrip("\ufeff\r\n").split("\n", 2)
    return first[0].startswith("diff --git ") or (len(first) > 1 and first[0].startswith("--- ") and first[1].startswith("+++ "))


class InputError(Exception):
    """Standard input cannot be checked; the message says why."""


def read_stdin(wait: float) -> str:
    """Standard input to its end. A caller without a pipe or file leaves it open for ever, so there is a time limit."""
    stream = sys.stdin
    if stream is None or stream.isatty():
        raise InputError("no input: send a diff or text with a pipe, or name the files")
    if hasattr(stream, "reconfigure"):
        stream.reconfigure(encoding="utf-8", errors="replace")
    got: list[str] = []
    reader = threading.Thread(target=lambda: got.append(stream.read()), daemon=True)
    reader.start()
    reader.join(wait)
    if not got:
        raise InputError(f"standard input did not end within {wait:g} s (called without a pipe or file?)")
    if not got[0]:
        raise InputError("the input is empty: send a diff or text with a pipe, or name the files")
    return got[0]


def repo_roots() -> list[Path]:
    """Folders that may hold the game install: MOO2_REPO_ROOT, this checkout and the main tree of a worktree."""
    here = Path(__file__).resolve().parent
    roots = []
    env = os.environ.get("MOO2_REPO_ROOT")
    if env:
        roots.append(Path(env))
    roots.append(here.parents[1])
    try:
        common = subprocess.run(["git", "rev-parse", "--git-common-dir"], capture_output=True, text=True, check=True,
                                cwd=here).stdout.strip()
        roots.append((here / common).resolve().parent)
    except (OSError, subprocess.CalledProcessError):
        pass
    return roots


def default_installs() -> list[Path]:
    """The installed 1.31 and 1.40b folders of the first root that has any."""
    for root in repo_roots():
        base = root / "original" / "install"
        if base.is_dir():
            found = [p for p in sorted(base.iterdir()) if p.is_dir() and re.match(r"1\.(31|40b)", p.name)]
            if found:
                return found
    return []


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="*", help="files to scan; without files a diff or a plain text is read from stdin")
    kind = ap.add_mutually_exclusive_group()
    kind.add_argument("--text", action="store_true", help="stdin is a plain text: check every line")
    kind.add_argument("--diff", action="store_true", help="stdin is a unified diff: check the added lines")
    ap.add_argument("--install", action="append", type=Path, help="install directory with .LBX files (repeatable)")
    ap.add_argument("--ignore", action="append", type=Path, default=[], help="extra ignore list")
    ap.add_argument("--wait", type=float, default=120, help="seconds to wait for the end of standard input (120)")
    ap.add_argument("--self-check", action="store_true", help="only report how many names were loaded")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args(argv)
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING, format="%(levelname)s %(message)s")

    installs = args.install or default_installs()
    if not installs or not all(d.is_dir() for d in installs):
        print("check_game_texts: no install directory found (use --install DIR or set MOO2_REPO_ROOT); "
              f"tried: {[str(d) for d in installs] or [str(r / 'original' / 'install') for r in repo_roots()]}",
              file=sys.stderr)
        return 2
    names = load_names(installs)
    if not names:
        print(f"check_game_texts: no names loaded from {[str(d) for d in installs]}", file=sys.stderr)
        return 2
    ignore = read_ignore([IGNORE_FILE, *args.ignore])
    EXACT_ONLY.update(w[len("exact:"):] for w in ignore if w.startswith("exact:"))
    rx, table = build_matcher(names, ignore)
    log.info("%d names from %d install(s)", len(table), len(installs))
    if args.self_check:
        print(f"{len(table)} names loaded from {len(installs)} install(s)")
        return 0

    hits: list[tuple[str, int, str, str]] = []
    if args.files:
        for f in args.files:
            try:
                text = Path(f).read_text(encoding="utf-8", errors="replace")
            except OSError as e:
                print(f"check_game_texts: {f} cannot be read ({e}); nothing was checked", file=sys.stderr)
                return 2
            hits += scan_text(text, f, rx, table)
    else:
        try:
            text = read_stdin(args.wait)
            # An empty diff with a line end is a branch without a change, no wrong call.
            if args.diff and text.strip() and not is_diff(text):
                raise InputError(f"--diff, but the input is no diff (it begins with {text.strip()[:40]!r})")
        except InputError as e:
            print(f"check_game_texts: {e}; nothing was checked", file=sys.stderr, flush=True)
            return 2
        diff = args.diff or (not args.text and is_diff(text))
        log.info("standard input is checked as %s", "a diff (added lines)" if diff else "a plain text (every line)")
        hits = scan_diff(text, rx, table) if diff else scan_text(text, "<stdin>", rx, table)
    for label, no, name, line in hits:
        print(f"{label}:{no}: [{name}] {line}")
    print(f"{len(hits)} game name hit(s)")
    return 1 if hits else 0


if __name__ == "__main__":
    code = main()
    sys.stdout.flush()
    sys.stderr.flush()
    os._exit(code)  # at once, also while a thread still waits for an input that never ends
