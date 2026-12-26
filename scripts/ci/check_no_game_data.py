# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI guard: fail if the git tree holds game data, local/AI files or provenance words.

Checks the files tracked by git (what a push publishes). Run: python3 -I scripts/ci/check_no_game_data.py [--verbose]
Mirrors the safety net in .gitignore; keep both in sync.

Pictures, fonts, sounds and videos (#64, website-plan.md section 6): in the whole tree the only pictures are the
project's own art (OWN_ART) and screenshots of the running game in `docs/screenshots/`, each one listed in
`docs/screenshots/LIST.md` (curated, with the credit line). No fonts, sounds or videos as files (the website's fonts come
from npm packages at build time): the tool exports the game's pictures as .png and its sounds as .wav.
"""
import argparse
import functools
import logging
import re
import subprocess
import sys
from pathlib import PurePosixPath

log = logging.getLogger("guard")

# Game files and disc images, wherever they are.
BAD_EXTENSIONS = {
    ".lbx", ".exe", ".orig", ".gam", ".omsave", ".sav", ".dat", ".voc", ".mid", ".xmi", ".smk", ".flc", ".fli",
    ".pcx", ".lbm", ".mdf", ".mds", ".ccd", ".sub", ".chd", ".iso", ".cue", ".bin", ".img", ".ima",
}
ARCHIVE_EXTENSIONS = {".zip", ".7z", ".rar"}  # only forbidden under original/
BAD_PREFIXES = (
    "original/cd/", "original/editions/", "original/install/", "original/image/", "original/capture/",
    "original/imports/", "local/", ".claude/", "dumps/", "snapshots/", "extracted/", "assets-extracted/", "out/",
)
BAD_NAMES = {"CLAUDE.md", "STATUS.md", ".mcp.json", ".ignore"}
BAD_ROOT_FILES = {"ORIGIN.md"}  # the original's own names (#43)
IMAGE_EXTENSIONS = {".png", ".jpg", ".jpeg", ".gif", ".webp", ".avif", ".bmp", ".ico", ".svg", ".tif", ".tiff"}
MEDIA_EXTENSIONS = {".woff", ".woff2", ".ttf", ".otf", ".fon", ".fnt", ".wav", ".mp3", ".ogg", ".flac", ".mp4", ".webm",
                    ".avi", ".mov"}
# own drawings of the project (never cut from or modelled closely on the game's art)
OWN_ART_FILES = {"website/public/favicon.svg"}
OWN_ART_DIRS = ("website/src/assets/art/", "packaging/icon/")
SCREENSHOT_DIR = "docs/screenshots/"
SCREENSHOT_LIST = "docs/screenshots/LIST.md"
# Built from pieces so this file does not match its own pattern.
PROVENANCE = re.compile("|".join(["exo" + "dos", "total dos" + " collection", r"\b" + "td" + "c" + r"\b", "abandon" + "ware"]), re.I)


def tracked_files() -> list[str]:
    """Files git tracks, as repository paths."""
    out = subprocess.run(["git", "ls-files", "-z"], check=True, capture_output=True).stdout
    return [p for p in out.decode("utf-8", "surrogateescape").split("\0") if p]


def check_path(path: str) -> str | None:
    """Why this path must not be in the tree, or None."""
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
    if path in BAD_ROOT_FILES:
        return f"'{path}' holds names of the original and must stay local"
    return check_media(path, suffix, listed_screenshots())


@functools.cache
def listed_screenshots() -> frozenset[str]:
    """File names listed in docs/screenshots/LIST.md (any word ending in an image extension)."""
    try:
        with open(SCREENSHOT_LIST, encoding="utf-8") as f:
            text = f.read()
    except OSError:
        return frozenset()
    return frozenset(m.lower() for m in re.findall(r"[\w.-]+", text) if PurePosixPath(m).suffix.lower() in IMAGE_EXTENSIONS)


def check_media(path: str, suffix: str, screenshots: frozenset[str]) -> str | None:
    """Pictures only as own art or listed screenshots; no font, sound or video files."""
    if suffix in MEDIA_EXTENSIONS:
        return f"font/sound/video file '{suffix}' (fonts come from npm packages, sounds and videos only from the player's data)"
    if suffix not in IMAGE_EXTENSIONS:
        return None
    if path.startswith(SCREENSHOT_DIR):
        if PurePosixPath(path).name.lower() not in screenshots:
            return f"screenshot not listed in {SCREENSHOT_LIST} (only curated captures with the credit line)"
    elif path not in OWN_ART_FILES and not path.startswith(OWN_ART_DIRS):
        return (f"picture outside the own-art places ({', '.join(sorted(OWN_ART_FILES) + list(OWN_ART_DIRS))}); "
                f"screenshots belong in {SCREENSHOT_DIR} and in {SCREENSHOT_LIST}")
    return None


def check_content(path: str) -> list[int]:
    """Line numbers with words that name a source of the game."""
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
