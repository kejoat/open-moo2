# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Counts and lists of the documents that go stale by themselves, against the code (#2328)."""
import re
import unittest
from pathlib import Path

import check_layers

ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    """A file of the repository, with plain line ends."""
    return (ROOT / path).read_text(encoding="utf-8").replace("\r\n", "\n")


def setting_places() -> list[tuple[str, str, str]]:
    """(section, key, why it has no row) of every setting, from core/setting_places.hpp."""
    text = read("src/core/include/openmoo2/core/setting_places.hpp")
    body = text[text.index("kSettingPlaces = std::to_array"):text.index("kNoSettingPlace =")]
    return [(m[0], m[1], m[2]) for m in re.findall(r'\{"([a-z]+)", "[^"]*", "([^"]+)"(?:,\s*"([^"]*)")?\}', body)]


PAGES = ("graphics", "sound", "gameplay", "controls", "interface", "accessibility")


class DocumentsTest(unittest.TestCase):
    """One test per document and fact; each names what is missing."""

    def test_building_names_the_layers(self) -> None:
        page = read("docs/building.md")
        line = page[page.index("`core` (0) <"):]
        line = line[:line.index("(6)") + 3]
        told: dict[str, int] = {}
        for part in line.replace("\n", " ").split("<"):
            number = int(re.search(r"\((\d+)\)", part)[1])
            told.update({name: number for name in re.findall(r"`([a-z_]+)`", part)})
        self.assertEqual(told, check_layers.LAYERS)

    def test_commands_names_every_order(self) -> None:
        words = set(re.findall(r'kind == "([a-z][a-z-]+)"', read("src/sim/src/commands.cpp")))
        page = read("docs/design/commands.md")
        missing = sorted(w for w in words if not re.search(rf"`(agreed )?{w}[ `]", page))
        self.assertGreater(len(words), 30)
        self.assertEqual(missing, [])

    def test_remake_save_names_every_line_of_a_map(self) -> None:
        code = read("src/campaign/src/run.cpp")
        body = code[code.index("parse_mission(std::span"):]
        words = set(re.findall(r'key == "([a-z_]+)"', body[:body.index("\n}\n")]))
        page = read("docs/design/remake-save.md")
        self.assertGreater(len(words), 20)
        self.assertEqual(sorted(w for w in words if not re.search(rf"`{w}[ `]", page)), [])

    def test_every_example_mod_is_listed(self) -> None:
        page = read("examples/README.md")
        missing = [d.name for d in (ROOT / "examples/mods").iterdir() if d.is_dir() and f"(mods/{d.name}/" not in page]
        self.assertEqual(missing, [])

    def test_menus_counts_the_rows(self) -> None:
        page = read("docs/design/menus.md")
        rows = [key for section, key, why in setting_places() if section in PAGES and not why]
        acting = [key for key in rows if key.startswith("open:")]
        self.assertIn(f"{len(rows)} rows on six pages: {len(rows) - len(acting)} settings", page)
        keys = read("src/core/include/openmoo2/core/key_bindings.hpp")
        table = keys[keys.index("kKeyActions = std::to_array"):]
        actions = re.findall(r'^    \{"', table[:table.index("\n});")], re.M)
        self.assertIn(f"({len(actions)} actions)", page)

    def test_menus_names_every_row(self) -> None:
        page = read("docs/design/menus.md")
        every = page[page.index("## Every setting"):page.index("## Words:")]
        missing = [key for _, key, _ in setting_places()
                   if not key.startswith(("open:", "new_game_")) and not key.endswith("*") and f"`{key}`" not in every]
        self.assertEqual(missing, [])

    def test_settings_names_every_setting_of_a_page(self) -> None:
        page = read("docs/design/settings.md")
        table = page[page.index("## The settings"):]
        # The program's own settings (the window, the pointer, the old words) are not part of that table.
        other = {"start_as", "fullscreen", "monitor", "resolution", "window_size", "vsync", "pointer"}
        missing = [key for section, key, why in setting_places()
                   if section in PAGES and not why and not key.startswith(("open:", "game_", "overlay_", "stop_",
                                                                            "access_", "monitor_", "battle_", "key_"))
                   and key not in other and f"`{key}`" not in table]
        self.assertEqual(missing, [])

    def test_settings_file_names_the_defaults_for_new_players(self) -> None:
        code = read("src/core/src/config_lines.cpp")
        block = code[code.index("kForNewPlayersOnly{{"):]
        keys = re.findall(r'\{"([a-z_]+)", "', block[:block.index("}}};")])
        page = read("docs/design/settings-file.md")
        table = page[page.index("**For new players only.**"):page.index("## What happens to everything else")]
        self.assertGreaterEqual(len(keys), 6)
        self.assertEqual([k for k in keys if f"`{k}`" not in table], [])

    def test_one_door_tells_the_states(self) -> None:
        steps = int(re.search(r"kUndoSteps = (\d+);", read("src/app/include/openmoo2/app/undo.hpp"))[1])
        self.assertIn(f"| {2 * steps}, twice as many", read("docs/design/one-door.md"))

    def test_campaign_pages_name_what_the_reader_takes(self) -> None:
        schema = read("docs/design/campaign-format/campaign.schema.json")
        clips = re.findall(r'"([a-z_]+)"', schema[schema.index('"intro", "victory"'):].split("]")[0])
        for name in ("docs/campaign-first.md", "docs/campaign-first.de.md"):
            self.assertEqual([c for c in clips if f"`{c}`" not in read(name)], [], name)
        arcs = re.search(r'"arc": \{ "enum": \[([^\]]*)\]', schema)[1]
        self.assertEqual([a for a in re.findall(r'"([a-z_]+)"', arcs) if f"`{a}`" not in read("docs/design/campaign.md")], [])
        english, german = (len(re.findall(r"^## ", read(n), re.M))
                           for n in ("docs/campaign-first.md", "docs/campaign-first.de.md"))
        self.assertEqual(english, german)


if __name__ == "__main__":
    unittest.main()
