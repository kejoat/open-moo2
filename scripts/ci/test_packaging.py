# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the packaging files and of build.ps1 that need no package: values that must agree between two files, and the
script's behaviour in Windows PowerShell 5.1 (those run on Windows only)."""
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "packaging"))
import library_source  # noqa: E402

ISS = (ROOT / "packaging/windows/openmoo2.iss").read_text(encoding="utf-8-sig")
# Build number of the Windows 10 versions a document may name as the oldest one (Microsoft's release list)
WINDOWS_BUILDS = {"1809": 17763, "1903": 18362, "1909": 18363, "2004": 19041}


def notices() -> str:
    return (ROOT / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8")


class SetupScriptTest(unittest.TestCase):
    def test_oldest_windows_is_the_documented_one(self):
        for doc in ("packaging/README.txt", "docs/installation.md"):
            text = (ROOT / doc).read_text(encoding="utf-8")
            version = re.search(r"Windows 10 \(?version (\d{4})", text)
            self.assertIsNotNone(version, doc)
            self.assertIn(f"\nMinVersion=10.0.{WINDOWS_BUILDS[version[1]]}\n", ISS, doc)

    def test_oldest_linux_is_the_same_everywhere(self):
        # check-needs.sh compares the programs with the readme, in English "glibc 2.38 or later"
        named = {}
        for doc in ("packaging/README.txt", "docs/installation.md", "website/src/content/docs/start/install.md",
                    "website/src/content/docs/de/start/install.md"):
            text = (ROOT / doc).read_text(encoding="utf-8")
            named[doc] = set(re.findall(r"glibc (?:ab )?(\d+\.\d+)", text))
            self.assertIn("Ubuntu 24.04", text)
        self.assertEqual(set(map(tuple, named.values())), {("2.38",)}, named)
        script = (ROOT / "packaging/linux/build-appimage.sh").read_text(encoding="utf-8")
        self.assertIn("packaging/linux/check-needs.sh\"", script)

    def test_folder_page_is_always_shown(self):
        self.assertIn("\nDisableDirPage=no\n", ISS)

    def test_portable_mode_is_checked_where_it_is_chosen(self):
        code = ISS[ISS.index("[Code]"):]
        self.assertIn("CurPageID <> wpSelectTasks", code)
        # A plain MsgBox waits for a click in an unattended setup.
        self.assertIsNone(re.search(r"(?<!Suppressible)\bMsgBox\(", code))

    def test_every_own_message_exists_in_both_languages(self):
        en, de = (set(re.findall(rf"^{lang}\.(\w+)=", ISS, re.M)) for lang in ("en", "de"))
        self.assertEqual(en, de)
        used = set(re.findall(r"\{cm:(\w+)\}", ISS)) | set(re.findall(r"Problem := '(\w+)'", ISS))
        self.assertLessEqual(used, en)

    def test_update_clears_every_rule_folder(self):
        for folder in (ROOT / "data/rules").iterdir():
            self.assertIn(f'Type: files; Name: "{{app}}\\data\\rules\\{folder.name}\\*.rules"', ISS)

    def test_update_clears_every_campaign(self):
        for folder in (ROOT / "data/campaigns").iterdir():
            self.assertIn(f'Type: filesandordirs; Name: "{{app}}\\data\\campaigns\\{folder.name}"', ISS)


class GuideTest(unittest.TestCase):
    """docs/building.md against what the server really does."""

    def test_linux_packages_of_the_server_stand_in_the_guide(self):
        guide = (ROOT / "docs/building.md").read_text(encoding="utf-8")
        row = next(line for line in guide.splitlines() if line.startswith("| Linux |"))
        named = set(re.findall(r"[a-z0-9][a-z0-9+.-]+", row.lower()))
        for workflow in ("ci.yml", "build-branch.yml", "package.yml"):
            text = (ROOT / ".github/workflows" / workflow).read_text(encoding="utf-8").replace("\\\n", " ")
            wanted = {word for line in re.findall(r"apt-get install -y --no-install-recommends (.+)", text) for word in line.split()}
            # ninja-build is Ninja; the last two only check and pack the AppImage
            wanted -= {"ninja-build", "file", "desktop-file-utils"}
            self.assertGreater(len(wanted), 20, workflow)
            self.assertLessEqual(wanted, named, workflow)

    def test_tests_for_windows_run_in_the_windows_build(self):
        # The Python job of CI runs on Linux and skips them; tests/CMakeLists.txt has to name their files.
        cmake = (ROOT / "tests/CMakeLists.txt").read_text(encoding="utf-8")
        for file in sorted((ROOT / "scripts/ci").glob("test_*.py")):
            text = file.read_text(encoding="utf-8")
            if re.search(r"^@unittest\.skipUnless\((os\.name|sys\.platform)|os\.name == \"nt\":", text, re.M):
                self.assertIn(f"-p {file.name}", cmake)


class LicenceTest(unittest.TestCase):
    def test_own_licence_copies_are_in_the_notices(self):
        files = list((ROOT / "packaging/licenses").glob("*/*.txt"))
        self.assertGreaterEqual(len(files), 2)
        for f in files:
            self.assertIn(f"licenses/{f.name}", notices())

    def test_runtime_licences_belong_to_the_pinned_runtime(self):
        script = (ROOT / "packaging/linux/build-appimage.sh").read_text(encoding="utf-8")
        release = re.search(r"type2-runtime/releases/download/(\d+)/", script)[1]
        self.assertIn(f"release {release}", (ROOT / "packaging/licenses/linux/appimage-runtime.txt").read_text(encoding="utf-8"))
        self.assertIn(f"type2-runtime/tree/{release}", notices())


class LibrarySourceTest(unittest.TestCase):
    """The source of OpenAL Soft that goes out beside the packages (#1878)."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="openmoo2 source ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.recipe = self.root / library_source.RECIPE
        shutil.copytree(ROOT / library_source.RECIPE, self.recipe)
        shutil.copy(ROOT / "CMakeLists.txt", self.root)
        version, self.sha = library_source.recipe_facts(self.recipe)
        self.archive = self.root / f"kcat-openal-soft-{version}.tar.gz"
        self.archive.write_bytes(b"a source")

    def test_holds_the_source_the_recipe_and_every_patch(self):
        portfile = self.recipe / "portfile.cmake"
        fits = hashlib.sha512(b"a source").hexdigest()
        portfile.write_text(portfile.read_text(encoding="utf-8").replace(self.sha, fits), encoding="utf-8")
        with zipfile.ZipFile(library_source.write(self.root, self.root / "out", self.root)) as made:
            names = set(made.namelist())
        self.assertIn("openal-soft-1.25.2.tar.gz", names)
        for patch in re.findall(r"^\s+([\w-]+\.patch)$", portfile.read_text(encoding="utf-8"), re.M):
            self.assertIn(f"recipe/{patch}", names)
        self.assertLessEqual({"README.txt", "recipe/portfile.cmake", "recipe/lgpl-2.1.txt"}, names)

    def test_refuses_another_source(self):
        with self.assertRaisesRegex(SystemExit, "the recipe wants"):
            library_source.write(self.root, self.root / "out", self.root)

    def test_the_file_names_are_the_same_everywhere(self):
        loader = (ROOT / "src/platform/src/spatial_library.cpp").read_text(encoding="utf-8")
        cmake = (ROOT / "cmake/OpenMOO2SpatialLibrary.cmake").read_text(encoding="utf-8")
        for name in ("OpenAL32.dll", "libopenal.so.1"):
            for text in (loader, cmake, notices()):
                self.assertIn(name, text)


@unittest.skipUnless(sys.platform == "win32" and shutil.which("powershell"), "Windows PowerShell 5.1 only")
class BuildScriptTest(unittest.TestCase):
    """`build.ps1 clean` in a source folder without git history (a downloaded archive)."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="openmoo2 build ")
        self.addCleanup(self.tmp.cleanup)
        self.repo = Path(self.tmp.name)
        shutil.copy(ROOT / "build.ps1", self.repo)
        self.build = self.repo / "local/build/windows-debug"
        self.build.mkdir(parents=True)
        self.file = self.build / "openmoo2.exe"
        self.file.write_bytes(b"x")

    def clean(self) -> subprocess.CompletedProcess:
        env = {k: v for k, v in os.environ.items() if k.upper() not in ("OPENMOO2_LOCAL_DIR", "PSMODULEPATH")}
        env["GIT_CEILING_DIRECTORIES"] = str(self.repo.parent)
        return subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File",
                               str(self.repo / "build.ps1"), "clean"], capture_output=True, text=True, errors="replace",
                              env=env, creationflags=subprocess.CREATE_NO_WINDOW)

    def test_without_git_history(self):
        r = self.clean()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("git-common-dir not available", r.stdout + r.stderr)
        self.assertFalse(self.build.exists())

    def test_a_file_in_use_is_an_error(self):
        with open(self.file, "rb"):  # Python opens without the right to delete, like a running program
            r = self.clean()
        self.assertNotEqual(r.returncode, 0, r.stdout)
        self.assertNotIn("removed", r.stdout)
        self.assertTrue(self.file.exists())


if __name__ == "__main__":
    unittest.main()
