# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The list of documents that tests of the game read (tested_documents.txt, #2508) is complete and holds nothing old, and ci.yml says the same.

The paths are found in the tests themselves: every piece of text that begins with docs or examples, with the pieces that a "/" puts behind it."""
import ast
import functools
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import documents  # noqa: E402

TOP = re.compile(r"(?:^|/)((?:docs|examples)(?:/[^:]*)?)$")  # a text that is a path into these folders, whatever stands before them
WORDS = re.compile(r"[\w./+-]+")
CPP = re.compile(r'R"(?P<mark>[^(\s]*)\((?P<raw>.*?)\)(?P=mark)"|"(?P<text>(?:\\.|[^"\\\n])*)"|\'(?:\\.|[^\'\\\n])\'|//[^\n]*|/\*.*?\*/', re.S)
NEXT = re.compile(r'\s*/\s*"((?:\\.|[^"\\\n])*)"')
VARIABLE = re.compile(r"\s*/\s*([A-Za-z_]\w*)")


def without_comments(source: str) -> str:
    return CPP.sub(lambda m: "" if m[0].startswith(("//", "/*")) else m[0], source)


def document_in(text: str) -> str | None:
    """The document that one piece of text names, or None. '?' at the end = it cannot be told which files are meant."""
    if not any(x in text for x in ("docs", "examples", ".md")):
        return None
    text = text.strip("/")
    if (ROOT / text).is_file() and (text.endswith(".md") or TOP.search(text)):
        return text
    if re.search(r"\s", text):
        return None  # a sentence
    top = TOP.search(text)
    if top and WORDS.fullmatch(top[1]):
        return top[1]
    if re.search(r"[{%*$]", text) and (top or text.endswith(".md")):
        return text + "?"  # put together when the program runs
    if text.endswith(".md") and "/" in text and WORDS.fullmatch(text) and (ROOT / text).parent.is_dir():
        return text  # a page beside other files of ours, not there yet or not any more
    return None


def names_in_the_loop(code: str, at: int, name: str) -> list[str] | None:
    """The texts that a loop before this place gives to the variable: for (... name ... : {"a", "b"}). None = there is no such loop."""
    loops = [m for m in re.finditer(rf"\bfor\s*\([^;{{}}]*\b{name}\b[^;{{}}]*:\s*(?=\{{)", code[:at])]
    if not loops:
        return None
    depth, start = 0, loops[-1].end()
    for m in re.finditer(r'"(?:\\.|[^"\\\n])*"|[{}]', code[start:]):
        depth += {"{": 1, "}": -1}.get(m[0], 0)
        if not depth:
            return re.findall(r'"((?:\\.|[^"\\\n])*)"', code[start:start + m.end()])
    return None


def paths_in_cpp(source: str) -> set[str]:
    """The documents a C++ file names, with the pieces that a "/" puts behind them."""
    code, found = without_comments(source), set()
    texts = [(m, m["text"] if m["text"] is not None else m["raw"]) for m in CPP.finditer(code) if m["text"] is not None or m["raw"] is not None]

    def follow(path: str, at: int) -> None:
        """Adds the path that begins here."""
        while m := NEXT.match(code, at):
            path, at = f"{path}/{m[1].strip('/')}", m.end()
        if path not in ("docs", "examples"):
            found.add(path)
        elif m := VARIABLE.match(code, at):
            files = [x for x in names_in_the_loop(code, at, m[1]) or [] if "." in x or x and (ROOT / path / x).is_dir()]
            found.update({f"{path}/{x}" if (ROOT / path / x).exists() else f"{path}/{x}?" for x in files} or {path + "/?"})
        else:
            # Only the top folder: it has a name, and every place with that name says what is read.
            named = re.search(r"(\w+)\s*(?:=|\{)[^;=]*\Z", code[:at])
            uses = [m for m in re.finditer(rf'(?<![\w"/.>:]){named[1]}\b(?!\s*(?:=[^=]|\{{))', code[at:])] if named else []
            if not uses:
                found.add(path + "/?")
            for m in uses:
                if re.match(r"\s*/", code[at + m.end():]):
                    follow(path, at + m.end())
                else:
                    found.add(path + "/?")

    end = -1
    for m, text in texts:
        path = document_in(text) if m.start() >= end else None
        if path is None:
            whole, at = text, m.end()
            while m.start() >= end and (n := NEXT.match(code, at)):  # "tests" / "fuzz" / "case.md"
                whole, at = f"{whole}/{n[1]}", n.end()
            if at > m.end() and whole.endswith(".md") and document_in(whole):
                found.add(document_in(whole))
                end = at
            continue
        if path in ("docs", "examples") or TOP.fullmatch(path) and not path.endswith((".md", "?")):
            chain = m.end()
            while n := NEXT.match(code, chain):
                chain = n.end()
            end = chain
            follow(path, m.end())
        elif not re.search(r"\(\)\s*/\s*$", code[:m.start()]) or "/" in path:  # folder() / "README.md" is another file than ours
            found.add(path)
    return found


def paths_in_python(source: str) -> set[str]:
    """The same for a Python file; a path put together with "/" is not followed but told as '?'."""
    tree, found = ast.parse(source), set()
    sentences = {id(n.value) for n in ast.walk(tree) if isinstance(n, ast.Expr)}  # docstrings
    for n in ast.walk(tree):
        if isinstance(n, ast.Constant) and isinstance(n.value, (str, bytes)) and id(n) not in sentences:
            path = document_in(n.value if isinstance(n.value, str) else n.value.decode("utf-8", "replace"))
            if path:
                found.add(path + "/?" if path in ("docs", "examples") else path)
    return found


def paths_in_cmake(source: str) -> set[str]:
    found = set()
    for word in re.findall(r"""[^\s"'();]+""", re.sub(r"#[^\n]*", "", source)):
        path = document_in(re.sub(r"^\$\{(?:PROJECT|CMAKE)_SOURCE_DIR\}/", "", word)) if "/" in word or word.endswith(".md") else None
        if path:
            found.add(path + "/?" if path in ("docs", "examples") else path)
    return found


