# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of scripts/check_libraries.py: a made-up project and made-up version lists, nothing goes over the net."""
import json
import pathlib
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
import check_libraries as cl  # noqa: E402

OLD = "a" * 40
PIN = "b" * 40
VCPKG = f"{cl.RAW}/microsoft/vcpkg"

# What the made-up lists answer: address -> content, or the address a page leads to.
PAGES = {
    f"{VCPKG}/{OLD}/versions/baseline.json": {"default": {
        "sdl3": {"baseline": "3.4.0"}, "spdlog": {"baseline": "1.0", "port-version": 1},
        "fmt": {"baseline": "12.0"}, "helper": {"baseline": "1"}, "onlylinux": {"baseline": "2.0", "port-version": 1}}},
    f"{VCPKG}/master/versions/baseline.json": {"default": {
        "sdl3": {"baseline": "3.5.0"}, "spdlog": {"baseline": "1.0", "port-version": 2}, "fmt": {"baseline": "12.0"}}},
    f"{VCPKG}/{OLD}/ports/sdl3/vcpkg.json": {
        "dependencies": [{"name": "helper", "host": True}],
        "default-features": [{"name": "sound", "platform": "linux"}],
        "features": {"sound": {"dependencies": ["onlylinux"]}, "unused": {"dependencies": ["missing"]}}},
    f"{VCPKG}/{OLD}/ports/spdlog/vcpkg.json": {"dependencies": ["fmt", {"name": "onlymac", "platform": "osx"}]},
    f"{VCPKG}/{OLD}/ports/fmt/vcpkg.json": {},
    f"{VCPKG}/{OLD}/ports/onlylinux/vcpkg.json": {},
    f"{cl.GITHUB}/libsdl-org/SDL/releases/latest": "https://github.com/libsdl-org/SDL/releases/tag/release-3.4.0",
    f"{cl.GITHUB}/gabime/spdlog/releases/latest": "https://github.com/gabime/spdlog/releases/tag/v1.0",
    f"{cl.GITHUB}/fmtlib/fmt/releases/latest": "https://github.com/fmtlib/fmt/releases/tag/12.1",
    f"{cl.GITHUB}/lua/lua/releases/latest": "https://github.com/lua/lua/releases",
    f"{cl.GITHUB}/lua/lua/tags.atom": "".join(
        f"<id>tag:github.com,2008:Repository/1/{t}</id>" for t in ("v5.4.9", "v5.5.2", "v5.6.0-rc1")),
    f"{cl.GITHUB}/google/wuffs/tags.atom": "".join(
        f"<id>tag:github.com,2008:Repository/1/{t}</id>" for t in ("v0.4.0-alpha.9", "v0.4.0-alpha.14", "v0.3.6", "spin-in-v0.9")),
    f"{cl.GITHUB}/some/action/releases/latest": "https://github.com/some/action/releases/tag/v2.0.0",
    f"{cl.GITHUB}/some/tool/releases/latest": "https://github.com/some/tool/releases/tag/tool%2B2",
    f"{cl.GITHUB}/some/loader/commits.atom": f"<id>tag:github.com,2008:Grit::Commit/{'c' * 40}</id>",
    f"{cl.GITHUB}/xiph/vorbis/commits.atom": f"<id>tag:github.com,2008:Grit::Commit/{'d' * 40}</id>",
    "https://registry.npmjs.org/astro/latest": {"version": "7.0.0"},
    f"{cl.GITLAB}/api/v4/projects/libdecor%2Flibdecor/repository/tags": [
        {"name": "0.2.5"}, {"name": "0.3.0-rc1"}, {"name": "0.2.10"}],
}
PINS = (cl.Pin(cl.RESEARCH, "loader", "scripts/get.ps1", r"Commit = '([0-9a-f]{40})'", "commit:some/loader"),)


def answer(url: str) -> cl.Answer:
    """The made-up net; an address that is not listed is not there."""
    if url not in PAGES:
        raise cl.CheckError(f"{url}: HTTP 404")
    page = PAGES[url]
    if not isinstance(page, str):
        return cl.Answer(url, json.dumps(page).encode())
    return cl.Answer(page if page.startswith("https://") else url, page.encode())


