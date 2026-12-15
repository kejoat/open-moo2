# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI guard: fail if the git tree holds game data, local/AI files or provenance words.

Checks the files tracked by git (what a push publishes). Run: python3 -I scripts/ci/check_no_game_data.py [--verbose]
Mirrors the safety net in .gitignore; keep both in sync.
"""
import argparse
import logging
import re
import subprocess
import sys
from pathlib import PurePosixPath

log = logging.getLogger("guard")

# Game files and disc images, wherever they are.
BAD_EXTENSIONS = {
    ".lbx", ".exe", ".orig", ".gam", ".sav", ".dat", ".voc", ".mid", ".xmi", ".smk", ".flc", ".fli", ".pcx",
    ".lbm", ".mdf", ".mds", ".ccd", ".sub", ".chd", ".iso", ".cue", ".bin", ".img", ".ima",
}
ARCHIVE_EXTENSIONS = {".zip", ".7z", ".rar"}  # only forbidden under original/
BAD_PREFIXES = (
    "original/cd/", "original/editions/", "original/install/", "original/image/", "original/capture/",
    "original/imports/", "local/", ".claude/", "dumps/", "snapshots/", "extracted/", "assets-extracted/",
)
BAD_NAMES = {"CLAUDE.md", "STATUS.md", ".mcp.json"}
# Built from pieces so this file does not match its own pattern.
PROVENANCE = re.compile("|".join(["exo" + "dos", "total dos" + " collection", r"\b" + "td" + "c" + r"\b", "abandon" + "ware"]), re.I)


def tracked_files() -> list[str]:
    out = subprocess.run(["git", "ls-files", "-z"], check=True, capture_output=True).stdout
    return [p for p in out.decode("utf-8", "surrogateescape").split("\0") if p]


def check_path(path: str) -> str | None:
    p = PurePosixPath(path)
    suffix = p.suffix.lower()
    if suffix in BAD_EXTENSIONS:
        return f"game file / disc image extension '{suffix}'"
    if suffix in ARCHIVE_EXTENSIONS and path.startswith("original/"):
        return f"archive '{suffix}' under original/"
    for prefix in BAD_PREFIXES:
        if path.startswith(prefix):
            return f"forbidden folder '{prefix}'"
    if p.name in BAD_NAMES:
        return f"AI/workflow file '{p.name}' must stay local"
    return None


def check_content(path: str) -> list[int]:
    try:
        with open(path, "rb") as f:
            data = f.read()
    except OSError as e:
        log.warning("cannot read %s: %s", path, e)
        return []
    if b"\0" in data:
        return []  # binary
    text = data.decode("utf-8", "replace")
    return [n for n, line in enumerate(text.splitlines(), 1) if PROVENANCE.search(line)]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")
    files = tracked_files()
    log.debug("checking %d tracked files", len(files))
    problems = []
    for path in files:
        reason = check_path(path)
        if reason:
            problems.append(f"{path}: {reason}")
            continue
        for n in check_content(path):
            problems.append(f"{path}:{n}: provenance word (never name where a game copy came from)")
    for p in problems:
        print(f"::error::{p}" if "GITHUB_ACTIONS" in __import__("os").environ else f"ERROR {p}")
    print(f"guard: {len(files)} files checked, {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
