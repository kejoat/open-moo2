#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Measures whether our repairs and rules change the difficulty against the original (#2069, docs/tools/balance.md).

It lets a program of ours (the hidden test "[.balance]", tests/app/balance_games_test.cpp) play many whole games, each
under several sets of rules, and compares them game by game. Needs the player's data, so it runs on the owner's PC
only, through local/tmp/heavy.py.

  balance.py batch DIR --program openmoo2_tests.exe [--before DIR2]            the one command for a batch: plays the sum, says
                                                                               what changed since the batch before, guards
  balance.py run DIR --program openmoo2_tests.exe --plan groups --games 600    plays a plan (a second call goes on)
  balance.py report DIR [--base O --arm R]                                     differences in percent with their 95 % range
  balance.py report DIR --other DIR2 --base R --arm R                          the same arm of two programs
  balance.py keep DIR --batch 154                                              adds our own numbers to docs/tools/balance.json
  balance.py guard [DIR]                                                       exit code 1 when the sum leaves the limit

Plans: sum (O original, R recommended), chance (R, and D: R with other luck), groups (O and one arm for each group of
switches), switches GROUP (O and one arm for each switch of the group), without (R and one
arm less each group).
"""
import argparse
import concurrent.futures
import json
import logging
import math
import random
import re
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

LOG = logging.getLogger("balance")
ROOT = Path(__file__).resolve().parents[2]
TURNS = (50, 100, 150, 200, 250, 300)
LIMIT = 2.0  # percent (owner, 2026-12-28)

# Which switches belong together; the first start of an id that fits counts.
GROUPS = [
    ("computer", ("fix.ai.", "fix.design.", "fix.research.ai_")),
    ("map", ("fix.galaxy.", "fix.specials.", "opt.galaxy.", "opt.newgame.room_for_ships")),
    ("start", ("fix.newgame.", "opt.newgame.", "fix.research.first_turn_points")),
    ("economy", ("fix.colony.", "fix.economy.", "fix.turn.", "fix.research.", "fix.fleets.", "opt.research.", "opt.turn.")),
    ("diplomacy", ("fix.diplomacy.", "opt.council.")),
    ("battles", ("fix.combat.", "opt.combat.", "opt.tech.")),
    ("events", ("fix.events.", "fix.invaders.", "opt.events.")),
    ("leaders", ("fix.leaders.",)),
    ("screens", ("fix.ui.", "fix.popup.", "opt.ui.", "opt.view.")),
]
# What an "at" line holds after the empire's number.
FIELDS = ("alive", "people", "colonies", "outposts", "food", "industry", "research", "gross", "income", "techs",
          "tech_worth", "warships", "hulls", "strength", "money", "wars",
          "booked", "paid_back", "trading")
SO_FAR = ("first_attack", "attacks", "taken", "razed", "battles", "changed_hands")


def group_of(switch):
    """The group a switch belongs to."""
    for name, starts in GROUPS:
        if switch.startswith(starts):
            return name
    return "other"


def recommended(text):
    """The switches of the Remake's "Recommended", read from the text of rule_options.cpp."""
    def listed(name):
        body = re.search(name + r"\{(.*?)\n\};", text, re.S)
        if body is None:
            raise SystemExit(f"rule_options.cpp has no list {name}: the reader of balance.py must follow it")
        return set(re.findall(r'"((?:fix|opt)\.[a-z0-9_.-]+)"', body.group(1)))
    out = listed("kHeldBack") | listed("kClassicOnly")
    found = re.findall(r'\{"((?:fix|opt)\.[a-z0-9_.-]+)",\s*([FO]),\s*(true|false),\s*(true|false)', text)
    if len(found) < 100:
        raise SystemExit(f"only {len(found)} switches found in rule_options.cpp: the reader of balance.py must follow it")
    return sorted(i for i, kind, flag, ready in found if ready == "true" and i not in out and (kind == "F" or flag == "true"))


