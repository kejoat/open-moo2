# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Checks that every repair or change known to shift the difficulty is documented (#2405, docs/design/balance.md).

website/src/data/balance.json holds a row for each of them, in English and German; the page play/difficulty is built from it. The mark
`difficulty` in the register (website/src/data/fixes.json) says `shifts`, `same` or `unknown`. Every switch with `shifts` needs
its row and every row its switch with that mark; a switch built from 2026-12-29 on needs one of the three marks. A rule change
(`opt.*`) without an entry in the register needs a row or a place in `looked_at` of balance.json.
Run: py -3 -I scripts/ci/check_balance.py [--verbose]. Exit code 1 lists every fault.
"""
import argparse
import fnmatch
import json
import logging
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_fix_register import REGISTER, REGISTRY, default_of, has_pair, read_registry  # noqa: E402

log = logging.getLogger("balance")

ROWS = "website/src/data/balance.json"
PAGES = ("website/src/content/docs/play/difficulty.mdx", "website/src/content/docs/de/play/difficulty.mdx")
MARKS = ("shifts", "same", "unknown")
YOU = ("easier", "harder", "both")
HOW = ("games", "battles", "test", "model", "reading")
TEXTS = ("does", "effect", "from", "levels", "basis")
FIRST_DAY = "2026-12-29"  # switches built from this day on must say what they do to the difficulty


def check_row(row: dict) -> list[str]:
    """The faults of one row by itself."""
    bad = [f"'{name}' needs a text in English and German" for name in TEXTS if not has_pair(row, name)]
    if row.get("you") not in YOU:
        bad.append(f"'you' must be one of {', '.join(YOU)}, not '{row.get('you')}'")
    if row.get("how") not in HOW:
        bad.append(f"'how' must be one of {', '.join(HOW)}, not '{row.get('how')}'")
    issues = row.get("issues")
    if not issues or not all(isinstance(n, int) for n in issues):
        bad.append("'issues' needs the numbers of the issues with the measurement")
    return bad


def check(rows: list[dict], register: dict, registry: dict[str, dict], looked_at: tuple[str, ...] | list[str] = ()) -> tuple[list[str], list[str]]:
    """Faults and notes: rows against the register's marks and the program's switches."""
    ids = [r["id"] for r in rows]
    entries = {e["id"]: e for e in register["fixes"]}
    bad = [f"{x}: stands in {ROWS} twice" for x in sorted({x for x in ids if ids.count(x) > 1})]
    notes = []
    for row in rows:
        name, entry = row["id"], entries.get(row["id"])
        bad += [f"{name}: {fault}" for fault in check_row(row)]
        if name not in registry:
            # a decided switch of another branch may have its row before it
            if not row.get("coming"):
                bad.append(f"{name}: is no switch of the program; take its row away, or mark it 'coming' when it is on its way")
            elif not has_pair(row, "title"):
                bad.append(f"{name}: a coming switch needs its 'title' in English and German")
            continue
        if row.get("coming"):
            bad.append(f"{name}: is in the program now; take 'coming' out of its row, 'title' too when the register has an entry")
        code = registry[name]
        if default_of(name, code["recommended"])["classic"] == "on":
            bad.append(f"{name}: shifts the difficulty, so it must not be recommended in Classic")
        if entry is None and any(fnmatch.fnmatchcase(name, p) for p in register.get("no_repair", [])):
            # a choice without an entry in the register: its row says name and default itself
            if row.get("title") != {"en": code["en"], "de": code["de"]}:
                bad.append(f"{name}: has no entry in the register, so its row needs the 'title' '{code['en']}' / '{code['de']}'")
            if row.get("recommended") is not code["recommended"]:
                bad.append(f"{name}: has no entry in the register, so its row needs \"recommended\": {str(code['recommended']).lower()}")
        elif entry is None:
            bad.append(f"{name}: needs an entry in {REGISTER} with the mark \"difficulty\": \"shifts\"")
        elif entry.get("difficulty") != "shifts":
            bad.append(f"{name}: has a row, but its entry in {REGISTER} says '{entry.get('difficulty')}' instead of \"difficulty\": \"shifts\"")
    for name, e in entries.items():
        mark = e.get("difficulty")
        if mark is not None and mark not in MARKS:
            bad.append(f"{name}: 'difficulty' must be one of {', '.join(MARKS)}, not '{mark}'")
        elif mark == "shifts" and name not in ids:
            bad.append(f"{name}: shifts the difficulty and has no row in {ROWS}; how to add one: docs/design/balance.md")
        elif mark == "unknown":
            notes.append(f"{name}: nobody has measured yet what it does to the difficulty")
        elif mark is None and e.get("state") == "switch" and str(e.get("built") or "") >= FIRST_DAY and name not in ids:
            bad.append(f"{name}: built on {e['built']} and says nothing about the difficulty ('difficulty': {', '.join(MARKS)}); docs/design/balance.md")
    for name in registry:
        if name not in entries and name not in ids and not any(fnmatch.fnmatchcase(name, p) for p in looked_at):
            bad.append(f"{name}: has no entry in the register; it needs a row in {ROWS} or, when it shifts nothing or the player chooses it, a place in 'looked_at' there")
    return bad, notes


def run(root: Path) -> tuple[list[str], list[str]]:
    """All checks: faults and notes."""
    data = json.loads((root / ROWS).read_text(encoding="utf-8"))
    rows = data["rows"]
    register = json.loads((root / REGISTER).read_text(encoding="utf-8"))
    bad, notes = check(rows, register, read_registry((root / REGISTRY).read_text(encoding="utf-8")), data["looked_at"])
    bad += [f"{page}: does not show the table (<Balance />)" for page in PAGES if "<Balance />" not in (root / page).read_text(encoding="utf-8")]
    log.info("%d rows, %d marks", len(rows), sum("difficulty" in e for e in register["fixes"]))
    return bad, notes


def main() -> int:
    """Command line."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2], help="the repository (tests)")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO if args.verbose else logging.WARNING, format="%(message)s")
    bad, notes = run(args.root)
    for line in notes:
        print(f"note: {line}")
    for line in bad:
        print(f"fault: {line}")
    print(f"{len(bad)} fault(s)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