# The recipe of the packages only copies these; no test of the game reads them, and the Python tests look after what they say.
SHIPPED = {"cmake/OpenMOO2Install.cmake": {"COMMERCIAL.md", "THIRD_PARTY_NOTICES.md"}}


@functools.cache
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
    compared = (ROOT / "original/tools/turncmp").glob("*.py")  # what the comparison with the original starts for recorded games
    for f in [*(f for f in tests if f.suffix == ".py"), *(started - {ROOT / "scripts/ci/test_packaging.py"}), *compared]:
        note(f, paths_in_python(f.read_text(encoding="utf-8")))
    recipes = [ROOT / "CMakeLists.txt", *(f for d in ("cmake", "src", "tests") for f in (ROOT / d).rglob("*") if f.name == "CMakeLists.txt" or f.suffix == ".cmake")]
    for f in recipes:
        if "vcpkg-ports" in f.parts:  # recipes for libraries of others: a docs/ there is the library's own
            continue
        note(f, paths_in_cmake(f.read_text(encoding="utf-8", errors="replace")) - SHIPPED.get(f.relative_to(ROOT).as_posix(), set()))
    return found


def on_the_list(path: str, entries: list[str]) -> list[str]:
    """The lines of the list that hold all of this path. Only a line with a slash at its end is a folder: ci.yml, the landing and documents.py
    compare the others as a whole, so a name that merely begins like one is not on the list."""
    return [x for x in entries if path == x or x.endswith("/") and (path + "/").startswith(x)]


def readers_of(name: str, found: dict[str, list[str]]) -> list[str]:
    """The files of the tests that may read this document: they name it, or a folder above it. Of the latter only those are let go
    that ask every file for its kind and never name this kind."""
    out = set()
    for path, files in found.items():
        if path == name:
            out.update(files)
        elif name.startswith(path.rstrip("?/") + "/"):
            for f in files:
                code = without_comments((ROOT / f).read_text(encoding="utf-8", errors="replace"))
                if "extension()" not in code or Path(name).suffix in code:
                    out.add(f)
    return sorted(out)


