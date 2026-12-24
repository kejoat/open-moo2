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
PICTURES = Path(__file__).resolve().parents[2] / "docs" / "screenshots" / "decisions"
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
                if re.search(r"\b(your|the|this) chat\b", entry.get("about", "")):
                    out.append(f"open {name}: it points to a chat; everything needed, pictures too, stands in the question")
                for n, point in enumerate(entry.get("points", []), 1):
                    if not point.get("title") or not point.get("rows") or not all(r.get("label") and r.get("text") for r in point["rows"]):
                        out.append(f"open {name}: point {n} needs a title and rows with label and text")
                if entry.get("when") not in ("now", "later"):
                    out.append(f"open {name}: 'when' must be now or later")
    return out


def picture_problems(data: dict, folder: Path) -> list[str]:
    """Pictures of open questions: every file exists and has its texts and size; a file no question shows is left over."""
    out: list[str] = []
    used: set[str] = set()
    for q in data.get("open", []):
        for group in q.get("pictures", []):
            if not group.get("title") or not group.get("images"):
                out.append(f"open {q['id']}: a group of pictures needs a title and pictures")
            for image in group.get("images", []):
                name = image.get("file", "")
                used.add(name)
                out += [f"open {q['id']}: '{f}' of picture '{name}' is missing" for f in ("label", "alt", "width", "height")
                        if not image.get(f)]
                if not re.fullmatch(r"[a-z0-9-]+\.webp", name) or not (folder / name).is_file():
                    out.append(f"open {q['id']}: picture '{name}' is not in {folder.name}")
    out += [f"picture '{p.name}' belongs to no open question: delete it" for p in sorted(folder.glob("*.webp"))
            if p.name not in used]
    return out


def main() -> int:
    """Prints the problems, or the open questions with --list."""
    data = json.loads(FILE.read_text(encoding="utf-8"))
    if "--list" in sys.argv[1:]:
        for q in data["open"]:
            print(f"{q['id']} ({q['when']}, #{q['issue']}): {q['title']} [recommended: {q['recommend']}]")
        return 0
    found = problems(data) + picture_problems(data, PICTURES)
    for line in found:
        print(line)
    print(f"decisions: {len(data['open'])} open, {len(data['solved'])} solved, {len(found)} problem(s)")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
