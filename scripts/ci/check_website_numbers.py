# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI check: the numbers on the website's rules pages are those of our rule tables, in English and German (#2098).

Compared with data/rules/classic-1.31: hit table and bonuses of beams, hulls, computers and shields, ranges, industry, food,
pollution and buying prices, building upkeep surcharge, population limits, research costs, leader ranks and ground troops.
The pages "Classic and Remake" and "Bug fixes" take the repairs that "Recommended" leaves out from the register
(website/src/components/HeldBack.astro); this check refuses a page that does not.
A table or sentence that is not found is a fault too, so a changed page does not drop out of the check unseen.

Not compared: the labels of the rows, except the distances in cells, the hull sizes and the ranks (a climate or a planet
size in the wrong row stays unseen); a second number in a cell of a column; upkeep that stands in no rule table, the
example prices of buying, growth, morale, skills, research sources, the worked examples and the other pages.
Run: py -3 -I scripts/ci/check_website_numbers.py [--verbose]. Exit code 1 lists every fault.
"""
import argparse
import logging
import re
import sys
from pathlib import Path

log = logging.getLogger("website-numbers")

RULES = "data/rules/classic-1.31"
DOCS = "website/src/content/docs"
LANGUAGES = ("", "de/")  # the folders of the English and German pages
# A shot needs 40 or more and at most 95, so the distance never costs more than the difference (combat_damage.cpp).
NEAR_BY, MOST_NEEDED = 40, 95
UNLIMITED = 255  # parsecs of the last fuel cell


def read_tables(folder: Path) -> dict[str, list[list[int]]]:
    """All tables and single values of the rule files: name -> rows of numbers."""
    out: dict[str, list[list[int]]] = {}
    for path in sorted(folder.glob("*.rules")):
        name, width, numbers = None, 0, []
        for line in path.read_text(encoding="utf-8").splitlines():
            words = line.split("#")[0].split()
            if not words:
                continue
            if words[0] == "table":
                name, rows, width, numbers = words[1], int(words[2]), int(words[3]), []
                out[name] = [[] for _ in range(rows)]
            elif words[0] == "value":
                out[words[1]] = [[int(words[2])]]
            elif name and re.fullmatch(r"-?\d+", words[0]):
                numbers += [int(w) for w in words]
                out[name] = [numbers[i:i + width] for i in range(0, width * len(out[name]), width)]
    return out


def numbers_in(text: str) -> list[int]:
    """Every number of a cell or a sentence."""
    return [int(n) for n in re.findall(r"\d+", text)]


def markdown_tables(text: str) -> list[tuple[str, list[list[str]]]]:
    """The tables of a page: the first header cell and the rows below the line of dashes."""
    out, block = [], []
    for line in text.splitlines() + [""]:
        if line.strip().startswith("|"):
            block.append([c.strip() for c in line.strip().strip("|").split("|")])
        elif block:
            out.append((block[0][0], block[2:]))
            block = []
    return out


class Page:
    """One rules page in one language; collects what is wrong on it."""

    def __init__(self, root: Path, name: str, faults: list[str]):
        self.name = f"{DOCS}/{name}"
        self.text = (root / self.name).read_text(encoding="utf-8")
        self.tables = markdown_tables(self.text)
        self.faults = faults

    def same(self, what: str, said, is_: object) -> None:
        """Notes a fault when the page says something else than the rules."""
        log.debug("%s: %s %s", self.name, what, said)
        if said != is_:
            self.faults.append(f"{self.name}: {what}: the page says {said}, the rules say {is_}")

    def table(self, *heads: str) -> list[list[str]]:
        """The rows of the table whose first header cell is one of `heads` (English, German)."""
        for head, rows in self.tables:
            if head in heads:
                return rows
        self.faults.append(f"{self.name}: no table '{heads[0]}' / '{heads[-1]}'")
        return []

    def row(self, rows: list[list[str]], *starts: str) -> list[str]:
        """The row whose first cell begins with one of `starts`."""
        for r in rows:
            if r[0].startswith(starts):
                return r
        self.faults.append(f"{self.name}: no row '{starts[0]}' / '{starts[-1]}'")
        return [""] * 9  # as many cells as any check asks for

    def column(self, what: str, rows: list[list[str]], at: int, expected: list[int]) -> None:
        """The first number of one column, row by row."""
        cells = [r[at] if at < len(r) else "" for r in rows]  # a row with too few cells is a fault, not a crash
        self.same(what, [(numbers_in(c) or [None])[0] for c in cells], expected)

    def sentence(self, what: str, pattern: str, expected: list[int]) -> None:
        """The numbers of the first line that matches."""
        found = re.search(pattern, self.text, re.M)
        self.same(what, numbers_in(found[0]) if found else "nothing", expected)


def space_battle(page: Page, t: dict) -> None:
    """The hit table and the bonuses of attack and defence."""
    rows = page.table("Distance in cells", "Entfernung in Feldern")
    bands = range(1, 9)  # the first row is bands 0 and 1: up to 3 cells
    cells = [[3], *([3 * b - 2, 3 * b] for b in range(2, 8)), [22]]
    page.same("distance, cells", [numbers_in(r[0]) for r in rows], cells)
    page.column("distance, harder by", rows, 1, [min(-t["combat.range_to_hit"][0][b], MOST_NEEDED - NEAR_BY) for b in bands])
    page.column("distance, damage", rows, 2, [100 + t["combat.range_damage"][0][b] for b in bands])
    crew = t["combat.crew"]
    attack = page.table("Adds to attack", "Erhöht den Angriff")
    computer = t["combat.computer_attack"][0]
    page.same("computer bonus", numbers_in(page.row(attack, "Computer")[1]), [computer[1], computer[-1]])
    page.same("crew, attack", numbers_in(page.row(attack, "Crew", "Mannschaft")[1]), [r[1] for r in crew])
    defence = page.table("Adds to defence", "Erhöht die Abwehr")
    page.same("crew, defence", numbers_in(page.row(defence, "Crew", "Mannschaft")[1]), [r[2] for r in crew])


def ships(page: Page, t: dict) -> None:
    """Hulls, what computers and shields cost, speed and range."""
    hulls = t["design.hull"][:6]
    rows = page.table("Size", "Größe")
    page.column("hull sizes", rows, 0, list(range(1, 7)))
    for at, what, column in ((1, "hull cost", 0), (2, "hull space", 1), (3, "hull hit points", 2)):
        page.column(what, rows, at, [h[column] for h in hulls])
    parts = page.table("Part", "Teil")
    computers = [r[1:7] for r in t["design.computer"][1:]]
    shields = t["design.shield"][1:]
    page.same("computers cost the same", all(c == computers[0] for c in computers), True)
    page.same("computer cost", numbers_in(page.row(parts, "Computer")[1]), computers[0])
    page.same("shields cost the same", all(s[1:13] == shields[0][1:13] for s in shields), True)
    shield = page.row(parts, "Shield", "Schild")
    page.same("shield cost", numbers_in(shield[1]), shields[0][7:13])
    page.same("shield space", numbers_in(shield[2]), shields[0][1:7])
    speeds = [r[1] for r in t["movement.drive"]]
    page.sentence("parsecs a turn", r"^- \*\*(On the map|Auf der Karte):\*\* \d+ \w+ \d+", [min(speeds), max(speeds)])
    travel = page.table("Rule", "Regel")
    ranges = [r[1] for r in t["movement.fuel_cell"] if r[1] != UNLIMITED]
    page.same("range", numbers_in(page.row(travel, "Range", "Reichweite")[1]), ranges)


def colonies(page: Page, t: dict) -> None:
    """Food, industry, pollution, upkeep surcharge and the price of buying."""
    food = t["economy.climate_food"][0]
    # The climates of each row, as planet types of the rules.
    rows = page.table("Climate", "Klima")
    page.column("food", rows, 1, [food[0], food[3], food[5], food[9]])
    for climates in ((0, 1, 2), (3, 4, 7), (5, 6, 8), (9,)):
        page.same(f"food of the climates {climates}", len({food[c] for c in climates}), 1)
    page.column("industry", page.table("Minerals", "Mineralien"), 1, t["economy.mineral_industry"][0])
    page.column("pollution", page.table("Planet size", "Planetengröße"), 1, t["economy.pollution_tolerance"][0])
    surcharge = t["economy.maintenance_percent"][0]
    page.same("radiated as desert", surcharge[1], surcharge[3])
    cost = page.table("Cost", "Ausgabe")
    page.same("upkeep surcharge", numbers_in(page.row(cost, "Buildings", "Gebäude")[1]), surcharge[:2])
    page.column("price of a point", page.table("Part of the item", "Teil des Auftrags"), 1, t["economy.buy_rate"][0][::-1])


def population(page: Page, t: dict) -> None:
    """The base of each planet size and the percentage of each climate."""
    page.column("population base", page.table("Size", "Größe"), 1, t["economy.size_pop_base"][0])
    percent = t["economy.climate_pop_percent"][0]
    rows = page.table("Climate", "Klima")
    page.column("climate percentage", rows, 1, [percent[0], percent[6], percent[7], percent[8], percent[9]])
    page.same("one percentage for the six poor climates", len(set(percent[:6])), 1)


def research(page: Page, t: dict) -> None:
    """The costs of the projects and of the repeatable ones."""
    fields = t["research.field"]
    costs = sorted({f[0] for f in fields if f[0] > 0})
    page.sentence("project costs", r"^50, 80, .*\.$", costs)
    repeat = {f[0] for f in fields[75:]}
    page.same("repeatable projects cost the same", len(repeat), 1)
    page.sentence("repeatable project", r"(It costs|Es kostet) .*?\d+ .*?\d+", [min(repeat), t["research.hyper_step"][0][0]])


def leaders(page: Page, t: dict) -> None:
    """The points of each rank."""
    rows = page.table("Rank", "Rang")
    page.column("ranks", rows, 0, list(range(1, 7)))
    page.column("points of a rank", rows, 1, t["leaders.level_start"][0])


def ground_battle(page: Page, t: dict) -> None:
    """Armour, rifles and the shield of soldiers."""
    rows = page.table("Adds to strength", "Erhöht die Stärke")
    armour = [r[2] for r in t["ground.armour"]]
    steps = {b - a for a, b in zip(armour, armour[1:])}
    page.same("armour levels", numbers_in(page.row(rows, "Armour", "Panzerung", "Rüstung")[1]), sorted(steps))
    page.same("rifles", numbers_in(page.row(rows, "Rifle", "Gewehr")[1]), [r[2] for r in t["ground.rifle"][1:]])
    page.same("shield", numbers_in(page.row(rows, "Shield", "Schild", "Schutzschild")[1]), [t["ground.shield"][1][2]])


CHECKS = (("space-battle", space_battle), ("ships", ships), ("colonies", colonies), ("population", population),
          ("research", research), ("leaders", leaders), ("ground-battle", ground_battle))


def held_back_pages(root: Path) -> list[str]:
    """The pages that name the repairs "Recommended" leaves out, and do it by hand."""
    bad = []
    for language in LANGUAGES:
        for name in ("remake/modes.mdx", "remake/bug-fixes.mdx"):
            text = (root / DOCS / language / name).read_text(encoding="utf-8")
            if "import HeldBack " not in text or text.count("<HeldBack ") < 2:  # each page needs it twice
                bad.append(f"{DOCS}/{language}{name}: the repairs that are left out must come from <HeldBack />")
    return bad


def check(root: Path) -> list[str]:
    """All faults of the pages below `root`."""
    tables = read_tables(root / RULES)
    faults: list[str] = []
    for language in LANGUAGES:
        for name, compare in CHECKS:
            compare(Page(root, f"{language}rules/{name}.mdx", faults), tables)
    return faults + held_back_pages(root)


def main() -> int:
    """Command line."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--verbose", action="store_true", help="every number that was compared")
    args = parser.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")
    faults = check(Path(__file__).resolve().parents[2])
    for fault in faults:
        log.error(fault)
    log.info("%d fault(s) in the numbers of the website", len(faults))
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main())