def arms_of(plan, switches, group=None):
    """The arms of a plan as the program reads them."""
    by_group = defaultdict(list)
    for s in switches:
        by_group[group_of(s)].append(s)

    def on(ids):
        return "".join(",+" + i for i in ids)
    if plan == "sum":
        return ["O=none", "R=rec"]
    if plan == "chance":
        return ["R=rec", "D=rec,dice"]
    if plan == "groups":
        return ["O=none"] + [f"{g}=none{on(ids)}" for g, ids in sorted(by_group.items())]
    if plan == "without":
        return ["R=rec"] + [f"{g}=rec{on(ids).replace('+', '-')}" for g, ids in sorted(by_group.items())]
    if plan == "switches":
        if not by_group.get(group):
            raise SystemExit(f"no recommended switch in the group {group!r}; groups: {', '.join(sorted(by_group))}")
        return ["O=none"] + [f"{i}=none,+{i}" for i in by_group[group]]
    raise SystemExit(f"unknown plan {plan!r}")


def game(number, turns):
    """The settings of game NUMBER: always the same, every level, size and kind of battle equally often."""
    dice = random.Random(number * 7919 + 2069)
    level, tactical, person = number % 5, number // 5 % 2 == 1, number // 10 % 2 == 1
    size = number // 20 % 4
    most = (5, 7, 8, 8)[size]
    empires = dice.randint(2, most)
    flags = [f for f, yes in (("tactical", tactical), ("person", person)) if yes]
    if size == 3 and dice.random() < 0.25:  # beyond the original: up to 13 empires with more stars
        empires = dice.randint(9, 13)
        flags.append("opt.galaxy.half_more_stars")
    return f"g{number} {empires} {size} {level} {200000 + number} {turns} {','.join(flags) or '-'}"


def play(args):
    """Plays the games that are not there yet, several programs side by side."""
    folder = Path(args.dir).resolve()
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "temp").mkdir(exist_ok=True)
    source = Path(args.source or ROOT) / "src/sim/src/rule_options.cpp"
    arms = args.arm_list or arms_of(args.plan, recommended(source.read_text(encoding="utf-8")), args.group)
    known = folder / "arms.txt"
    if known.exists() and known.read_text(encoding="utf-8").split() != arms:
        raise SystemExit(f"{folder} holds games of other arms: take another folder")
    known.write_text("\n".join(arms) + "\n", encoding="utf-8")
    done = {w[1] for f in folder.glob("*.out") for w in map(str.split, f.read_text(encoding="utf-8").splitlines()) if w[:1] == ["done"]}
    wanted = [n for n in range(args.first, args.first + args.games) if f"g{n}" not in done]
    if args.only:
        wanted = [n for n in wanted if ("person" in game(n, 1)) == (args.only == "person")]
    print(f"{len(done)} games there, {len(wanted)} to play, {len(arms)} arms", flush=True)

    def one(number):
        lines = folder / f"g{number}.job"
        out = folder / f"g{number}.out"
        out.unlink(missing_ok=True)
        lines.write_text(game(number, args.turns) + " " + " ".join(arms) + "\n", encoding="utf-8")
        # Only what the program needs: nothing of this PC's other settings.
        child = {"SystemRoot": "C:/Windows", "TEMP": str(folder / "temp"), "TMP": str(folder / "temp"),
                 "SDL_VIDEODRIVER": "dummy", "SDL_AUDIODRIVER": "dummy", "MOO2_LBX_DIR": args.data,
                 "OPENMOO2_BALANCE": f"{lines.as_posix()} {out.as_posix()}"}
        run = subprocess.run([args.program, "[.balance]"], env=child, capture_output=True, text=True, errors="replace",
                             creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), check=False)
        lines.unlink(missing_ok=True)
        if run.returncode:
            (folder / f"g{number}.err").write_text(run.stdout[-5000:] + run.stderr[-2000:], encoding="utf-8")
            LOG.warning("game %d ended with code %d, see g%d.err", number, run.returncode, number)
        return run.returncode
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        codes = list(pool.map(one, wanted))
    print(f"{len(codes)} games played, {sum(c != 0 for c in codes)} with an error")
    return 1 if any(codes) else 0


