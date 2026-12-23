# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Prints the state of the parity list (docs/roadmap/parity-1.0.md) for the 1.0 release checklist.

Reads three kinds of markdown tables / lists from the file:
  * the difference table (header starts with `ID | Area | Difference | Class | State`): counts per class and
    state; "closed" (C6) = no open Blocker, every Should fixed or known issue, every Accepted row approved;
  * the coverage table (header starts with `Area | Evidence for 1.0 | State`): state per row (met / partial / missing);
  * the release checklist (`- [x]` / `- [ ]` items under the heading "Release checklist").
Run: py -3 -I scripts/parity_status.py [--file PATH] [--json]. Exit code 0 when the list is closed, the coverage
is met and the checklist is complete (except the last item, the owner's go), 1 otherwise, 2 for a file error.
"""
import argparse
import json
import pathlib
import sys

CLASSES = ("Blocker", "Should", "Accepted")
# Allowed states per class; "open" is the only state that keeps a row from being closed.
STATES = {
    "Blocker": ("open", "fixed", "verified"),
    "Should": ("open", "fixed", "known issue"),
    "Accepted": ("pending", "approved"),
}
COVERAGE_STATES = ("met", "partial", "missing")
DEFAULT_FILE = pathlib.Path(__file__).resolve().parent.parent / "docs" / "roadmap" / "parity-1.0.md"


class ParityError(Exception):
    """The parity list cannot be read or has a wrong entry."""
    pass


def split_row(line):
    """Cells of a markdown table row (leading/trailing pipes removed)."""
    return [c.strip() for c in line.strip().strip("|").split("|")]


def tables(text, first_header):
    """Rows (lists of cells) of every table whose header row starts with `first_header` (cells joined by ' | ')."""
    rows, in_table = [], False
    for line in text.splitlines():
        if not line.lstrip().startswith("|"):
            in_table = False
            continue
        cells = split_row(line)
        if not in_table:
            in_table = " | ".join(cells).startswith(first_header)
            continue
        if all(set(c) <= set("-: ") for c in cells):
            continue
        rows.append(cells)
    return rows


def parse(text):
    """Returns (differences, coverage, checklist) as lists of dicts."""
    diffs = []
    for cells in tables(text, "ID | Area | Difference | Class | State"):
        if len(cells) < 6:
            raise ParityError(f"difference row has {len(cells)} cells, need 6: {cells[:1]}")
        cls, state = cells[3], cells[4].lower()
        if cls not in CLASSES:
            raise ParityError(f"{cells[0]}: class {cls!r} is not one of {CLASSES}")
        if state not in STATES[cls]:
            raise ParityError(f"{cells[0]}: state {state!r} is not allowed for {cls} (one of {STATES[cls]})")
        diffs.append({"id": cells[0], "area": cells[1], "class": cls, "state": state})
    cov = []
    for cells in tables(text, "Area | Evidence for 1.0 | State"):
        if len(cells) < 5:
            raise ParityError(f"coverage row has {len(cells)} cells, need 5: {cells[:1]}")
        state = cells[2].lower()
        if state not in COVERAGE_STATES:
            raise ParityError(f"coverage {cells[0]!r}: state {state!r} is not one of {COVERAGE_STATES}")
        cov.append({"area": cells[0], "state": state})
    checklist, active = [], False
    for line in text.splitlines():
        if line.startswith("#"):
            active = "release checklist" in line.lower()
        elif active and line.lstrip().startswith(("- [x]", "- [ ]")):
            checklist.append({"done": line.lstrip().startswith("- [x]"), "text": line.lstrip()[6:].strip()})
    if not diffs:
        raise ParityError("no difference table found")
    if not cov:
        raise ParityError("no coverage table found")
    return diffs, cov, checklist



def summarise(diffs, cov, checklist):
    """Counts the differences per class and state and lists the open blockers."""
    counts = {c: {} for c in CLASSES}
    for d in diffs:
        counts[d["class"]][d["state"]] = counts[d["class"]].get(d["state"], 0) + 1
    open_blockers = [d["id"] for d in diffs if d["class"] == "Blocker" and d["state"] == "open"]
    open_should = [d["id"] for d in diffs if d["class"] == "Should" and d["state"] == "open"]
    pending = [d["id"] for d in diffs if d["class"] == "Accepted" and d["state"] == "pending"]
    cov_counts = {s: sum(1 for c in cov if c["state"] == s) for s in COVERAGE_STATES}
    cov_not_met = [c["area"] for c in cov if c["state"] != "met"]
    # The last checklist item is the owner's go; it is not a precondition for "ready to ask".
    pre = checklist[:-1] if checklist else []
    check_open = [c["text"] for c in pre if not c["done"]]
    return {
        "counts": counts,
        "open_blockers": open_blockers,
        "open_should": open_should,
        "accepted_pending": pending,
        "list_closed": not (open_blockers or open_should or pending),
        "coverage": cov_counts,
        "coverage_not_met": cov_not_met,
        "coverage_met": not cov_not_met,
        "checklist_total": len(checklist),
        "checklist_open": check_open,
        "ready": not (open_blockers or open_should or pending or cov_not_met or check_open),
    }


def render(s):
    """The summary as readable text."""
    out = ["Parity list (docs/roadmap/parity-1.0.md)", ""]
    for cls in CLASSES:
        parts = ", ".join(f"{n} {st}" for st, n in sorted(s["counts"][cls].items())) or "none"
        out.append(f"{cls:9} {sum(s['counts'][cls].values()):3}  ({parts})")
    out.append("")
    out.append("Open Blockers:   " + (", ".join(s["open_blockers"]) or "none"))
    out.append("Open Should:     " + (", ".join(s["open_should"]) or "none"))
    out.append("Accepted pending owner approval: " + (", ".join(s["accepted_pending"]) or "none"))
    out.append("Parity list closed (C6): " + ("yes" if s["list_closed"] else "NO"))
    out.append("")
    c = s["coverage"]
    out.append(f"Minimum coverage: {c['met']} met, {c['partial']} partial, {c['missing']} missing")
    for a in s["coverage_not_met"]:
        out.append(f"  not met: {a}")
    out.append("")
    done = s["checklist_total"] - len(s["checklist_open"]) - 1  # the last item (owner's go) is excluded
    out.append(f"Release checklist (C7, without the owner's go): {done} of {s['checklist_total'] - 1} done")
    for t in s["checklist_open"]:
        out.append(f"  open: {t}")
    out.append("")
    out.append("Ready for the owner's release decision: " + ("yes" if s["ready"] else "NO"))
    return "\n".join(out)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--file", type=pathlib.Path, default=DEFAULT_FILE, help="the parity list (default: docs/roadmap)")
    ap.add_argument("--json", action="store_true", help="print the summary as JSON")
    args = ap.parse_args(argv)
    try:
        text = args.file.read_text(encoding="utf-8")
        summary = summarise(*parse(text))
    except (OSError, ParityError) as e:
        print(f"parity_status: {args.file}: {e}", file=sys.stderr)
        return 2
    print(json.dumps(summary, indent=2) if args.json else render(summary))
    return 0 if summary["ready"] else 1


if __name__ == "__main__":
    sys.exit(main())
