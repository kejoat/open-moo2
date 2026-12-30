# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the packaging files and of build.ps1 that need no package: values that must agree between two files, and the
script's behaviour in Windows PowerShell 5.1 (those run on Windows only)."""
import contextlib
import hashlib
import io
import os
import re
import shutil
import subprocess
import sys
import tempfile
import textwrap
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "packaging"))
import contents  # noqa: E402
import first_start  # noqa: E402
import library_source  # noqa: E402

# Texts of Inno Setup that have ours in their place
OWN_WORDS = ("WelcomeLabel2", "ConfirmUninstall", "UninstalledAll")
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
        # A text of ours that nothing uses is one that nobody reads (#2608).
        code = ISS[ISS.index("[Code]"):]
        self.assertEqual(set(), {name for name in en - used if f"'{name}'" not in code and name not in OWN_WORDS})

    def test_own_words_in_the_place_of_inno_setups(self):
        words = {(lang, name): text for lang, name, text in re.findall(r"^(en|de)\.(\w+)=(.*)$", ISS, re.M) if name in OWN_WORDS}
        self.assertEqual(set(words), {(lang, name) for lang in ("en", "de") for name in OWN_WORDS})
        messages = ISS[ISS.index("\n[Messages]\n"):ISS.index("\n[CustomMessages]\n")]
        for (lang, name), text in words.items():
            self.assertIn(f"\n{lang}.{name}={text}\n", messages)
        # The first page says what the program needs, and has room for about 15 lines of 48 letters.
        for lang, copy in (("en", "your own copy"), ("de", "deine eigene Kopie")):
            text = words[lang, "WelcomeLabel2"]
            self.assertIn(copy, text)
            lines = sum(len(textwrap.wrap(part, 48)) or 1 for part in text.replace("[name/ver]", "OpenMOO2 10.10.10").split("%n"))
            self.assertLessEqual(lines, 15, lang)

    def test_the_uninstaller_says_what_stays_and_deletes_nothing_of_it(self):
        code = ISS[ISS.index("procedure CurUninstallStepChanged("):]
        code = code[:code.index("\nend;")]
        self.assertIn("or UninstallSilent then\n    Exit;", code)
        for place in ("{userappdata}\\OpenMOO2", "{app}", "\\userdata", "openmoo2.ini", "logs", "IsAdminInstallMode"):
            self.assertIn(place, code)
        self.assertIsNone(re.search(r"\b(DelTree|DeleteFile|RemoveDir)\b", code))
        self.assertNotIn("[UninstallDelete]", ISS)

    def test_update_clears_every_rule_folder(self):
        for folder in (ROOT / "data/rules").iterdir():
            self.assertIn(f'Type: files; Name: "{{app}}\\data\\rules\\{folder.name}\\*.rules"', ISS)

    def test_update_clears_every_campaign(self):
        for folder in (ROOT / "data/campaigns").iterdir():
            self.assertIn(f'Type: filesandordirs; Name: "{{app}}\\data\\campaigns\\{folder.name}"', ISS)


    def test_a_portable_folder_stays_portable(self):
        # Both ways through the pages, also unattended: the page opens, and Next (#2529)
        code = ISS[ISS.index("[Code]"):]
        keep = code[code.index("procedure KeepPortable;"):]
        self.assertIn("FileExists(Dir + 'portable.txt')", keep[:keep.index("\nend;")])
        self.assertIn("WizardSelectTasks('portable')", keep[:keep.index("\nend;")])
        # The setup takes its own tick away again when another folder is chosen, and only that one.
        self.assertRegex(keep, r"else if TickedBySetup then\s+begin\s+WizardSelectTasks\('!portable'\);\s+TickedBySetup := False;")
        self.assertRegex(keep, r"if not WizardIsTaskSelected\('portable'\) then\s+begin\s+WizardSelectTasks\('portable'\);\s+TickedBySetup := True;")
        for start in ("procedure CurPageChanged(", "function NextButtonClick("):
            body = code[code.index(start):]
            self.assertIn("KeepPortable;", body[:body.index("\nend;")], start)
        following = code[code.index("function NextButtonClick("):]
        self.assertLess(following.index("KeepPortable;"), following.index("not WizardIsTaskSelected('portable')"))

    def test_icons_of_the_two_kinds_of_copy_have_different_names(self):
        icons = re.findall(r'^Name: "\{autodesktop\}\\([^"]+)".*; Tasks: (.+)$', ISS, re.M)
        installed = {name for name, tasks in icons if tasks == "desktopicon and not portable"}
        portable = {name for name, tasks in icons if tasks == "desktopicon and portable"}
        self.assertEqual(len(installed) + len(portable), len(icons), icons)
        self.assertEqual({f"{name} (portable)" for name in installed}, portable)