class ProjectTest(unittest.TestCase):
    """Reads a made-up project folder."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = pathlib.Path(folder.name)
        self.write("vcpkg.json", json.dumps({"builtin-baseline": OLD, "dependencies": [
            "sdl3", "spdlog", "openmoo2-lua", {"name": "sdl3", "features": ["vulkan"], "platform": "linux"}]}))
        self.write("cmake/vcpkg-ports/openmoo2-lua/vcpkg.json", json.dumps({"name": "openmoo2-lua", "version": "5.5.1"}))
        self.write("website/package.json", json.dumps({"dependencies": {"astro": "7.0.0"}}))
        self.write("website/package-lock.json", json.dumps({"packages": {"node_modules/astro": {"version": "7.0.0"}}}))
        self.write(".github/workflows/ci.yml", f"  - uses: some/action/part@{PIN} # v1.2.0\n")
        self.write("scripts/get.ps1", "$u = 'https://github.com/some/tool/releases/download/tool%2B1/a.zip'\n"
                                      f"$Commit = '{PIN}'\n")
        self.write("THIRD_PARTY_NOTICES.md", "| SDL3 |\n| spdlog |\n| Lua 5.5.1 |\n| `astro` | 7.0.0 |\n")

    def write(self, name: str, text: str):
        """One file of the made-up project."""
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def rows(self, fetch=answer):
        """The report as name -> row, and what could not be read."""
        rows, errors = cl.collect(self.root, fetch, PINS)
        return {r.name: r for r in rows}, errors

    def test_every_kind_of_pin_is_compared(self):
        rows, errors = self.rows()
        self.assertEqual(errors, [])
        self.assertEqual({n: (r.used, r.newest, r.state) for n, r in rows.items()}, {
            "openmoo2-lua": ("5.5.1", "v5.5.2", "newer"),       # no release: the highest tag that is no preview
            "sdl3": ("3.4.0", "3.5.0", "look"),                 # vcpkg is ahead of the project's own releases
            "spdlog": ("1.0#1", "1.0#2", "newer"),
            "fmt": ("12.0", "12.0", "newer"),                   # the project is ahead of vcpkg
            "onlylinux": ("2.0#1", "removed", "look"),
            "astro": ("7.0.0", "7.0.0", "current"),
            "some/action": ("v1.2.0", "v2.0.0", "newer"),
            "tool": ("tool+1", "tool+2", "newer"),
            "loader": (PIN, "c" * 40, "look"),
        })
        self.assertEqual(rows["fmt"].project, "12.1")

    def test_protobuf_counts_without_its_main_version(self):
        """7.36.2 of vcpkg is v36.2 of the project; only v36.3 would be newer."""
        def with_protobuf(project, newest="7.36.2"):
            def fetch(url):
                if url.endswith("/versions/baseline.json"):
                    lists = json.loads(answer(url).body)
                    lists["default"]["protobuf"] = {"baseline": newest if "/master/" in url else "7.36.2"}
                    return cl.Answer(url, json.dumps(lists).encode())
                if url.endswith("/ports/protobuf/vcpkg.json"):
                    return cl.Answer(url, b"{}")
                if "protocolbuffers/protobuf/releases/latest" in url:
                    return cl.Answer(f"{cl.GITHUB}/protocolbuffers/protobuf/releases/tag/{project}", b"")
                return answer(url)
            self.write("vcpkg.json", json.dumps({"builtin-baseline": OLD, "dependencies": ["protobuf"]}))
            return self.rows(fetch)[0]["protobuf"].state
        self.assertEqual(with_protobuf("v36.2"), "current")
        self.assertEqual(with_protobuf("v36.3"), "newer")
        self.assertEqual(with_protobuf("v37.1", "7.37.1"), "newer")

    def test_a_preview_is_compared_with_previews(self):
        """An own port that is a preview: a newer preview counts, an older whole version does not."""
        self.write("cmake/vcpkg-ports/openmoo2-wuffs/vcpkg.json",
                   json.dumps({"name": "openmoo2-wuffs", "version-semver": "0.4.0-alpha.13"}))
        row = self.rows()[0]["openmoo2-wuffs"]
        self.assertEqual((row.newest, row.state), ("v0.4.0-alpha.14", "newer"))

    def test_an_own_port_can_be_one_state_of_a_repository(self):
        """Its commit is compared, not the day in its version: that lies behind every release."""
        self.write("cmake/vcpkg-ports/openmoo2-vorbis/vcpkg.json",
                   json.dumps({"name": "openmoo2-vorbis", "version-date": "2026-08-04"}))
        self.write("cmake/vcpkg-ports/openmoo2-vorbis/portfile.cmake", f"vcpkg_from_github(\n    REF {PIN}\n)\n")
        row = self.rows()[0]["openmoo2-vorbis"]
        self.assertEqual((row.used, row.newest, row.state), (PIN, "d" * 40, "look"))

    def test_an_own_port_can_come_from_gitlab(self):
        self.write("cmake/vcpkg-ports/wayland/vcpkg.json", json.dumps({"name": "wayland", "version": "0.2.5"}))
        row = self.rows()[0]["wayland"]
        self.assertEqual((row.newest, row.state), ("0.2.10", "newer"))

    def test_a_list_that_does_not_answer_is_named(self):
        def broken(url):
            if "npmjs" in url or "/master/" in url:
                raise cl.CheckError(f"{url}: HTTP 500")
            return answer(url)
        rows, errors = self.rows(broken)
        self.assertEqual((rows["astro"].state, rows["sdl3"].state), ("not read", "not read"))
        self.assertEqual(rows["tool"].state, "newer")  # the others are still compared
        self.assertEqual(len(errors), 2)

    def test_offline_asks_nothing(self):
        with mock.patch.object(cl.urllib.request, "urlopen", side_effect=AssertionError("asked the net")):
            rows, errors = self.rows(None)
        self.assertEqual(errors, [])
        self.assertEqual({r.state for r in rows.values()}, {"not asked"})

    def test_a_pin_that_is_gone_is_an_error(self):
        self.write("scripts/get.ps1", "nothing")
        with self.assertRaisesRegex(cl.CheckError, "loader: no version in scripts/get.ps1"):
            self.rows()

    def test_notices(self):
        rows = cl.collect(self.root, None, PINS)[0]
        self.assertEqual(cl.check_notices(self.root, rows), [])
        self.write("THIRD_PARTY_NOTICES.md", "| SDL3 |\n| spdlog |\n| `astro` | 7.0.01 |\n")
        self.assertEqual(cl.check_notices(self.root, rows), [
            "THIRD_PARTY_NOTICES.md does not name openmoo2-lua",
            "THIRD_PARTY_NOTICES.md names astro without the version we use (7.0.0)"])


class PartsTest(unittest.TestCase):
    """Single functions."""

    def test_versions(self):
        for used, newest, state in (("1.2", "1.2.0", "current"), ("v1.9", "1.10", "newer"), ("2.0#3", "2.0#4", "newer"),
                                    ("is-7_1_1", "is-7_2_0", "newer"), ("3.0", "2.9", "current"), ("1.0#9", "1.1", "newer"),
                                    ("1.0", "continuous", "look")):
            self.assertEqual(cl.compare(used, newest), state, (used, newest))

    def test_platforms(self):
        windows, linux = cl.SYSTEMS
        for text, on_windows, on_linux in (("linux", False, True), ("!windows", False, True), ("windows | linux", True, True),
                                           ("(!windows | mingw) & !emscripten", False, True), ("osx, x64", True, True)):
            self.assertEqual((cl.platform_holds(text, windows), cl.platform_holds(text, linux)), (on_windows, on_linux), text)
        for text in ("(windows", "windows linux", "&"):
            with self.assertRaises(cl.CheckError):
                cl.platform_holds(text, linux)

    def test_a_request_says_nothing_about_us(self):
        with mock.patch.object(cl.urllib.request, "urlopen") as urlopen:
            cl.http_get("https://example.org/list")
        request = urlopen.call_args.args[0]
        self.assertEqual(request.header_items(), [("User-agent", "version-check")])
        self.assertIsNone(request.data)

    def test_this_repository(self):
        """Every pin of the real files is found, every library has its version list and stands in the notices."""
        rows, errors = cl.collect(cl.ROOT, None)
        self.assertEqual(errors, [])
        self.assertEqual(cl.check_notices(cl.ROOT, rows), [])
        self.assertEqual([r.name for r in rows if r.source == "github:"], [])
        self.assertLessEqual({r.name for r in rows if r.group == "vcpkg"}, set(cl.UPSTREAM))


if __name__ == "__main__":
    unittest.main()
