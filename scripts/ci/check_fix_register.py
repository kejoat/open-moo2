# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Checks the register of all repairs, website/src/data/fixes.json (docs/design/fix-register.md, #661).

Every `fix.*` switch of the program has a complete entry and every entry with a switch is in the program; name, group and
default agree with the code; an `opt.*` switch has an entry or is named in `no_repair`; issues, decisions, commits and
documents exist; what is not known is listed in `gaps`. With --base REF nothing that stood there may be gone: entries stay,
`history` only gets longer, and a new state or default needs a new line in it.
Run: py -3 -I scripts/ci/check_fix_register.py [--base origin/main] [--fill-commits] [--verbose]. Exit code 1 lists every fault.
"""
import argparse
import datetime
import fnmatch
import json
import logging
import re
import subprocess
import sys
from pathlib import Path

log = logging.getLogger("fix-register")

REGISTER = "website/src/data/fixes.json"
REGISTRY = "src/sim/src/rule_options.cpp"
MENU = "src/ui/src/rules_screen.cpp"
BUGS = "docs/re/original-bugs.md"
STATES = ("switch", "removed", "refuted", "kept", "open")
EVENTS = ("found", "listed", "built", "renamed", "changed", "default", "removed", "refuted", "checked", "decided", "grouped")
PLAY = ("no", "only_then", "yes")
BASIS = ("help", "manual", "program", "patch140", "judgement")
HOW = ("played", "routine", "reading", "patch")
ID = re.compile(r"(?:fix|opt|none)\.[a-z0-9-]+\.[a-z0-9_-]+")
STRING = r'"(?:[^"\\]|\\.)*"'


def read_registry(text: str) -> dict[str, dict]:
    """The switches of the program: id -> recommended, implemented, English and German name."""
    out = {}
    entry = re.compile(rf'\{{"((?:fix|opt)\.[^"]+)",\s*\w,\s*(true|false),\s*(true|false),((?:\s*{STRING},?)+)(?:\s*true)?\s*\}}')
    for m in entry.finditer(text):
        texts = ["".join(s[1:-1] for s in re.findall(STRING, part)) for part in re.split(r'(?<="),', m[4])]
        out[m[1]] = {"held_back": False, "recommended": m[2] == "true", "implemented": m[3] == "true", "en": texts[0], "de": texts[1]}
    held = re.search(r"kHeldBack\{([^}]*)\}", text)  # fixes that the Remake does not recommend either
    for name in re.findall(r'^\s*"([^"]+)"', held[1] if held else "", re.M):
        if name not in out:
            raise ValueError(f"{REGISTRY}: kHeldBack names {name}, which is no switch")
        out[name]["held_back"] = True
    classic = re.search(r"kClassicOnly\{([^}]*)\}", text)  # repairs that the Remake does not offer
    for name in re.findall(r'^\s*"([^"]+)"', classic[1] if classic else "", re.M):
        if name not in out:
            raise ValueError(f"{REGISTRY}: kClassicOnly names {name}, which is no switch")
        out[name]["classic_only"] = True
    start = text.find("kRegistry = std::to_array<RuleOptionDef>({")
    lines = len(re.findall(r'^    \{"', text[start:text.find("\n});", start)], re.M)) if start >= 0 else None
    if lines != len(out):  # an entry that is written in another way was not read
        raise ValueError(f"{REGISTRY}: {len(out)} switches read, the list has {lines}")
    return out


def read_groups(text: str) -> list[dict]:
    """The groups of the rules window: titles and the areas of the ids."""
    start = text.find("kGroups{{")
    end = text.find("\n}};", start)
    if start < 0 or end < 0:
        raise ValueError(f"{MENU}: the list kGroups was not found")
    rows = re.findall(r'\{\{"([^"]+)", "([^"]+)"\}, \{([^}]*)\}\}', text[start + len("kGroups{{"):end])
    return [{"en": en, "de": de, "areas": re.findall(r'"([^"]+)"', areas)} for en, de, areas in rows]


def default_of(option_id: str, recommended: bool, held_back: bool = False, classic_only: bool = False) -> dict:
    """What the two modes switch on at first (sim::preset_options): Classic offers no opt.*."""
    if option_id.startswith("opt."):
        return {"remake": "on" if recommended else "off", "classic": "none"}
    return {"remake": "none" if classic_only else "off" if held_back else "on", "classic": "on" if recommended else "off"}


def is_date(value) -> bool:
    """True for a real day written as 2026-12-24."""
    try:
        return datetime.date.fromisoformat(value).isoformat() == value
    except (TypeError, ValueError):
        return False


def has_pair(holder: dict, name: str) -> bool:
    """True when a text stands there in English and German."""
    value = holder.get(name)
    return isinstance(value, dict) and all(str(value.get(lang) or "").strip() for lang in ("en", "de"))


def check_history(history: list[dict]) -> list[str]:
    """The faults of the lines of a history."""
    bad = []
    for h in history:
        if not is_date(h.get("date")) or h.get("event") not in EVENTS or not isinstance(h.get("issue"), int):
            bad.append(f"history: a line needs a date, an issue and an event ({', '.join(EVENTS)}): {h}")
        noted = h.get("event") in ("changed", "default", "removed", "renamed", "grouped", "decided")
        if ("note" in h or noted) and not has_pair(h, "note"):
            bad.append(f"history: '{h.get('event')}' of {h.get('date')} needs a 'note' in English and German")
    days = [str(h.get("date")) for h in history]
    if days != sorted(days):
        bad.append("history: the lines are not in the order of their days")
    return bad


def check_entry(e: dict, groups: dict[str, dict]) -> list[str]:
    """The faults of one entry by itself: fields, texts in both languages, gaps."""
    bad, state, history = [], e.get("state"), e.get("history") or []
    evidence = e.get("evidence") or {}
    if not ID.fullmatch(e["id"]):
        bad.append("the id has not the form fix|opt|none.<area>.<name>")
    if state not in STATES:
        return [*bad, f"the state '{state}' does not exist ({', '.join(STATES)})"]
    if (state in ("switch", "removed")) == e["id"].startswith("none."):
        bad.append("ids with none. are for faults without a switch, the others for switches")
    # texts; what may be unknown stands in 'gaps'
    texts = ["title", "sees", "when", "right"]
    missing = [name for name, value in (("basis", e.get("basis")), ("evidence.date", evidence.get("date"))) if value is None]
    if state == "switch":
        texts.append("repair")
        if not is_date(e.get("built")):
            bad.append("'built' needs the day of the repair")
    elif e.get("reason") is None:
        missing.append("reason")
    else:
        texts.append("reason")
    bad += [f"'{name}' needs a text in English and German" for name in texts if not has_pair(e, name)]
    # The page prints a reason under "Why no switch": it cannot say there that a switch repairs the fault.
    said = " ".join((e.get("reason") or {}).values()).lower() if "reason" in texts else ""
    if state == "kept" and any(words in said for words in ("by a switch of its own", "von einem eigenen schalter")):
        bad.append("the reason stands under 'Why no switch': name the entry that has the switch instead")
    # evidence
    if evidence.get("mark") == "unknown":
        missing.append("evidence")
    elif evidence.get("mark") not in ("verified", "static"):
        bad.append(f"evidence: the mark '{evidence.get('mark')}' does not exist (verified, static, unknown)")
    elif not evidence.get("how") or not set(evidence["how"]) <= set(HOW):
        bad.append(f"evidence: 'how' needs one or more of {', '.join(HOW)}")
    elif evidence["mark"] == "verified" and not {"played", "routine"} & set(evidence["how"]):
        bad.append("evidence: 'verified' means seen in the running original or in its own routines")
    if evidence.get("date") is not None and not is_date(evidence["date"]):
        bad.append(f"evidence: '{evidence['date']}' is no day")
    if not history:
        missing.append("history")
    if sorted(missing) != sorted(e.get("gaps", [])):
        bad.append(f"'gaps' must name exactly what is not known: {sorted(missing)}")
    if state == "removed" and ("reason" in missing or not any(h.get("event") == "removed" for h in history)):
        bad.append("a removed switch needs a reason and a line 'removed' in its history")
    if e.get("basis") not in (*BASIS, None):
        bad.append(f"the basis '{e['basis']}' does not exist ({', '.join(BASIS)})")
    if e.get("play") not in PLAY:
        bad.append(f"'play' must be one of {', '.join(PLAY)}")
    # the group follows from the area in the id, as in the menu
    if e.get("group") not in groups:
        bad.append(f"the group '{e.get('group')}' does not exist")
    elif not e["id"].startswith("none."):
        area = e["id"].split(".")[1]
        home = next((g for g, v in groups.items() if area in v["areas"]), "other")
        if home != e["group"]:
            bad.append(f"stands in the group '{e['group']}', the menu shows it in '{home}'")
    return bad + check_history(history)


def check_code(register: dict, registry: dict[str, dict], menu: list[dict]) -> list[str]:
    """Where register and program disagree."""
    bad = []
    entries = {e["id"]: e for e in register["fixes"]}
    if [{k: g[k] for k in ("en", "de", "areas")} for g in register["groups"]] != menu:
        bad.append(f"the groups are not those of the rules window ({MENU}, kGroups)")
    for name, code in registry.items():
        left_out = any(fnmatch.fnmatchcase(name, p) for p in register["no_repair"])
        e = entries.get(name)
        if e is None:
            if name.startswith("fix."):
                bad.append(f"{name}: the switch has no entry; how to add one: docs/design/fix-register.md")
            elif not left_out:
                bad.append(f"{name}: needs an entry if it repairs something, else a place in 'no_repair'")
            continue
        if left_out:
            bad.append(f"{name}: has an entry and stands in 'no_repair' too")
        if e.get("state") != "switch":
            bad.append(f"{name}: is a switch of the program, but its state is '{e.get('state')}'")
            continue
        if not code["implemented"]:
            bad.append(f"{name}: the program does not offer the switch yet")
        default = default_of(name, code["recommended"], code.get("held_back", False), code.get("classic_only", False))
        if e.get("default") != default:
            bad.append(f"{name}: the default is {default} in the program, {e.get('default')} here")
        if e.get("title") != {"en": code["en"], "de": code["de"]}:
            bad.append(f"{name}: is called '{code['en']}' / '{code['de']}' in the program")
        if name.startswith("fix.") and code["recommended"] and e.get("play") == "yes":
            bad.append(f"{name}: changes every game, so it must not be recommended in Classic")
    for name, e in entries.items():
        if e.get("state") == "switch" and name not in registry:
            bad.append(f"{name}: is no switch of the program any more; keep the entry, state 'removed', with a reason")
        bad += [f"{name}: '{old}' is a former id and a switch of the program" for old in e.get("former", []) if old in registry]
    return bad


def check_running(register: dict, marks: str) -> list[str]:
    """A switch that can be changed in a running game must not say that it is chosen only before a new one (#1825)."""
    can_change = set(re.findall(r'\{"((?:fix|opt)\.[a-z0-9._-]+)", M::open\}', marks))
    words = {"en": ("before a new game", "running"), "de": ("vor einem neuen Spiel", "laufend")}
    return [f"{e['id']}: says \"{only}\" ({language}), but it can be changed in a running game"
            for e in register["fixes"] if e["id"] in can_change
            for language, (only, running) in words.items()
            for text in ((e.get("repair") or {}).get(language) or "",)
            if only in text and running not in text]


def check_kept(old: dict, new: dict) -> list[str]:
    """What was lost against an older register: entries and history are only added to."""
    bad, now = [], {e["id"]: e for e in new["fixes"]}
    for e in old["fixes"]:
        n = now.get(e["id"]) or next((x for x in new["fixes"] if e["id"] in x.get("former", [])), None)
        if n is None:
            bad.append(f"{e['id']}: the entry is gone; entries stay, also without their switch")
            continue
        before, after = e["history"], n["history"]
        if after[:len(before)] != before:
            bad.append(f"{e['id']}: an old line of the history was changed; only add new ones")
        elif len(after) == len(before) and any(e.get(k) != n.get(k) for k in ("id", "state", "group", "default")):
            bad.append(f"{e['id']}: id, state, group or default changed without a new line in the history")
    return bad


def check_references(root: Path, register: dict, known: list[int]) -> tuple[list[str], list[str]]:
    """Issues, decisions and documents that do not exist; and issues newer than our copy, which are only named."""
    bad, notes = [], []
    decisions = json.loads((root / "website/src/data/decisions.json").read_text(encoding="utf-8"))
    solved = {q["id"] for q in decisions["solved"]}
    bugs = (root / BUGS).read_text(encoding="utf-8")
    for e in register["fixes"]:
        for n in dict.fromkeys([e.get("issue"), *(h.get("issue") for h in e.get("history", []))]):
            if not isinstance(n, int) or (n not in known and n <= max(known)):
                bad.append(f"{e['id']}: the issue '{n}' does not exist")
            elif n not in known:
                notes.append(f"{e['id']}: #{n} is newer than website/src/data/issues.json and was not checked")
        bad += [f"{e['id']}: the decision {h['decision']} does not exist" for h in e.get("history", [])
                if h.get("decision") and h["decision"] not in solved]
        evidence = e.get("evidence") or {}
        if not evidence.get("doc") or not (root / evidence["doc"]).is_file():
            bad.append(f"{e['id']}: the document '{evidence.get('doc')}' does not exist")
        bad += [f"{e['id']}: {BUGS} has no row {ref}" for ref in (evidence.get("ref") or "").split(", ")
                if ref and f"| {ref} |" not in bugs]
    ids = {e["id"] for e in register["fixes"]}
    comparison = json.loads((root / "website/src/data/comparison.json").read_text(encoding="utf-8"))
    for row in (r for g in comparison["groups"] for r in g["rows"]):
        bad += [f"comparison.json, row {row['n']}: '{x}' has no entry in the register" for x in row.get("fixes", []) if x not in ids]
    return bad, notes


def git(root: Path, *args: str) -> subprocess.CompletedProcess:
    """Runs git in the repository."""
    return subprocess.run(["git", "-C", str(root), *args], capture_output=True, text=True, encoding="utf-8", check=False)


def commits_of(e: dict) -> list[str]:
    """Every commit an entry names."""
    return [c for c in dict.fromkeys([e.get("commit"), *(h.get("commit") for h in e.get("history", []))]) if c]


def check_commits(root: Path, register: dict) -> list[str]:
    """Commits that are not part of this branch; nothing is checked in a copy without the history (server runs)."""
    if git(root, "rev-parse", "--is-shallow-repository").stdout.strip() != "false":
        log.info("no git history here: the commits were not checked")
        return []
    used: dict[str, str] = {}
    for e in register["fixes"]:
        for c in commits_of(e):
            used.setdefault(c, e["id"])
    return [f"{name}: the commit {c} is not on this branch" for c, name in used.items()
            if git(root, "merge-base", "--is-ancestor", c, "HEAD").returncode]


def named_in(root: Path, word: str) -> list[str]:
    """The commits whose message holds the word as a whole (a switch's id, or an issue such as #12), the oldest first."""
    whole = re.compile(rf"(?<!\w){re.escape(word)}(?!\w)")
    rows = git(root, "log", "--reverse", "--format=%h%x00%B%x01", "--fixed-strings", f"--grep={word}").stdout.split("\1")
    return [h.strip() for h, _, message in (r.partition("\0") for r in rows) if whole.search(message)]


def adds_switch(root: Path, commit: str, name: str) -> bool:
    """True when the commit brings the switch into the program's list; a changed text of its line does not count."""
    lines = git(root, "show", "--format=", "--unified=0", commit, "--", REGISTRY).stdout.splitlines()
    return any(x.startswith("+") and f'"{name}"' in x for x in lines) and not any(x.startswith("-") and f'"{name}"' in x for x in lines)


def commit_of(root: Path, e: dict) -> tuple[str | None, str]:
    """The commit of a switch, or None and the reason. The message names the switch, or its issue and the diff adds the switch."""
    by_name = named_in(root, e["id"])
    by_issue = named_in(root, f"#{e['issue']}")
    for candidates in (by_name, by_issue):
        adding = [c for c in candidates if adds_switch(root, c, e["id"])]
        if len(adding) == 1:
            return adding[0], ""
        if adding:
            return None, f"several commits add the switch ({', '.join(adding)}): enter the right one by hand"
    if by_name:
        return by_name[0], ""
    if by_issue:
        return None, f"no commit that names #{e['issue']} adds the switch ({', '.join(by_issue)}): enter it by hand"
    return None, f"no commit names the switch or #{e['issue']}"


def fill_commits(root: Path, register: dict) -> tuple[int, list[str]]:
    """Enters the commit of every switch that has none yet; returns how many, and a line for each one that was not found."""
    count, open_ones = 0, []
    for e in register["fixes"]:
        if e.get("state") == "switch" and not e.get("commit"):
            found, why = commit_of(root, e)
            if found:
                e["commit"], count = found, count + 1
            else:
                open_ones.append(f"{e['id']}: {why}")
    (root / REGISTER).write_text(json.dumps(register, ensure_ascii=False, indent="\t") + "\n", encoding="utf-8", newline="\n")
    return count, open_ones


def run(root: Path, base: str | None) -> tuple[list[str], list[str]]:
    """All checks: faults and notes."""
    register = json.loads((root / REGISTER).read_text(encoding="utf-8"))
    groups = {g["id"]: g for g in register["groups"]}
    ids = [e["id"] for e in register["fixes"]]
    bad = [f"{x}: stands in the register twice" for x in sorted({x for x in ids if ids.count(x) > 1})]
    bad += [f"{e['id']}: {fault}" for e in register["fixes"] for fault in check_entry(e, groups)]
    bad += check_code(register, read_registry((root / REGISTRY).read_text(encoding="utf-8")),
                      read_groups((root / MENU).read_text(encoding="utf-8")))
    bad += check_running(register, (root / "src/sim/src/running_rules.cpp").read_text(encoding="utf-8"))
    known = [i["n"] for i in json.loads((root / "website/src/data/issues.json").read_text(encoding="utf-8"))["issues"]]
    wrong, notes = check_references(root, register, known)
    bad += wrong + check_commits(root, register)
    notes += [f"{e['id']}: no commit yet; --fill-commits enters it after the merge" for e in register["fixes"]
              if e.get("state") == "switch" and not e.get("commit")]
    if base:
        if git(root, "rev-parse", "--verify", "-q", f"{base}^{{commit}}").returncode:
            bad.append(f"--base: {base} is not known here")
        elif (old := git(root, "show", f"{base}:{REGISTER}")).returncode == 0:
            bad += check_kept(json.loads(old.stdout), register)
        else:
            notes.append(f"{base} has no register yet: nothing to compare with")
    return bad, notes


def main() -> int:
    """Command line."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2], help="repository (default: this one)")
    parser.add_argument("--base", help="commit whose entries and history must still be there, for example origin/main")
    parser.add_argument("--fill-commits", action="store_true", help="enter missing commits, found by the id or the issue in their message")
    parser.add_argument("--verbose", action="store_true", help="say what was left out")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO if args.verbose else logging.WARNING, format="%(message)s")
    if args.fill_commits:
        count, open_ones = fill_commits(args.root, json.loads((args.root / REGISTER).read_text(encoding="utf-8")))
        for line in [*(f"not entered: {x}" for x in open_ones), f"{count} commit(s) entered"]:
            print(line)
    bad, notes = run(args.root, args.base)
    for line in [f"note: {n}" for n in notes] + bad:
        print(line)
    entries = json.loads((args.root / REGISTER).read_text(encoding="utf-8"))["fixes"]
    print(f"fix register: {len(entries)} entries, {sum('gaps' in e for e in entries)} with gaps, {len(bad)} fault(s)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