class ContentsTest(unittest.TestCase):
    """packaging/contents.py on a made-up build and a made-up package (#2530, #2531)."""

    TRIPLET = "x64-made-up"

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="openmoo2 contents ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.build, self.stage, self.list = self.root / "build", self.root / "stage", self.root / "contents.txt"
        info = self.build / "installed/vcpkg/info"
        info.mkdir(parents=True)
        (self.build / "CMakeCache.txt").write_text(
            f"VCPKG_INSTALLED_DIR:PATH={self.build / 'installed'}\nVCPKG_TARGET_TRIPLET:STRING={self.TRIPLET}\n", encoding="utf-8")
        for port, files in {"fmt": ["lib/fmt.lib", "share/fmt/usage"], "openmoo2-inter": ["share/openmoo2-inter/Inter.ttf"],
                            "catch2": ["lib/Catch2.lib"], "xcb-util-m4": ["share/xcb-util-m4/copyright", "share/xorg/aclocal/xcb_util.m4"],
                            "libx11": ["share/libx11/vcpkg_abi_info.txt", "share/libx11/usage"],
                            "egl": ["share/egl/vcpkg-cmake-wrapper.cmake", "lib/pkgconfig/egl.pc"]}.items():
            lines = [f"{self.TRIPLET}/", f"{self.TRIPLET}/share/"] + [f"{self.TRIPLET}/{f}" for f in files]
            (info / f"{port}_1.0_{self.TRIPLET}.list").write_text("\n".join(lines) + "\n", encoding="utf-8")
        (info / "zlib_1.0_another.list").write_text("another/lib/z.lib\n", encoding="utf-8")

    def fill(self, system: str) -> None:
        """What a good install step gives."""
        shutil.rmtree(self.stage, ignore_errors=True)
        for name in contents.wanted(self.build, system):
            file = self.stage / name
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes((ROOT / name).read_bytes() if name.startswith("data/") else name.encode())

    def run_it(self, *arguments) -> tuple[int, str]:
        said = io.StringIO()
        with contextlib.redirect_stdout(said), contextlib.redirect_stderr(said):
            code = contents.main([str(a) for a in arguments])
        return code, said.getvalue()

    def check_stage(self, system: str) -> tuple[int, str]:
        return self.run_it("stage", self.stage, "--build", self.build, "--system", system, "--list", self.list)

    def test_only_libraries_that_bring_something_need_a_licence(self):
        self.assertEqual(contents.libraries(self.build), ["fmt", "openmoo2-inter"])

    def test_every_missing_file_is_named(self):
        for system in ("windows", "linux"):
            self.fill(system)
            self.assertEqual(self.check_stage(system)[0], 0, system)
            for name in ("data/campaigns/tutorial/campaign.json", "data/campaigns/tutorial/text/de.json",
                         "data/rules/classic-1.31/galaxy.rules", "share/doc/OpenMOO2/licenses/fmt.txt",
                         "share/doc/OpenMOO2/licenses/openmoo2-inter.txt", "share/doc/OpenMOO2/LICENSE",
                         "bin/OpenAL32.dll" if system == "windows" else "lib/libopenal.so.1"):
                with self.subTest(system=system, name=name):
                    kept = (self.stage / name).read_bytes()
                    (self.stage / name).unlink()
                    code, said = self.check_stage(system)
                    self.assertEqual(code, 1)
                    self.assertIn(f"gave no {name}\n", said)
                    (self.stage / name).write_bytes(b"")  # an empty one is none
                    self.assertEqual(self.check_stage(system)[0], 1)
                    (self.stage / name).write_bytes(kept)

    def test_a_file_the_setup_does_not_take_and_an_older_table(self):
        self.fill("windows")
        (self.stage / "extra").mkdir()
        (self.stage / "extra/new.txt").write_text("new", encoding="utf-8")
        (self.stage / "data/rules/classic-1.31/galaxy.rules").write_text("older", encoding="utf-8")
        code, said = self.check_stage("windows")
        self.assertEqual(code, 1)
        self.assertIn("does not take extra/new.txt", said)
        self.assertIn("galaxy.rules is not the file of these sources", said)

    def package(self, system: str) -> Path:
        """The finished package, as the setup script or the AppImage lays it out."""
        out = self.root / f"package-{system}"
        docs = out / ("docs" if system == "windows" else contents.DOCS)
        if system == "windows":
            shutil.copytree(self.stage / "bin", out)
            shutil.copytree(self.stage / "data", out / "data")
            shutil.copytree(self.stage / contents.DOCS, docs)
        else:
            shutil.copytree(self.stage, out)
        for own in (ROOT / "packaging/licenses" / system).glob("*.txt"):
            shutil.copy(own, docs / "licenses")
        return out

    def test_the_finished_package_is_compared_with_the_list(self):
        for system in ("windows", "linux"):
            self.fill(system)
            self.assertEqual(self.check_stage(system)[0], 0)
            package = self.package(system)
            (package / "openmoo2.ini").write_text("of the player", encoding="utf-8")  # more files are no fault
            code, said = self.run_it("package", package, "--list", self.list)
            self.assertEqual(code, 0, said)
            docs = "docs" if system == "windows" else contents.DOCS
            own = next((ROOT / "packaging/licenses" / system).glob("*.txt")).name
            for name in ("data/campaigns/tutorial/text/en.json", f"{docs}/licenses/fmt.txt", f"{docs}/licenses/{own}"):
                with self.subTest(system=system, name=name):
                    kept = (package / name).read_bytes()
                    (package / name).unlink()
                    code, said = self.run_it("package", package, "--list", self.list)
                    self.assertEqual(code, 1)
                    self.assertIn(f"missing in the package: {name}\n", said)
                    (package / name).write_bytes(kept[:-1])
                    self.assertIn(f"not the file that was packed: {name}\n",
                                  self.run_it("package", package, "--list", self.list)[1])
                    (package / name).write_bytes(kept)

    def test_both_packages_are_checked_twice(self):
        for script, words in {
            "packaging/windows/build-installer.ps1": ["packaging\\contents.py", "'stage'", "'--system', 'windows'"],
            "packaging/windows/smoke-test.ps1": ["'contents.py' @('package'", "'first_start.py'"],
            "packaging/linux/build-appimage.sh": ["packaging/contents.py", " stage ", "--system linux"],
            ".github/workflows/package.yml": ["packaging/contents.py\" package ", "packaging/first_start.py"]}.items():
            text = (ROOT / script).read_text(encoding="utf-8")
            for word in words:
                self.assertIn(word, text, script)

    def test_own_recipes_install_a_licence_text(self):
        for recipe in (ROOT / "cmake/vcpkg-ports").glob("*/portfile.cmake"):
            self.assertRegex(recipe.read_text(encoding="utf-8"), r"vcpkg_install_copyright\(|\bcopyright\b", recipe.parent.name)


