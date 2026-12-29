# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Two test files must not ask for a scratch folder of the same name (#2298). All tests run in one program, and
`unique_root` empties a folder only when its name is new to the program: a later test would find what an earlier one left.
Within one file a name may be used again: there it is seen and meant."""
import collections
import re
import unittest
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2] / "tests"
# The functions of the tests whose argument in front is the name of a folder. A new one belongs here.
# `scratch` is left out: most files put a word of their own before its name, which this reading cannot see.
MAKERS = ("unique_root", "folder", "new_folder", "folder_with", "running_game", "start", "start_with",
          "make_files", "make_fixture", "make_game", "make_galaxy_data", "make_colony_data",
          "make_colony_panel_data", "make_font_data", "make_viewer_data", "make_text_sound_data")
CALL = re.compile(r'\b(?:%s)\(\s*(?:std::string\{)?"([^"\\]+)"\s*[,)}]' % "|".join(MAKERS))


def shared_names(sources: dict[str, str]) -> dict[str, list[str]]:
    """Name of a folder -> the files that ask for it, for every name that more than one file asks for."""
    asked = collections.defaultdict(set)
    for file, text in sources.items():
        for name in CALL.findall(text):
            asked[name].add(file)
    return {name: sorted(files) for name, files in asked.items() if len(files) > 1}


class TestFolders(unittest.TestCase):
    def test_a_pair_is_found(self):
        a = 'const auto root = test::unique_root("same");\nfolder("own");'
        b = 'Play play(folder("same"), 0);\nunique_root("other"); folder("other");'
        self.assertEqual(shared_names({"a.cpp": a, "b.cpp": b}), {"same": ["a.cpp", "b.cpp"]})

    def test_no_two_files_share_a_folder(self):
        sources = {f.relative_to(TESTS).as_posix(): f.read_text(encoding="utf-8")
                   for f in TESTS.rglob("*") if f.suffix in (".cpp", ".hpp")}
        self.assertEqual(shared_names(sources), {}, "give each of these files a folder name of its own")


if __name__ == "__main__":
    unittest.main()
