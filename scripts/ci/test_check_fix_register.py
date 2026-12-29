# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of check_fix_register.py: the register of this repository is complete, and each kind of fault is found."""
import copy
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_fix_register as reg  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
CODE = '''constexpr auto kRegistry = std::to_array<RuleOptionDef>({
    {"fix.ui.one", F, true, true, "One", "Eins",
     "1.31: a. "
     "Fix: b.", "1.31: \\"a\\". Fix: b."},
    {"opt.galaxy.two", O, false, true, "Two "
     "things", "Zwei", "x", "y"},
});'''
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

    def test_reason_of_no_switch(self):
        kept = dict(id="none.ui.one", state="kept")
        self.assertEqual(self.faults(**kept, reason=text("Its own entry has the switch.")), "")
        for reason in ({"en": "Repaired by a switch of its own.", "de": "x"}, {"en": "x", "de": "Von einem eigenen Schalter behoben."}):
            self.assertIn("Why no switch", self.faults(**kept, reason=reason))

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
            reg.read_registry(CODE.replace("F, true, true", "F, kOn, true"))  # an entry nobody can read is not passed over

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


class Running(unittest.TestCase):
    """A switch that may change in a running game says so where it names the new game (#1825)."""

    def test_only_before_a_new_game(self):
        marks = '    {"fix.a.b", M::open},\n    {"fix.a.c", M::game_made},\n'
        early = {"en": "It can be switched on before a new game.", "de": "Es geht vor einem neuen Spiel."}
        both = {"en": "Before a new game: before a new game, in the Remake also in a running one.",
                "de": "Es geht vor einem neuen Spiel, im Remake auch in einem laufenden."}
        register = {"fixes": [{"id": "fix.a.b", "repair": early}, {"id": "fix.a.c", "repair": early}]}
        self.assertEqual(len(reg.check_running(register, marks)), 2)
        self.assertEqual(reg.check_running({"fixes": [{"id": "fix.a.b", "repair": both}]}, marks), [])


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


class FillCommits(unittest.TestCase):
    """--fill-commits, in a small repository of its own (#1135)."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.git("init", "-q")
        (self.root / reg.REGISTER).parent.mkdir(parents=True)
        (self.root / reg.REGISTRY).parent.mkdir(parents=True)
        self.commit("start", "")

    def git(self, *args: str) -> str:
        own = ("-c", "user.name=t", "-c", "user.email=t@example.org", "-c", "commit.gpgsign=false", "-c", "core.hooksPath=/dev/null")
        return subprocess.run(["git", "-C", str(self.root), *own, *args], capture_output=True, text=True, encoding="utf-8", check=True).stdout.strip()

    def commit(self, message: str, code: str) -> str:
        """Writes the list of switches and commits it; returns the commit."""
        (self.root / reg.REGISTRY).write_text(code, encoding="utf-8")
        self.git("add", "-A")
        self.git("commit", "-q", "--allow-empty", "-m", message)
        return self.git("log", "-1", "--format=%h")

    def fill(self) -> tuple[str | None, str]:
        """The commit entered for fix.ui.one (issue 1), and what was said."""
        register = {"fixes": [entry(commit=None)]}
        _, said = reg.fill_commits(self.root, register)
        self.assertEqual(json.loads((self.root / reg.REGISTER).read_text(encoding="utf-8")), register)
        return register["fixes"][0]["commit"], " / ".join(said)

    def test_name_in_the_message(self):
        right = self.commit("fix: one, fix.ui.one", "x")
        self.commit("docs: more about fix.ui.one", "x")
        self.assertEqual(self.fill(), (right, ""))

    def test_issue_only(self):
        self.commit("docs: found (#1)", "")
        self.commit("fix: another issue (#12)", '{"fix.ui.one_more"}\n')
        right = self.commit("fix: one (#1)", '{"fix.ui.one", "a"}\n')
        self.commit("fix: a clearer text (#1)", '{"fix.ui.one", "b"}\n')
        self.commit("docs: later, fix.ui.one", '{"fix.ui.one", "b"}\n')
        self.assertEqual(self.fill(), (right, ""))

    def test_nothing_is_guessed(self):
        self.assertIn("no commit names", self.fill()[1])
        self.commit("docs: found (#1)", "")
        self.assertEqual(self.fill()[0], None)
        self.assertIn("no commit that names #1 adds", self.fill()[1])
        self.commit("fix: one (#1)", '{"fix.ui.one"}\n')
        self.commit("revert: one (#1)", "")
        self.commit("fix: one again (#1)", '{"fix.ui.one"}\n')
        self.assertEqual(self.fill()[0], None)
        self.assertIn("several commits", self.fill()[1])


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