def read(folder):
    """{game: (settings, {arm: {turn: ([empire's fields], so far)}})} of the complete games of one folder or several,
    with commas between them."""
    games = {}
    for f in sorted(f for one in str(folder).split(",") for f in Path(one).glob("*.out")):
        arms = defaultdict(lambda: defaultdict(lambda: [{}, {}]))
        name, text = f.stem, f.read_text(encoding="utf-8")
        if not text.endswith(f"done {name}\n"):
            continue  # still being played, or stopped in the middle
        for w in map(str.split, text.splitlines()):
            if w[0] == "at":
                arms[w[2]][int(w[3])][0][int(w[4])] = dict(zip(FIELDS, map(int, w[5:])))
            elif w[0] == "so-far":
                arms[w[2]][int(w[3])][1] = dict(zip(SO_FAR, map(int, w[4:])))
        if arms:
            games[name] = (game(int(name[1:]), 300).split(), arms)
    return games


def measures(look, person):
    """The numbers of one look at one game: per computer empire of the start, and what the person feels."""
    empires, so_far = look
    rivals = [e for p, e in empires.items() if not (person and p == 0)]
    n = len(rivals)
    out = {k: sum(e[k] for e in rivals if e["alive"]) / n for k in FIELDS if k != "alive" and k in rivals[0]}
    out["living"] = sum(e["alive"] for e in rivals) / n
    out["largest"] = max(e["people"] if e["alive"] else 0 for e in rivals)
    out["battles"] = so_far["battles"] / n
    out["changed_hands"] = so_far["changed_hands"] / n
    if person:
        me = empires[0]
        for k in ("people", "colonies", "industry", "research", "techs", "strength"):
            out["person_" + k] = me[k] if me["alive"] else 0
        out["person_lives"] = me["alive"]
        out["person_attacks"] = so_far["attacks"]
        out["person_taken"] = so_far["taken"]
        out["person_attacked"] = 1 if so_far["first_attack"] else 0
    return out


def difference(pairs):
    """Ratio of the sums in percent, half of its 95 % range, and the mean of the first arm."""
    n = len(pairs)
    a, b = sum(p[0] for p in pairs) / n, sum(p[1] for p in pairs) / n
    if n < 2 or a <= 0:
        return None
    r = b / a
    spread = math.sqrt(sum((y - r * x) ** 2 for x, y in pairs) / (n - 1) / n) / a
    return (r - 1) * 100, 196 * spread, a


def compare(base, arm, base_name, arm_name, chosen=lambda s: True):
    """{(kind, measure, turn): (percent, range, mean, games)} over the games both have."""
    pairs = defaultdict(list)
    for name in base.keys() & arm.keys():
        settings, arms = base[name]
        other = arm[name][1]
        if base_name not in arms or arm_name not in other or not chosen(settings):
            continue
        person = "person" in settings[6]
        for t in TURNS:
            if len(arms[base_name][t][0]) and len(other[arm_name][t][0]):
                x, y = measures(arms[base_name][t], person), measures(other[arm_name][t], person)
                for k in x.keys() & y.keys():
                    pairs["person" if person else "computer", k, t].append((x[k], y[k]))
                    if not k.startswith("person_"):
                        pairs["all", k, t].append((x[k], y[k]))
    return {k: (*d, len(v)) for k, v in pairs.items() if (d := difference(v)) is not None}


def table(result, kind, keys):
    """The rows of a report; a star marks what chance does not explain."""
    lines = [f"{'':<18}" + "".join(f"{'T' + str(t):>21}" for t in TURNS)]
    for k in keys:
        row = f"{k:<18}"
        for t in TURNS:
            d = result.get((kind, k, t))
            row += f"{'-':>21}" if d is None else f"{d[0]:+7.1f}{'*' if abs(d[0]) > d[1] else ' '}+-{d[1]:4.1f} {'(%.4g)' % d[2]:>6}"
        lines.append(row)
    return "\n".join(lines)


