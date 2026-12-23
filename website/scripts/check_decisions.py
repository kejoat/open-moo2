# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Checks website/src/data/decisions.json, the only source of the questions to the owner (issue #428).

Exit code 0 = fine, 1 = at least one problem (each one printed). --list prints the open questions, one line each.
"""
import json
import re
import sys
from pathlib import Path

FILE = Path(__file__).resolve().parents[1] / "src" / "data" / "decisions.json"
DATE = re.compile(r"\d{4}-\d{2}-\d{2}")


def problems(data: dict) -> list[str]:
    """Every fault of the data: missing fields, ids used twice, a recommendation without its option."""
    out: list[str] = []
    seen: set[str] = set()
    for part, needed in (("open", ("id", "when", "issue", "title", "asked", "about", "options", "recommend", "why")),
                         ("solved", ("id", "date", "title", "decision", "effect"))):
        for entry in data.get(part, []):
            name = entry.get("id", "?")
            out += [f"{part} {name}: '{f}' is missing or empty" for f in needed if not entry.get(f)]
            if name in seen:
                out.append(f"{part} {name}: the id is used twice")
            seen.add(name)
            if not DATE.fullmatch(entry.get("asked" if part == "open" else "date", "")):
                out.append(f"{part} {name}: the date is not YYYY-MM-DD")
            if part == "open":
                keys = [o.get("key") for o in entry.get("options", [])]
                if len(keys) < 2 or len(set(keys)) != len(keys):
                    out.append(f"open {name}: at least two options with different letters are needed")
                if entry.get("recommend") not in keys:
                    out.append(f"open {name}: the recommendation '{entry.get('recommend')}' is no option")
                if entry.get("when") not in ("now", "later"):
                    out.append(f"open {name}: 'when' must be now or later")
    return out


def main() -> int:
    """Prints the problems, or the open questions with --list."""
    data = json.loads(FILE.read_text(encoding="utf-8"))
    if "--list" in sys.argv[1:]:
        for q in data["open"]:
            print(f"{q['id']} ({q['when']}, #{q['issue']}): {q['title']} [recommended: {q['recommend']}]")
        return 0
    found = problems(data)
    for line in found:
        print(line)
    print(f"decisions: {len(data['open'])} open, {len(data['solved'])} solved, {len(found)} problem(s)")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
