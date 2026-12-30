# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of check_layers.py with synthetic module trees."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_layers  # noqa: E402


def make_tree(root: Path, files: dict[str, str]) -> None:
    """Writes the files of a test tree."""
    for name, text in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")


class CheckLayersTest(unittest.TestCase):
    def run_check(self, files: dict[str, str]) -> list[str]:
        """Runs the check on a temporary tree."""
        with tempfile.TemporaryDirectory() as tmp:
            make_tree(Path(tmp), files)
            return check_layers.check(Path(tmp))

    def test_clean_tree(self):
        self.assertEqual(self.run_check({
            "src/core/CMakeLists.txt": "openmoo2_add_module(core)\n",
            "src/render/CMakeLists.txt": "openmoo2_add_module(render DEPS openmoo2::core)\n",
            "src/render/src/a.cpp": '#include "openmoo2/core/log.hpp"\n#include "openmoo2/render/x.hpp"\n',
        }), [])

    def test_lower_layer_includes_higher(self):
        problems = self.run_check({"src/core/src/a.cpp": '#include "openmoo2/render/x.hpp"\n'})
        self.assertEqual(len(problems), 1)
        self.assertIn("core", problems[0])

    def test_openal_soft_is_loaded_by_platform_only(self):
        self.assertEqual(self.run_check({"src/platform/src/a.cpp": "#include <AL/al.h>\n"}), [])
        self.assertEqual(len(self.run_check({"src/app/src/a.cpp": "#include <AL/al.h>\n"})), 1)
        self.assertEqual(len(self.run_check({"src/platform/CMakeLists.txt": "find_package(OpenAL CONFIG)\n"})), 1)

    def test_lower_layer_links_higher(self):
        problems = self.run_check({"src/sim/CMakeLists.txt": "openmoo2_add_module(sim DEPS openmoo2::app)\n"})
        self.assertEqual(len(problems), 1)

    def test_sdl_only_in_platform(self):
        self.assertEqual(self.run_check({"src/platform/src/a.cpp": "#include <SDL3/SDL.h>\n"}), [])
        self.assertEqual(len(self.run_check({"src/render/src/a.cpp": "#include <SDL3/SDL.h>\n"})), 1)
        self.assertEqual(len(self.run_check({"src/app/CMakeLists.txt": "target_link_libraries(x SDL3::SDL3)\n"})), 1)

    def test_libraries_of_network_play_only_in_net(self):
        self.assertEqual(self.run_check({"src/net/src/a.cpp": "#include <steam/steamnetworkingsockets.h>\n#include <sodium.h>\n",
                                         "src/net/CMakeLists.txt": "find_package(GameNetworkingSockets CONFIG REQUIRED)\n",
                                         "tests/net/a_test.cpp": "#include <sodium.h>\n"}), [])
        self.assertEqual(len(self.run_check({"src/app/src/a.cpp": "#include <sodium.h>\n"})), 1)
        self.assertEqual(len(self.run_check({"src/app/CMakeLists.txt": "target_link_libraries(x unofficial-sodium::sodium)\n"})), 1)
        self.assertEqual(len(self.run_check({"src/app/CMakeLists.txt": "", "tests/app/a_test.cpp": "#include <steam/steamtypes.h>\n"})), 1)

    def test_threads_are_started_in_one_place(self):
        for start in ("std::thread([this] { work(); }).detach();", "std::thread worker_;", "std::jthread worker{work};", "using std::thread;",
                      "auto f = std::async(std::launch::async, work, a);", "std::vector<std::thread> all;", "std::make_unique<std::thread>(work);",
                      "std::optional<std::thread> later;", "SDL_CreateThread(work, a, b);", "_beginthreadex(a, b, work, c, d, e);"):
            for file in ("src/app/src/a.cpp", "src/ui/include/openmoo2/ui/a.hpp", "src/platform/src/a.cpp"):
                with self.subTest(start=start, file=file):
                    problems = self.run_check({file: "int a;\n" + start})
                    self.assertEqual(len(problems), 1, problems)
                    self.assertIn(f"{file}:2: threads are started by CoveredThread", problems[0])
        self.assertEqual(self.run_check({check_layers.THREAD_FILE: "std::thread thread_; std::async(work);",
                                         check_layers.SYSTEM_THREAD_FILE: "pthread_create(a, b, c, d);"}), [])
        self.assertEqual(len(self.run_check({check_layers.SYSTEM_THREAD_FILE: "std::thread(work);"})), 1)
        self.assertEqual(self.run_check({"src/ui/src/a.cpp": "CoveredThread worker; std::thread::id who; // std::async(work)\n"
                                                             "std::this_thread::sleep_for(a); n = std::thread::hardware_concurrency();"}), [])

    def test_box_of_the_system_only_in_main(self):
        self.assertEqual(self.run_check({"src/app/main.cpp": "openmoo2::platform::show_error_box(a, b);\n",
                                         "src/platform/src/dialogs.cpp": "SDL_ShowSimpleMessageBox(a, b, c, d);\n"}), [])
        self.assertEqual(len(self.run_check({"src/app/src/a.cpp": "platform::show_error_box(a, b);\n"})), 1)
        self.assertEqual(len(self.run_check({"src/app/CMakeLists.txt": "", "tests/app/a_test.cpp": "show_error_box(a, b);\n"})), 1)
        self.assertEqual(len(self.run_check({"src/app/CMakeLists.txt": "", "tests/platform/a_test.cpp": "SDL_ShowMessageBox(a, b);\n"})), 1)

    def test_the_guide_names_the_same_layers(self):
        # docs/building.md: `core` (0) < `formats` (1) < `sim`, `package` (2) < ...
        text = (Path(__file__).resolve().parents[2] / "docs/building.md").read_text(encoding="utf-8")
        line = text[text.index("`core` (0) <"):].split(". ")[0]
        named = {}
        for part in line.split("<"):
            words = part.replace("`", "").replace("(", ",").replace(")", "").split(",")
            named.update({name.strip(): int(words[-1]) for name in words[:-1]})
        self.assertEqual(named, check_layers.LAYERS)

    def test_unknown_module(self):
        self.assertEqual(len(self.run_check({"src/mystery/CMakeLists.txt": ""})), 1)


if __name__ == "__main__":
    unittest.main()