ALL = ("people", "colonies", "industry", "research", "gross", "income", "techs", "tech_worth", "warships", "hulls", "strength",
       "money", "wars", "living", "largest", "battles", "changed_hands",
       "booked", "paid_back", "trading")
PERSON = ("person_people", "person_colonies", "person_industry", "person_research", "person_techs", "person_strength", "person_lives",
          "person_attacked", "person_attacks", "person_taken")


def report(args):
    """Prints the differences between two arms."""
    base = read(args.dir)
    other = read(args.other) if args.other else base
    chosen = {}
    for part in args.only_games or []:
        key, _, value = part.partition("=")
        chosen[{"empires": 1, "size": 2, "level": 3}[key]] = value.split(",")
    def fits(s):
        return all(s[i] in v for i, v in chosen.items())
    names = args.arm or [a for a in next(iter(other.values()))[1] if a != args.base or args.other]
    for name in names:
        d = compare(base, other, args.base, name, fits)
        n = max((v[3] for v in d.values()), default=0)
        print(f"== {args.base} -> {name}: {n} games at most (percent, * = more than chance gives in 19 of 20)")
        if args.short:
            keys = ("people", "industry", "research", "techs", "strength")
            print(table(d, "all", keys))
            continue
        print(table(d, "all", ALL))
        print(table(d, "person", PERSON))
    return 0


# What the guard looks at: the size and the work of the computer empires, and what the person feels.
KEPT_TOO = ("money", "strength", "largest", "person_colonies", "person_attacks", "person_attacked")
GUARDED = tuple(("all", k) for k in ("people", "colonies", "industry", "research", "techs", "hulls")) + (
    ("person", "person_people"), ("person", "person_lives"), ("person", "person_taken"))
KEPT = ROOT / "docs/tools/balance.json"
FEWEST = 100  # a thing that happened less often than this in all games together tells nothing


def verdict(percent, spread, accepted=0.0, limit=LIMIT):
    """outside: surely beyond the limit; inside: surely within; open: too few games to tell."""
    off = abs(percent - accepted)
    return "outside" if off - spread > limit else "inside" if off + spread <= limit else "open"


def numbers(folder, arm="R"):
    """The differences of the sum of all switches as they are kept: measure -> turn -> [percent, range, games]."""
    games = read(folder)
    out = defaultdict(dict)
    for (kind, k, t), d in sorted(compare(games, games, "O", arm).items()):
        if d[2] * d[3] < FEWEST:
            continue
        if (kind, k) in GUARDED or k in KEPT_TOO and (kind == "all" or k.startswith("person_")):
            out[f"{kind}.{k}"][str(t)] = [round(d[0], 1), round(d[1], 1), d[3]]
    return dict(out)


def keep(args):
    """Adds the numbers of a batch to the file in the repository, with the switches they were measured with."""
    file = Path(args.file)
    kept = json.loads(file.read_text(encoding="utf-8")) if file.exists() else {"accepted": {}, "batches": {}}
    source = Path(args.source or ROOT) / "src/sim/src/rule_options.cpp"
    kept["batches"][args.batch] = {"switches": " ".join(recommended(source.read_text(encoding="utf-8"))), "sum": numbers(args.dir)}
    text = json.dumps(kept, indent=1, ensure_ascii=False)
    text = re.sub(r"\[\s*(-?[\d.]+),\s*(-?[\d.]+),\s*(\d+)\s*\]", r"[\1, \2, \3]", text)  # one number of the table a line
    file.write_text(text + "\n", encoding="utf-8", newline="\n")
    print(f"batch {args.batch} written to {file}")
    return 0