# A program that does what a good first start does; the word after it leaves one thing out.
MADE_UP_PROGRAM = """
import sys
from pathlib import Path
without = sys.argv[1]
given = dict(zip(sys.argv[2:], sys.argv[3:]))
settings = Path(given["--settings"])
if without != "settings" and (without == "kept" or not settings.exists()):
    settings.write_text("## all\\n[sound]\\n#music_volume = auto\\n", encoding="utf-8")
log = settings.parent / "logs/openmoo2.log"
if without != "log" and not (without == "second log" and log.exists()):
    log.parent.mkdir(exist_ok=True)
    with log.open("a", encoding="utf-8") as lines:
        lines.write("ends with code 0 after 1 s\\n")
if without != "picture":
    Path(given["--snap"]).write_bytes(b"\\x89PNG and more")
if without != "screen":
    print("import screen: data folder 'data' is empty")
print("import screen closed without a game")
sys.exit(3 if without == "code" else 0)
"""


class FirstStartTest(unittest.TestCase):
    """packaging/first_start.py with made-up programs that leave one thing out (#2533)."""

    def test_what_is_missing_is_named(self):
        for without, said in {"nothing": None, "settings": "no settings file", "log": "the first start left no log", "second log": "the second start left no log", "picture": "drew no import screen",
                              "screen": "does not say 'import screen: data folder'", "code": "ended with 3",
                              "kept": "lost a setting of the player"}.items():
            with self.subTest(without=without), tempfile.TemporaryDirectory(prefix="openmoo2 made up ") as folder:
                program = Path(folder) / "program.py"
                program.write_text(MADE_UP_PROGRAM, encoding="utf-8")
                work = Path(folder) / "Jörg"
                work.mkdir()
                faults = first_start.check([sys.executable, "-I", str(program), without], work, "en")
                if said is None:
                    self.assertEqual(faults, [])
                else:
                    self.assertIn(said, "\n".join(faults))


class DocumentNamesTest(unittest.TestCase):
    """A package has none of the documents in docs/: a text of a program says where they are (#2532)."""

    ADDRESS = "https://github.com/kejoat/open-moo2"

    def test_every_text_that_names_a_document_has_the_address(self):
        literals = re.compile(r'(?:"(?:[^"\\\n]|\\.)*"\s*)+')
        named = 0
        for file in sorted((ROOT / "src").rglob("*.cpp")):
            if file.name in ("tactical_screen.cpp", "config_old_texts.cpp"):
                continue  # the head of a file for developers, which our own tools read back; what older versions wrote
            code = re.sub(r"^\s*(//|#include).*$", "", file.read_text(encoding="utf-8"), flags=re.M)
            for text in literals.findall(code):
                if re.search(r"\bdocs/[\w./-]+\.md", text):
                    named += 1
                    self.assertIn(self.ADDRESS, text, f"{file.relative_to(ROOT)}: {text[:200]}")
        self.assertGreater(named, 3)

    def test_the_players_folders_are_listed(self):
        readme = (ROOT / "packaging/README.txt").read_text(encoding="utf-8").split("\nDeutsch\n")
        self.assertEqual(len(readme), 2)
        for part in [*readme, (ROOT / "docs/installation.md").read_text(encoding="utf-8")]:
            for folder in ("mods", "campaigns", "pictures", "own-sounds"):
                self.assertRegex(part, rf"\b{folder}\b", part[:60])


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
