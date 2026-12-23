# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI check of the licence headers (#168, ADR 0002).

* Every tracked source file we wrote starts with the two SPDX lines (after a shebang / encoding line).
* LICENSE is still the official AGPL-3.0 text (whitespace-normalised SHA-256, so line wrapping and line endings do
  not matter, any changed word does).

`--fix` inserts missing headers (used once to add them; safe to repeat). Exit 1 on any finding.
"""

from __future__ import annotations

import argparse
import hashlib
import re
import subprocess
import sys
from pathlib import Path

LICENSE_LINE = "SPDX-License-Identifier: AGPL-3.0-only"
COPYRIGHT_LINE = "SPDX-FileCopyrightText: 2026 kejo.at"

# SHA-256 of the official GNU AGPL-3.0 text (https://www.gnu.org/licenses/agpl-3.0.txt) after collapsing all
# whitespace runs to one space and stripping the ends.
AGPL3_NORMALISED_SHA256 = "2cd0fb7883a3b3553dedbb0bad171646d46f51e2642951aae7c59cb5cec86c46"

SLASH = "//"
HASH = "#"
COMMENT_BY_SUFFIX = {
    ".cpp": SLASH,
    ".hpp": SLASH,
    ".h": SLASH,
    ".c": SLASH,
    ".java": SLASH,
    ".in": SLASH,  # the only one is the generated-source template version.cpp.in
    ".py": HASH,
    ".ps1": HASH,
    ".sh": HASH,
    ".cmake": HASH,
    ".rules": HASH,
}
COMMENT_BY_NAME = {"CMakeLists.txt": HASH}
# Not ours or generated: no headers (generated .inc files are rewritten by their generators).
EXCLUDED_PREFIXES = ("original/cd/", "original/editions/", "third_party/", "vendor/", "external/")
EXCLUDED_SUFFIXES = (".inc",)


def repo_root() -> Path:
    return Path(__file__).resolve().parents[2]


def tracked_files(root: Path) -> list[str]:
    """Files git tracks, as repository paths."""
    out = subprocess.run(
        ["git", "ls-files", "-z"], cwd=root, check=True, capture_output=True
    ).stdout.decode("utf-8")
    return [p for p in out.split("\0") if p]


def comment_prefix(path: str) -> str | None:
    """Comment marker for a file we require a header in, or None when it is out of scope."""
    if path.startswith(EXCLUDED_PREFIXES) or path.endswith(EXCLUDED_SUFFIXES):
        return None
    name = path.rsplit("/", 1)[-1]
    if name in COMMENT_BY_NAME:
        return COMMENT_BY_NAME[name]
    return COMMENT_BY_SUFFIX.get(Path(name).suffix)


def _is_preamble(line: str, index: int) -> bool:
    """Shebang (first line) or Python encoding declaration (first two lines) stay above the header."""
    if index == 0 and line.startswith("#!"):
        return True
    return index < 2 and re.match(r"#.*coding[:=]\s*[-\w.]+", line) is not None


def split_preamble(lines: list[str]) -> int:
    """Number of lines that must stay above the header (shebang, encoding and the like)."""
    n = 0
    while n < len(lines) and _is_preamble(lines[n].rstrip("\r\n"), n):
        n += 1
    return n


def missing_lines(text: str, prefix: str) -> list[str]:
    """Header lines that are not in place right after the preamble."""
    lines = text.lstrip("﻿").splitlines(keepends=True)
    at = split_preamble(lines)
    wanted = [f"{prefix} {LICENSE_LINE}", f"{prefix} {COPYRIGHT_LINE}"]
    found = [ln.rstrip("\r\n") for ln in lines[at : at + 2]]
    return [w for i, w in enumerate(wanted) if i >= len(found) or found[i] != w]


def add_header(text: str, prefix: str) -> str:
    """The text with the header inserted; byte order mark and line ends are kept."""
    bom = "﻿" if text.startswith("﻿") else ""
    lines = text.lstrip("﻿").splitlines(keepends=True)
    eol = "\r\n" if lines and lines[0].endswith("\r\n") else "\n"
    at = split_preamble(lines)
    head = [f"{prefix} {LICENSE_LINE}{eol}", f"{prefix} {COPYRIGHT_LINE}{eol}"]
    return bom + "".join(lines[:at] + head + lines[at:])


def license_problem(root: Path) -> str | None:
    """Why LICENSE is not the expected licence text, or None."""
    path = root / "LICENSE"
    if not path.is_file():
        return "LICENSE is missing"
    norm = re.sub(r"\s+", " ", path.read_bytes().decode("utf-8")).strip()
    digest = hashlib.sha256(norm.encode("utf-8")).hexdigest()
    if digest != AGPL3_NORMALISED_SHA256:
        return (
            f"LICENSE differs from the official AGPL-3.0 text (normalised SHA-256 {digest}, expected "
            f"{AGPL3_NORMALISED_SHA256}); the licence text must never be edited"
        )
    return None


def check(root: Path, fix: bool = False, files: list[str] | None = None) -> list[str]:
    """All problems of the tracked files (or the given ones); with fix the missing headers are inserted."""
    problems: list[str] = []
    for rel in files if files is not None else tracked_files(root):
        prefix = comment_prefix(rel)
        if prefix is None:
            continue
        path = root / rel
        if not path.is_file():
            continue
        text = path.read_bytes().decode("utf-8")
        gaps = missing_lines(text, prefix)
        if not gaps:
            continue
        if fix:
            path.write_bytes(add_header(text, prefix).encode("utf-8"))
        else:
            problems.append(f"{rel}: missing header line(s): " + " | ".join(gaps))
    return problems


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--fix", action="store_true", help="insert missing headers instead of failing")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()
    root = repo_root()
    problems = check(root, fix=args.fix)
    lic = license_problem(root)
    if lic:
        problems.append(lic)
    for p in problems:
        print(f"ERROR: {p}", file=sys.stderr)
    if problems:
        print(
            f"{len(problems)} licence problem(s). Source files start with `{LICENSE_LINE}` and "
            f"`{COPYRIGHT_LINE}` (comment syntax of the language); see CONTRIBUTING.md.",
            file=sys.stderr,
        )
        return 1
    if args.verbose:
        print("licence headers and LICENSE OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