def guard(args):
    """Says where the sum of all recommended switches leaves the limit, and which switches nobody has measured yet."""
    kept = json.loads(Path(args.file).read_text(encoding="utf-8"))
    last = kept["batches"][max(kept["batches"], key=lambda b: [int(x) for x in re.findall(r"\d+", b)])]
    found = numbers(args.dir) if args.dir else last["sum"]
    bad, unsure = 0, []
    for kind, k in GUARDED:
        for turn, (percent, spread, games) in found.get(f"{kind}.{k}", {}).items():
            accepted = kept["accepted"].get(k, {}).get(turn, 0.0)
            what = verdict(percent, spread, accepted)
            bad += what == "outside"
            if what == "open":
                unsure.append(f"{k} {turn} ({percent:+.1f} +-{spread:.1f})")
            if what == "outside":
                print(f"{what:<8} {k} turn {turn}: {percent:+.1f} +-{spread:.1f} percent, accepted {accepted:+.1f}, {games} games")
    source = Path(args.source or ROOT) / "src/sim/src/rule_options.cpp"
    now = set(recommended(source.read_text(encoding="utf-8")))
    before = set(last["switches"].split())
    new, gone = sorted(now - before), sorted(before - now)
    if new or gone:
        print(f"not measured yet: new {', '.join(new) or 'none'}; gone {', '.join(gone) or 'none'}")
    if unsure:
        print("cannot be told with so few games: " + ", ".join(unsure))
    print(f"{bad} number(s) outside the limit of {LIMIT} percent")
    return 1 if bad else 0


def batch(args):
    """Plays the sum of a batch, compares it with the batch before and guards it."""
    args.plan, args.group, args.arm_list, args.first, args.turns, args.only = "sum", None, None, 0, 300, None
    failed = play(args)
    games = read(args.dir)
    print("== original -> recommended")
    result = compare(games, games, "O", "R")
    print(table(result, "all", ALL))
    print(table(result, "person", PERSON))
    if args.before:
        print("== recommended of the batch before -> recommended now (the same games, so small changes show)")
        result = compare(read(args.before), games, "R", "R")
        print(table(result, "all", ALL))
        print(table(result, "person", PERSON))
    return max(guard(args), failed)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--verbose", action="store_true")
    sub = p.add_subparsers(dest="what", required=True)
    r = sub.add_parser("run")
    r.add_argument("dir")
    r.add_argument("--program", required=True, help="openmoo2_tests.exe of the version to measure")
    r.add_argument("--data", default=str(ROOT / "original/install/1.31-en"), help="folder of the player's data")
    r.add_argument("--source", help="source folder of that program (for its list of switches)")
    r.add_argument("--plan", default="sum")
    r.add_argument("--group", help="for the plan switches")
    r.add_argument("--arm-list", nargs="+", help="arms of your own instead of a plan")
    r.add_argument("--games", type=int, default=400)
    r.add_argument("--first", type=int, default=0)
    r.add_argument("--turns", type=int, default=300)
    r.add_argument("--jobs", type=int, default=6)
    r.add_argument("--only", choices=("person", "computer"))
    r.set_defaults(run=play)
    b = sub.add_parser("batch")
    b.add_argument("dir")
    b.add_argument("--program", required=True, help="openmoo2_tests.exe of the batch")
    b.add_argument("--before", help="folder of the batch before")
    b.add_argument("--data", default=str(ROOT / "original/install/1.31-en"), help="folder of the player's data")
    b.add_argument("--source", help="source folder of that program (for its list of switches)")
    b.add_argument("--games", type=int, default=1200)
    b.add_argument("--jobs", type=int, default=8)
    b.add_argument("--file", default=str(KEPT))
    b.set_defaults(run=batch)
    s = sub.add_parser("report")
    s.add_argument("dir")
    s.add_argument("--other")
    s.add_argument("--base", default="O")
    s.add_argument("--arm", action="append")
    s.add_argument("--short", action="store_true")
    s.add_argument("--only-games", nargs="+", help="empires=2,3 size=0 level=4")
    s.set_defaults(run=report)
    for name, what in (("keep", keep), ("guard", guard)):
        k = sub.add_parser(name)
        k.add_argument("dir", nargs=None if name == "keep" else "?")
        k.add_argument("--file", default=str(KEPT))
        k.add_argument("--source", help="source folder the switches are read from")
        if name == "keep":
            k.add_argument("--batch", required=True)
        k.set_defaults(run=what)
    args = p.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")
    return args.run(args)


if __name__ == "__main__":
    sys.exit(main())
