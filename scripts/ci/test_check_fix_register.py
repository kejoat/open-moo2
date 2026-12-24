# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of check_fix_register.py: the register of this repository is complete, and each kind of fault is found."""
import copy
import json
import subprocess
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_fix_register as reg  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
CODE = '''constexpr std::array<RuleOptionDef, 2> kRegistry{{
    {"fix.ui.one", F, true, true, "One", "Eins",
     "1.31: a. "
     "Fix: b.", "1.31: \\"a\\". Fix: b."},
    {"opt.galaxy.two", O, false, true, "Two "
     "things", "Zwei", "x", "y"},
}};'''
MENU = '''constexpr std::array<Group, 2> kGroups{{
    {{"Screens", "Bildschirme"}, {"ui", "popup"}},
    {{"Other", "Weiteres"}, {}},
}};'''
GROUPS = [{"id": "screens", "en": "Screens", "de": "Bildschirme", "areas": ["ui", "popup"]},
          {"id": "other", "en": "Other", "de": "Weiteres", "areas": []}]


def text(x: str) -> dict:
    """A text in both languages."""
    return {"en": x, "de": x}


def entry(**changes) -> dict:
    """A complete entry of the switch fix.ui.one."""
    e = {"id": "fix.ui.one", "state": "switch", "group": "screens", "title": {"en": "One", "de": "Eins"}, "sees": text("s"),
         "when": text("w"), "right": text("r"), "basis": "program", "repair": text("p"), "play": "no",
         "default": {"remake": "on", "classic": "on"}, "evidence": {"mark": "verified", "how": ["played"], "date": "2026-12-19",
                                                                    "doc": "docs/a.md"},
         "issue": 1, "commit": "abc", "built": "2026-12-19",
         "history": [{"date": "2026-12-19", "event": "found", "issue": 1}]}
    return {**e, **changes}


class Entries(unittest.TestCase):
    """One entry by itself."""

    def faults(self, **changes) -> str:
        return " / ".join(reg.check_entry(entry(**changes), {g["id"]: g for g in GROUPS}))

    def test_complete(self):
        self.assertEqual(self.faults(), "")

    def test_missing_german(self):
        self.assertIn("'sees' needs", self.faults(sees={"en": "s", "de": " "}))

    def test_unknown_must_be_named(self):
        evidence = {"mark": "static", "how": ["reading"], "date": None, "doc": "d"}
        self.assertIn("gaps", self.faults(evidence=evidence))
        self.assertEqual(self.faults(evidence=evidence, gaps=["evidence.date"]), "")
        self.assertIn("gaps", self.faults(gaps=["evidence.date"]))

    def test_verified_needs_the_original(self):
        self.assertIn("verified", self.faults(evidence={"mark": "verified", "how": ["reading"], "date": "2026-12-19", "doc": "d"}))

    def test_removed_needs_reason_and_line(self):
        self.assertIn("removed switch", self.faults(state="removed", reason=text("why")))
        line = {"date": "2026-12-20", "event": "removed", "issue": 2, "note": text("why")}
        self.assertEqual(self.faults(state="removed", reason=text("why"), history=[*entry()["history"], line]), "")

    def test_group_follows_the_id(self):
        self.assertIn("menu shows it in 'screens'", self.faults(group="other"))

    def test_history(self):
        self.assertIn("order", self.faults(history=[{"date": "2026-12-20", "event": "found", "issue": 1},
                                                    {"date": "2026-12-19", "event": "checked", "issue": 1}]))
        self.assertIn("note", self.faults(history=[{"date": "2026-12-20", "event": "default", "issue": 1}]))


class Code(unittest.TestCase):
    """Register against program."""

    def faults(self, fixes: list[dict], no_repair=("opt.galaxy.*",), code: str = CODE) -> str:
        register = {"groups": GROUPS, "no_repair": list(no_repair), "fixes": fixes}
        return " / ".join(reg.check_code(register, reg.read_registry(code), reg.read_groups(MENU)))

    def test_read(self):
        self.assertEqual(reg.read_registry(CODE)["opt.galaxy.two"], {"held_back": False, "recommended": False, "implemented": True, "en": "Two things",
                                                                      "de": "Zwei"})
        with self.assertRaises(ValueError):
            reg.read_registry(CODE.replace(", 2>", ", 3>"))

    def test_agree(self):
        self.assertEqual(self.faults([entry()]), "")

    def test_switch_without_entry(self):
        self.assertIn("fix.ui.one: the switch has no entry", self.faults([]))
        self.assertIn("opt.galaxy.two: needs an entry", self.faults([entry()], no_repair=()))

    def test_entry_without_switch(self):
        self.assertIn("fix.ui.gone: is no switch", self.faults([entry(), entry(id="fix.ui.gone")]))

    def test_default_and_name(self):
        code = CODE.replace("F, true", "F, false").replace('"One"', '"Won"')
        self.assertIn("the default is", self.faults([entry()], code=code))
        self.assertIn("is called 'Won'", self.faults([entry()], code=code))

    def test_held_back(self):
        """A fix the Remake does not recommend: off there too, and the list may only name switches."""
        code = CODE.replace("F, true", "F, false") + '\nconstexpr std::array<std::string_view, 1> kHeldBack{\n    "fix.ui.one",  // why\n};\n'
        off = {"remake": "off", "classic": "off"}
        self.assertNotIn("the default is", self.faults([entry(default=off)], code=code))
        self.assertIn("the default is", self.faults([entry()], code=code))
        with self.assertRaises(ValueError):
            reg.read_registry(code.replace('"fix.ui.one",  // why', '"fix.ui.gone",  // why'))

    def test_recommended_changes_no_game(self):
        self.assertIn("must not be recommended", self.faults([entry(play="yes")]))


class Kept(unittest.TestCase):
    """Against an older register."""

    def faults(self, new: list[dict]) -> str:
        return " / ".join(reg.check_kept({"fixes": [entry()]}, {"fixes": new}))

    def test_only_added(self):
        line = {"date": "2026-12-20", "event": "default", "issue": 2, "note": text("why")}
        self.assertEqual(self.faults([entry()]), "")
        self.assertEqual(self.faults([entry(default={"remake": "off"}, history=[*entry()["history"], line])]), "")
        self.assertIn("is gone", self.faults([]))
        self.assertIn("without a new line", self.faults([entry(default={"remake": "off"})]))
        changed = copy.deepcopy(entry())
        changed["history"][0]["issue"] = 9
        self.assertIn("old line", self.faults([changed]))

    def test_renamed(self):
        line = {"date": "2026-12-20", "event": "renamed", "issue": 2, "note": text("why")}
        self.assertEqual(self.faults([entry(id="fix.ui.two", former=["fix.ui.one"], history=[*entry()["history"], line])]), "")


class Repository(unittest.TestCase):
    """The real files."""

    def test_register_of_this_repository(self):
        done = subprocess.run([sys.executable, "-I", str(ROOT / "scripts/ci/check_fix_register.py")], capture_output=True, text=True,
                              encoding="utf-8", check=False)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)

    def test_written_in_the_common_form(self):
        raw = (ROOT / reg.REGISTER).read_text(encoding="utf-8")
        self.assertEqual(raw, json.dumps(json.loads(raw), ensure_ascii=False, indent="\t") + "\n")


if __name__ == "__main__":
    unittest.main()