class List(unittest.TestCase):
    def test_every_document_that_a_test_reads_is_on_the_list(self):
        entries, found = documents.tested(), read_by_the_tests()
        missing = {path: files for path, files in found.items() if not on_the_list(path, entries)}
        self.assertEqual({}, missing, "add these paths to scripts/ci/tested_documents.txt and to the paths of ci.yml ('?' = this test cannot tell "
                                      "which files are meant: write the whole path in one place). A made-up file of a test with the name of one of ours, such as "
                                      "README.md: give it another name, never put it on the list")

    def test_nothing_old_is_on_the_list(self):
        used = {x for path in read_by_the_tests() for x in on_the_list(path, documents.tested())}
        entries = [x for x in documents.tested() if not x.startswith("!")]
        self.assertEqual([], [x for x in entries if x not in used], "no test names these any more: take them out of the list and of ci.yml")
        for x in entries:
            self.assertTrue((ROOT / x).is_dir() if x.endswith("/") else (ROOT / x).is_file(), x)

    def test_a_name_that_only_begins_like_a_line_is_not_on_the_list(self):
        entries = ["docs/configuration.md", "docs/tools/", "!docs/tools/balance.json"]
        for path, want in (("docs/configuration.md", ["docs/configuration.md"]), ("docs/configuration.md.example", []), ("docs/configuration.md/x", []),
                           ("docs/tools", ["docs/tools/"]), ("docs/tools/replay.md", ["docs/tools/"]), ("docs/tools-old/x.md", [])):
            with self.subTest(path):
                self.assertEqual(want, on_the_list(path, entries))
                if path != "docs/tools":  # a folder; for files: what the landing and ci.yml make of the same name
                    self.assertEqual(bool(want), not documents.is_document(path, entries))

    def test_no_test_reads_a_file_that_is_taken_out(self):
        for name in (x[1:] for x in documents.tested() if x.startswith("!")):
            with self.subTest(name):
                self.assertTrue((ROOT / name).is_file(), "it is gone: take the line out of the list and of ci.yml")
                self.assertTrue(on_the_list(name, documents.tested()), "it lies in no folder of the list, so the line says nothing")
                self.assertEqual([], readers_of(name, read_by_the_tests()), "a test of the game may read it: take its line with ! out of the list and of ci.yml")

    def test_who_may_read_a_file(self):
        """A test that names the file, or one that reads a folder above it and does not leave this kind of file out."""
        with tempfile.TemporaryDirectory() as d:
            name = str(Path(d) / "a_test.cpp")
            for code, path, want in (('if (e.extension() == ".md")', "docs/tools", []), ('if (e.extension() == ".json")', "docs/tools", [name]),
                                     ('open(folder() / "balance.json")', "docs/tools", [name]), ("read_all(folder());", "docs/tools", [name]), ("", "docs/tools/balance.json", [name]), ('".json"', "docs/modding", [])):
                with self.subTest(code, path=path):
                    Path(name).write_text(code, encoding="utf-8")
                    self.assertEqual(want, readers_of("docs/tools/balance.json", {path: [name]}))

    def test_ci_starts_for_the_same_files(self):
        """ci.yml cannot read a file for its paths; so they are written there again and compared here, for every file we have."""
        text = (ROOT / ".github/workflows/ci.yml").read_text(encoding="utf-8")
        lines = [x for x in text.partition("    paths:\n")[2].partition("  workflow_dispatch:")[0].splitlines() if not x.strip().startswith("#")]
        self.assertEqual([], [x for x in lines if not re.fullmatch(r'      - "[^"]+"', x)], "write every path as '      - \"path\"' without a remark behind it")
        patterns = [x[9:-1] for x in lines]
        self.assertEqual(["**", "!**/*.md", "!docs/**", "!website/**", "!.github/FUNDING.yml", *(x + "**" if x.endswith("/") else x for x in documents.tested())], patterns)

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
                ('const auto docs = root / "docs";\nfor (auto n : {"nothing.md"}) { read(docs / n); }', {"docs/nothing.md?"}),
                ('const auto docs = root / "docs";\nread("docs/design/x");\nread(docs / "b.md");', {"docs/design/x", "docs/b.md"}),
                ('walk(root / "docs");', {"docs/?"}),
                ('const auto docs = root / "docs";\nread(docs / "b.md");\nwalk(docs);', {"docs/b.md", "docs/?"}),
                ('const auto docs = root / "docs";\nread(docs / "b.md");\nread_page(docs, "design/new.md");', {"docs/b.md", "docs/?"}),
                ('const auto docs = root / "docs";\nfor (auto n : {"campaign-first.md", "gone.md"}) { read(docs / n); }', {"docs/campaign-first.md", "docs/gone.md?"}),
                ('void f(const char* n) { read(root / "docs" / n); }', {"docs/?"}),
                ('format("docs/{}.md", x)', {"docs/{}.md?"}),
                ('format("{}/docs/design/new.md", DIR)', {"docs/design/new.md"}),
                ('open("../docs/design/new+old.md")', {"docs/design/new+old.md"}),
                ('read(DIR "/THIRD_PARTY_NOTICES.md"); read("tests/campaign/notes.md");', {"THIRD_PARTY_NOTICES.md", "tests/campaign/notes.md"}),
                ('read(fs::path(DIR) / "THIRD_PARTY_NOTICES.md"); read(root / "tests" / "campaign" / "notes.md");', {"THIRD_PARTY_NOTICES.md", "tests/campaign/notes.md"}),
                ('const auto docs = root / "docs";\nfor (auto n : {"campaign-first.md", "tools", "de"}) { read(docs / n); }', {"docs/campaign-first.md", "docs/tools"}),
                ('read(tools_docs() / "README.md"); write("no/folder/of/ours.md"); write("notes.md");', set()),
                ('R"(docs/raw.md)"', {"docs/raw.md"}),
                ('// see "docs/a.md"\n/* "docs/b.md" */ int x; // docs/c.md', set()),
                ('CHECK(has(text, "docs/design/replay.md).\\n"));', set()),
                ('TEST_CASE("the table in docs/a.md")', set()),
                ('"docstring" "examples" / "mods" / "x"', {"examples/mods/x"})):
            with self.subTest(source):
                self.assertEqual(want, paths_in_cpp(source))

    def test_python_and_cmake(self):
        self.assertEqual({"docs/a.md", "docs/?"}, paths_in_python('"""docs/no.md is named."""\nread(ROOT / "docs/a.md")\nread(ROOT / "docs" / "b.md")\n'))
        self.assertEqual({"docs/x", "docs/**/*.md?", "docs/b", "*.md?"}, paths_in_python('a("../docs/x")\nglob("docs/**/*.md")\nc(b"docs/b")\nrglob("*.md")\n'))
        self.assertEqual({"docs/a.md"}, paths_in_cmake('# docs/no.md\nset(X "${PROJECT_SOURCE_DIR}/docs/a.md")\n'))
        self.assertEqual({"docs/?", "${DOCS}/design/new.md?"}, paths_in_cmake('set(DOCS "${PROJECT_SOURCE_DIR}/docs")\nfile(READ "${DOCS}/design/new.md" X)\n'))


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

    def test_a_file_that_is_taken_out_of_its_folder(self):
        new = self.commit({"docs/tools/balance.json": "{}\n"})
        self.assertEqual((0, []), self.ask(self.base, new))
        more = self.commit({"docs/tools/balance.json": "[]\n", "docs/tools/balance.json5": "x\n", "docs/tools/balance.md": "x\n"})
        self.assertEqual((1, ["docs/tools/balance.json5", "docs/tools/balance.md"]), self.ask(new, more))

    def test_a_source_that_moves_into_the_documents(self):
        new = self.commit({"docs/a.cpp": "b\n" * 30}, remove=["src/a.cpp"])
        self.assertEqual((1, ["src/a.cpp"]), self.ask(self.base, new))

    def test_an_error_is_no_document(self):
        self.assertEqual((2, []), self.ask(self.base, "0" * 40))


if __name__ == "__main__":
    unittest.main()
