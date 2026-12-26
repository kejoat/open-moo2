# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests for check_game_texts.py with synthetic name tables only (no game data)."""
import contextlib
import io
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import check_game_texts as G  # noqa: E402
import lbx  # noqa: E402


def archive(entries):
    """An LBX archive of the given entries."""
    pad = b"\0" * (2048 - 8 - 4 * (len(entries) + 1))
    offs, pos = [], 2048
    for e in entries:
        offs.append(pos)
        pos += len(e)
    offs.append(pos)
    head = struct.pack("<HIH", len(entries), lbx.MAGIC, 0) + struct.pack(f"<{len(offs)}I", *offs) + pad
    return head + b"".join(entries)


def make_install(root: Path, techs=(b"Foo Cannon", b"Zorbium", b"Plain")):
    """A small install folder with the given names."""
    root.mkdir(parents=True, exist_ok=True)
    (root / "TECHNAME.LBX").write_bytes(archive([b"\0".join(techs) + b"\0"]))
    return root


class MatcherTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.inst = make_install(Path(self.tmp.name) / "inst")
        names = G.load_names([self.inst])
        self.rx, self.table = G.build_matcher(names, {"plain"})

    def tearDown(self):
        self.tmp.cleanup()

    def test_names_loaded(self):
        self.assertIn("Foo Cannon", G.load_names([self.inst]))

    def test_phrase_case_insensitive_and_separators(self):
        for text in ("a foo cannon here", "Foo-Cannon", "foo_cannon_step", "FOO   CANNON"):
            self.assertEqual(G.scan_line(text, self.rx, self.table), ["Foo Cannon"], text)

    def test_single_word_needs_exact_case(self):
        self.assertEqual(G.scan_line("a Zorbium plate", self.rx, self.table), ["Zorbium"])
        self.assertEqual(G.scan_line("a zorbium plate", self.rx, self.table), [])

    def test_whole_word_only(self):
        self.assertEqual(G.scan_line("Zorbiums and Foo Cannons", self.rx, self.table), [])

    def test_german_letters(self):
        # The German tables hold the letters as symbols: '[' is a with two dots, '|' the sharp s, '$' a capital U.
        inst = make_install(Path(self.tmp.name) / "de", (b"Bl[hwerk", b"Gro|er Hebel", b"$belwurz"))
        rx, table = G.build_matcher(G.load_names([inst]), set())
        for text in ("ein Bl\u00e4hwerk", "ein Blaehwerk", "Bl[hwerk", "der gro\u00dfe Gro\u00dfer Hebel", "Grosser_Hebel", "die \u00dcbelwurz"):
            self.assertEqual(len(G.scan_line(text, rx, table)), 1, text)
        self.assertEqual(G.scan_line("Bl\u00e4hwerk\u00f6", rx, table), [])

    def test_ignore_list(self):
        self.assertEqual(G.scan_line("Plain text", self.rx, self.table), [])

    def test_diff_added_lines_only(self):
        diff = "--- a/x.md\n+++ b/x.md\n@@ -1,2 +1,3 @@\n context Foo Cannon\n-old Foo Cannon\n+new Zorbium\n+fine\n"
        self.assertEqual(G.scan_diff(diff, self.rx, self.table), [("x.md", 2, "Zorbium", "new Zorbium")])

    def test_licences_of_others_are_left_out_of_a_diff(self):
        def diff(path):
            return f"--- /dev/null\n+++ b/{path}\n@@ -0,0 +1,1 @@\n+Copyright Zorbium\n"
        self.assertEqual(G.scan_diff(diff("packaging/licenses/x/y.txt"), self.rx, self.table), [])
        # Only that folder, and only until the next file begins.
        for path in ("packaging/licenses.txt", "docs/packaging/licenses/y.txt"):
            self.assertEqual(len(G.scan_diff(diff(path), self.rx, self.table)), 1, path)
        self.assertEqual(len(G.scan_diff(diff("packaging/licenses/y.txt") + diff("x.md"), self.rx, self.table)), 1)

    def test_cli_exit_codes(self):
        f = Path(self.tmp.name) / "t.md"
        f.write_text("clean line\n", encoding="utf-8")
        self.assertEqual(G.main(["--install", str(self.inst), str(f)]), 0)
        f.write_text("has Foo Cannon\n", encoding="utf-8")
        self.assertEqual(G.main(["--install", str(self.inst), str(f)]), 1)
        self.assertEqual(G.main(["--install", str(Path(self.tmp.name) / "missing"), str(f)]), 2)

    def stdin(self, text, *switches):
        """Exit code and output of the tool with a text on standard input."""
        out, old = io.StringIO(), sys.stdin
        sys.stdin = io.StringIO(text)
        try:
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
                code = G.main(["--install", str(self.inst), *switches])
        finally:
            sys.stdin = old
        return code, out.getvalue()

    def test_plain_text_on_stdin_is_checked(self):
        for text in ("has Foo Cannon\n", "title\n\n- a Zorbium plate\n", "--- a rule\nFoo Cannon\n"):
            self.assertEqual(self.stdin(text)[0], 1, text)
        self.assertIn("<stdin>:3: [Zorbium]", self.stdin("title\n\n- a Zorbium plate\n")[1])
        self.assertEqual(self.stdin("clean\n")[0], 0)

    def test_diff_on_stdin_keeps_to_the_added_lines(self):
        old = "--- a/x.md\n+++ b/x.md\n@@ -1 +1 @@\n-old Foo Cannon\n+fine\n"
        for diff in (old, "diff --git a/x.md b/x.md\n" + old, "\ufeff" + old):
            self.assertEqual(self.stdin(diff)[0], 0, diff)
        self.assertEqual(self.stdin(old, "--text")[0], 1)
        self.assertEqual(self.stdin("\n", "--diff")[0], 0)  # a branch without a change

    def test_a_wrong_call_is_no_pass(self):
        """No input, no diff, a missing file or an input that never ends: exit code 2 and no line with a count (#541)."""
        for text, switches in (("", ()), ("", ("--diff",)), ("plain Foo Cannon\n", ("--diff",)),
                               ("x", (str(Path(self.tmp.name) / "none.md"),))):
            code, out = self.stdin(text, *switches)
            self.assertEqual((code, out), (2, ""), (text, switches))
        with subprocess.Popen([sys.executable, "-I", G.__file__, "--install", str(self.inst), "--wait", "1"], text=True,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as p:
            self.assertEqual(p.wait(timeout=60), 2)
            self.assertIn("did not end within 1 s", p.stderr.read())
            self.assertEqual(p.stdout.read(), "")

    def test_clean_name_rejects_non_names(self):
        self.assertIsNone(G.clean_name(b"%d of %s"))
        self.assertIsNone(G.clean_name(b"ab"))
        self.assertIsNone(G.clean_name(b"bad\x80name"))
        self.assertEqual(G.clean_name(b"Foo  Cannon"), "Foo Cannon")


class PickNameTests(unittest.TestCase):
    """Custom-race pick names (RACESTUF text block: 30 headings, then the picks) are caught in any spelling (#179)."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name) / "inst"
        root.mkdir()
        head = [b"Heading %02d" % i for i in range(30)]
        picks = [b"Zorbonite", b"Quux Blaster", b"Plainword"] + [b"Pickname %02d" % i for i in range(19)]
        (root / "RACESTUF.LBX").write_bytes(archive([b"\0".join(head + picks) + b"\0"]))
        self.inst = root
        G.LOOSE.clear()
        G.EXACT_ONLY.clear()
        G.EXACT_ONLY.add("plainword")
        self.rx, self.table = G.build_matcher(G.load_names([root]), set())

    def tearDown(self):
        G.LOOSE.clear()
        G.EXACT_ONLY.clear()
        self.tmp.cleanup()

    def test_only_the_picks_are_names(self):
        names = G.load_names([self.inst])
        self.assertIn("Zorbonite", names)
        self.assertNotIn("Heading 03", names)

    def test_pick_in_lower_case_and_identifiers(self):
        for text in ("a zorbonite race", "refused_zorbonite", "quux_blaster", "Zorbonite"):
            self.assertTrue(G.scan_line(text, self.rx, self.table), text)

    def test_exact_only_word_needs_table_spelling(self):
        self.assertEqual(G.scan_line("Plainword here", self.rx, self.table), ["Plainword"])
        self.assertEqual(G.scan_line("a plainword here", self.rx, self.table), [])

    def test_licence_phrase_is_not_a_pick(self):
        self.assertEqual(G.scan_line("Creative Commons", self.rx, self.table), [])


if __name__ == "__main__":
    unittest.main()
