# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Do two commits differ only in documents that no test of the game reads? (#2508, docs/ci-runners.md)

Documents are docs/ and every .md file, without the paths of tested_documents.txt: tests of the game read those, so they count as code.
With --website the files below website/ are documents, too (what the script that publishes documents asks; the job 'changes' of ci.yml does not).
A renamed file counts under both names.

Run: python3 -I scripts/ci/documents.py BEFORE AFTER [--website]. Prints every file that counts as code. Exit code 0 = only documents,
1 = code, 2 = the commits cannot be compared (whoever asks treats it as code).
"""
import argparse
import subprocess
import sys
from pathlib import Path

LIST = Path(__file__).with_name("tested_documents.txt")


def tested(text: str | None = None) -> list[str]:
    """The lines of the list: a folder ends with a slash, a file that is taken out of its folder begins with !."""
    lines = (LIST.read_text(encoding="utf-8") if text is None else text).splitlines()
    return [x.strip() for x in lines if x.strip() and not x.startswith("#")]


def is_document(name: str, read_by_tests: list[str], website: bool = False) -> bool:
    """A file that needs no build and no test of the game."""
    if "!" + name not in read_by_tests and any(name.startswith(x) if x.endswith("/") else name == x for x in read_by_tests):
        return False
    return name.endswith(".md") or name.startswith("docs/") or website and name.startswith("website/")


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("before")
    p.add_argument("after")
    p.add_argument("--website", action="store_true", help="website/ needs no build and no test of the game either")
    a = p.parse_args(argv)
    r = subprocess.run(["git", "diff-tree", "-r", "-z", "--name-only", "--no-renames", a.before, a.after], capture_output=True, encoding="utf-8",
                       errors="surrogateescape", check=False)
    if r.returncode:
        print(f"the commits {a.before} and {a.after} cannot be compared: {r.stderr.strip()[-300:]}", file=sys.stderr)
        return 2
    read_by_tests = tested()
    code = [x for x in r.stdout.split("\0") if x and not is_document(x, read_by_tests, a.website)]
    for name in code:
        print(ascii(name)[1:-1])
    return 1 if code else 0


if __name__ == "__main__":
    sys.exit(main())
