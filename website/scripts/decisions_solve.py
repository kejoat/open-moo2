# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Moves an answered question of decisions.json to the solved ones (rules: docs/design/decisions-page.md).

  py -3 -I website/scripts/decisions_solve.py Q1 --decision "What was decided." --effect "What it means for the game."

The new entry gets the next S number, the question's title and issue, and today's date (--title and --date override).
"""
import argparse
import json
import sys
from datetime import date
from pathlib import Path

FILE = Path(__file__).resolve().parents[1] / "src" / "data" / "decisions.json"


def main() -> int:
    """Changes only the two places of the file, so the difference stays small."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("id")
    parser.add_argument("--decision", required=True)
    parser.add_argument("--effect", required=True)
    parser.add_argument("--title")
    parser.add_argument("--date", default=date.today().isoformat())
    a = parser.parse_args()
    text = FILE.read_text(encoding="utf-8")
    data = json.loads(text)
    question = next((q for q in data["open"] if q["id"] == a.id), None)
    if question is None:
        print(f"{a.id} is no open question; open: {' '.join(q['id'] for q in data['open'])}", file=sys.stderr)
        return 1
    number = 1 + max((int(s["id"][1:]) for s in data["solved"]), default=0)
    entry = {"id": f"S{number}", "issue": question["issue"], "date": a.date, "title": a.title or question["title"],
             "decision": a.decision, "effect": a.effect}

    lines = text.split("\n")
    start = next(i for i, line in enumerate(lines) if line.strip() == f'"id": "{a.id}",') - 1
    end = next(i for i in range(start, len(lines)) if lines[i] in ("\t\t},", "\t\t}"))
    if lines[end] == "\t\t}" and lines[start - 1] == "\t\t},":  # it was the last one: the one before loses its comma
        lines[start - 1] = "\t\t}"
    del lines[start:end + 1]
    top = lines.index('\t"solved": [')
    row = json.dumps(entry, ensure_ascii=False)
    lines.insert(top + 1, "\t\t{ " + row[1:-1] + " }" + ("," if data["solved"] else ""))
    text = "\n".join(lines)
    new = json.loads(text)
    expected = [q for q in data["open"] if q["id"] != a.id], [entry, *data["solved"]]
    if (new["open"], new["solved"]) != expected:
        print("the file would become wrong, nothing was changed", file=sys.stderr)
        return 1
    FILE.write_text(text, encoding="utf-8", newline="\n")
    print(f"{a.id} -> {entry['id']}: {entry['title']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
