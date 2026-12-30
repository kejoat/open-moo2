# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The list of documents that tests of the game read (tested_documents.txt, #2508) is complete and holds nothing old, and ci.yml says the same.

The paths are found in the tests themselves: every piece of text that begins with docs or examples, with the pieces that a "/" puts behind it."""
import ast
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import documents  # noqa: E402

TOP = r"/?(?:docs|examples)(?=/|\Z)"  # how a path into these folders begins
CPP = re.compile(r'R"(?P<mark>[^(\s]*)\((?P<raw>.*?)\)(?P=mark)"|"(?P<text>(?:\\.|[^"\\\n])*)"|\'(?:\\.|[^\'\\\n])\'|//[^\n]*|/\*.*?\*/', re.S)
NEXT = re.compile(r'\s*/\s*"((?:\\.|[^"\\\n])*)"')
VARIABLE = re.compile(r"\s*/\s*[A-Za-z_]\w*")


def without_comments(source: str) -> str:
    return CPP.sub(lambda m: "" if m[0].startswith(("//", "/*")) else m[0], source)


def paths_in_cpp(source: str) -> set[str]:
    """The documents a C++ file names. '?' at the end = it cannot be told which files below that are meant."""
    code, found = without_comments(source), set()
    texts = [(m, m["text"] if m["text"] is not None else m["raw"]) for m in CPP.finditer(code) if m["text"] is not None or m["raw"] is not None]

    def follow(path: str, at: int) -> tuple[str, int]:
        while m := NEXT.match(code, at):
            path, at = f"{path}/{m[1].strip('/')}", m.end()
        return path, at

    def add(path: str, at: int) -> None:
        if path not in ("docs", "examples"):
            found.add(path)
            return
        # Only the top folder: it has a name, and the rest of the path stands where that name is used.
        named = re.search(r"(\w+)\s*(?:=|\{)[^;=]*\Z", code[:at])
        uses = [follow(path, m.end()) for m in re.finditer(rf"(?<![\w\"/.]){named[1]}(?=\s*/)", code)] if named else []
        for deeper, end in uses:
            if deeper != path:
                found.add(deeper)
            elif VARIABLE.match(code, end):  # a list of names: those that are files there
                files = {f"{path}/{x}" for _, x in texts if x and re.fullmatch(r"[\w./-]+", x) and (ROOT / path / x).is_file()}
                found.update(files or {path + "/?"})
        if not uses:
            found.add(path + "/?")

    end = -1
    for m, text in texts:
        if m.start() < end or not re.match(TOP, text):
            continue
        if not re.fullmatch(r"[\w./-]+", text):
            if re.search(r"[{%*]", text):  # put together at run time; any other sign = a sentence that names a document
                found.add(text.strip("/") + "?")
            continue
        path, end = follow(text.strip("/"), m.end())
        add(path, end)
    return found


def paths_in_python(source: str) -> set[str]:
    """The same for a Python file; a path put together with "/" is not followed but told as '?'."""
    texts = {n.value for n in ast.walk(ast.parse(source)) if isinstance(n, ast.Constant) and isinstance(n.value, str) and re.match(TOP, n.value)}
    return {x.strip("/") + ("/?" if x.strip("/") in ("docs", "examples") else "") for x in texts if re.fullmatch(r"[\w./-]+", x)}


def paths_in_cmake(source: str) -> set[str]:
    code = re.sub(r"#[^\n]*", "", source)
    return {m[1].rstrip("/") for m in re.finditer(r'(?<![\w-])((?:docs|examples)/[\w./-]*)', code)}


def read_by_the_tests() -> dict[str, list[str]]:
    """Every document that the build or a test of the game names -> the files that name it."""
    found: dict[str, list[str]] = {}

    def note(file: Path, paths: set[str]) -> None:
        for path in paths:
            found.setdefault(path, []).append(file.relative_to(ROOT).as_posix())

    tests = [f for f in (ROOT / "tests").rglob("*") if f.is_file()]
    for f in tests:
        if f.suffix in (".cpp", ".hpp", ".h", ".c", ".inc"):
            note(f, paths_in_cpp(f.read_text(encoding="utf-8", errors="replace")))
    cmake = (ROOT / "tests/CMakeLists.txt").read_text(encoding="utf-8")
    started = {ROOT / x for x in re.findall(r"(?:scripts|original/tools)/[\w/]+\.py", cmake)} | {ROOT / "scripts/ci" / x for x in re.findall(r"-p (test_\w+\.py)", cmake)}
    # Of test_packaging.py ctest runs one class only, which reads the build script (test_tested_before.py watches over that).
    for f in [*(f for f in tests if f.suffix == ".py"), *(started - {ROOT / "scripts/ci/test_packaging.py"})]:
        note(f, paths_in_python(f.read_text(encoding="utf-8")))
    recipes = [ROOT / "CMakeLists.txt", *(f for d in ("cmake", "src", "tests") for f in (ROOT / d).rglob("*") if f.name == "CMakeLists.txt" or f.suffix == ".cmake")]
    for f in recipes:
        if "vcpkg-ports" in f.parts:  # recipes for libraries of others: a docs/ there is the library's own
            continue
        note(f, paths_in_cmake(f.read_text(encoding="utf-8", errors="replace")))
    return found


def on_the_list(path: str, entries: list[str]) -> list[str]:
    """The lines of the list that hold all of this path."""
    return [x for x in entries if (path + "/").startswith(x) or path == x]


class List(unittest.TestCase):
    def test_every_document_that_a_test_reads_is_on_the_list(self):
        entries, found = documents.tested(), read_by_the_tests()
        missing = {path: files for path, files in found.items() if not on_the_list(path, entries)}
        self.assertEqual({}, missing, "add these paths to scripts/ci/tested_documents.txt and to the paths of ci.yml ('?' = this test cannot tell "
                                      "which files are meant: write the whole path in one place)")

    def test_nothing_old_is_on_the_list(self):
        used = {x for path in read_by_the_tests() for x in on_the_list(path, documents.tested())}
        self.assertEqual([], [x for x in documents.tested() if x not in used], "no test names these any more: take them out of the list and of ci.yml")
        for x in documents.tested():
            self.assertTrue((ROOT / x).is_dir() if x.endswith("/") else (ROOT / x).is_file(), x)

    def test_ci_starts_for_the_same_files(self):
        """ci.yml cannot read a file for its paths; so they are written there again and compared here, for every file we have."""
        text = (ROOT / ".github/workflows/ci.yml").read_text(encoding="utf-8")
        patterns = re.findall(r'^      - "([^"]+)"$', text.partition("    paths:\n")[2].partition("  workflow_dispatch:")[0], re.M)
        self.assertEqual("**", patterns[0])
        self.assertEqual([x + "**" if x.endswith("/") else x for x in documents.tested()], [x for x in patterns[1:] if not x.startswith("!")])

        def starts(name):
            answer = False
            for p in patterns:  # the last one that fits decides
                rule = re.escape(p.lstrip("!")).replace(r"\*\*/", "(?:.*/)?").replace(r"\*\*", ".*").replace(r"\*", "[^/]*")
                if re.fullmatch(rule, name):
                    answer = not p.startswith("!")
            return answer
        names = subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, capture_output=True, encoding="utf-8", check=True).stdout.split("\0")
        names = [x for x in names if x and x != ".github/FUNDING.yml"] + ["docs/new.md", "docs/modding/new.png", "src/new.md", "docs/tools.md", "new.cpp"]
        self.assertGreater(len(names), 1000)
        self.assertEqual([], [x for x in names if starts(x) == documents.is_document(x, documents.tested(), website=True)])


class Finder(unittest.TestCase):
    """The search finds each way in which a test may write a path."""

    def test_cpp(self):
        for source, want in (
                ('fs::path(DIR) / "docs/design/a.md"', {"docs/design/a.md"}),
                ('fs::path(DIR) / "docs" / "design" /\n    "a.md", x', {"docs/design/a.md"}),
                ('fs::path(DIR) / "docs/design/b" / name', {"docs/design/b"}),
                ('std::ifstream in(DIR "/docs/a.md");', {"docs/a.md"}),
                ('const auto docs = fs::path{DIR} / "docs";\nread(docs / "design" / "x" / "y");\nread(docs / "b.md");', {"docs/design/x/y", "docs/b.md"}),
                ('const auto docs = root / "docs";\nfor (auto n : {"campaign-first.md", "de"}) { read(docs / n); }', {"docs/campaign-first.md"}),
                ('const auto docs = root / "docs";\nfor (auto n : {"nothing.md"}) { read(docs / n); }', {"docs/?"}),
                ('const auto docs = root / "docs";\nread("docs/design/x");\nread(docs / "b.md");', {"docs/design/x", "docs/b.md"}),
                ('walk(root / "docs");', {"docs/?"}),
                ('format("docs/{}.md", x)', {"docs/{}.md?"}),
                ('R"(docs/raw.md)"', {"docs/raw.md"}),
                ('// see "docs/a.md"\n/* "docs/b.md" */ int x; // docs/c.md', set()),
                ('CHECK(has(text, "docs/design/replay.md).\\n"));', set()),
                ('TEST_CASE("the table in docs/a.md")', set()),
                ('"docstring" "examples" / "mods" / "x"', {"examples/mods/x"})):
            with self.subTest(source):
                self.assertEqual(want, paths_in_cpp(source))

    def test_python_and_cmake(self):
        self.assertEqual({"docs/a.md", "docs/?"}, paths_in_python('"""docs/no.md is named."""\nread(ROOT / "docs/a.md")\nread(ROOT / "docs" / "b.md")\n'))
        self.assertEqual({"docs/a.md"}, paths_in_cmake('# docs/no.md\nset(X "${PROJECT_SOURCE_DIR}/docs/a.md")\n'))


class Documents(unittest.TestCase):
    """documents.py on a made-up repository."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.addCleanup(tmp.cleanup)
        self.repo = Path(tmp.name)
        self.git("init", "-q", "-b", "main")
        self.base = self.commit({"docs/plain.md": "a\n" * 30, "src/a.cpp": "b\n" * 30, "website/a.md": "c\n"})

    def git(self, *args):
        r = subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.com", "-c", "commit.gpgsign=false", *args], cwd=self.repo, capture_output=True,
                           text=True, check=False)
        self.assertEqual(0, r.returncode, r.stderr)
        return r.stdout.strip()

    def commit(self, files, remove=()):
        for name, text in files.items():
            (self.repo / name).parent.mkdir(parents=True, exist_ok=True)
            (self.repo / name).write_text(text, encoding="utf-8", newline="\n")
        for name in remove:
            (self.repo / name).unlink()
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "x")
        return self.git("rev-parse", "HEAD")

    def ask(self, *args):
        r = subprocess.run([sys.executable, "-I", str(documents.LIST.with_name("documents.py")), *args], cwd=self.repo, capture_output=True, text=True, check=False)
        return r.returncode, r.stdout.split()

    def test_what_counts_as_code(self):
        example = "docs/design/campaign-format/one-map/campaign.json"
        for files, want, site in (
                ({"docs/plain.md": "x\n"}, (0, []), (0, [])), ({"README.md": "x\n", "docs/re/labels.csv": "x\n"}, (0, []), (0, [])),
                ({example: "{}\n"}, (1, [example]), (1, [example])), ({"docs/plain.md": "y\n", "docs/configuration.md": "x\n"}, (1, ["docs/configuration.md"]),) * 1 + ((1, ["docs/configuration.md"]),),
                ({"docs/configuration.md.bak": "x\n"}, (0, []), (0, [])), ({"src/b.cpp": "x\n"}, (1, ["src/b.cpp"]), (1, ["src/b.cpp"])),
                ({"website/b.json": "x\n"}, (1, ["website/b.json"]), (0, []))):
            with self.subTest(list(files)):
                self.git("checkout", "-q", "--detach", self.base)
                new = self.commit(files)
                self.assertEqual((want, site), (self.ask(self.base, new), self.ask(self.base, new, "--website")))

    def test_a_source_that_moves_into_the_documents(self):
        new = self.commit({"docs/a.cpp": "b\n" * 30}, remove=["src/a.cpp"])
        self.assertEqual((1, ["src/a.cpp"]), self.ask(self.base, new))

    def test_an_error_is_no_document(self):
        self.assertEqual((2, []), self.ask(self.base, "0" * 40))


if __name__ == "__main__":
    unittest.main()
