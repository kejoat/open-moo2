# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Lists every library and tool of others that the project uses: our version and the newest one (#1241, docs/release.md).

It only reports and never changes a file. It reads the pins in the repository (vcpkg.json with the ports it needs, own
ports in cmake/vcpkg-ports, the website's lock file, the workflows, the packaging and tool scripts, files kept in the
repository) and asks public version lists for the newest version. A request holds nothing but the address of the list
and a general program name: no account, no token, no name of this project. `--offline` asks nothing.

Run: py -3 -I scripts/check_libraries.py [--markdown] [--offline] [--verbose]
Exit code: 0 = every list was read (also when something is newer), 1 = a pin or THIRD_PARTY_NOTICES.md needs a look,
2 = a version list could not be read, so the report has gaps.
"""
import argparse
import dataclasses
import json
import logging
import pathlib
import re
import sys
import urllib.error
import urllib.parse
import urllib.request
from collections.abc import Callable

log = logging.getLogger("libraries")

ROOT = pathlib.Path(__file__).resolve().parent.parent
HEADERS = {"User-Agent": "version-check"}  # says nothing about who asks
RAW = "https://raw.githubusercontent.com"
GITHUB = "https://github.com"  # its pages and feeds: the interface for programs allows only 60 questions an hour


@dataclasses.dataclass(frozen=True)
class Answer:
    """What came back: the address after all redirects, and the content."""
    url: str
    body: bytes


Fetch = Callable[[str], Answer]

# Where the projects publish: the package manager can be behind them. A new library in vcpkg.json needs its line here.
UPSTREAM = {
    "spdlog": "gabime/spdlog",
    "fmt": "fmtlib/fmt",
    "cpptrace": "jeremy-rifkin/cpptrace",
    "libdwarf": "davea42/libdwarf-code",
    "catch2": "catchorg/Catch2",
    "sdl3": "libsdl-org/SDL",
    "lua": "lua/lua",
    "flac": "xiph/flac",
    "vorbis": "xiph/vorbis",
    "wuffs": "google/wuffs",
    "inter": "rsms/inter",
    "openal": "kcat/openal-soft",
    "gns": "ValveSoftware/GameNetworkingSockets",
    "libsodium": "jedisct1/libsodium",
    "protobuf": "protocolbuffers/protobuf",
    "abseil": "abseil/abseil-cpp",
}
# vcpkg puts the main version of the C++ part in front (7.36.2), the project's releases leave it out (v36.2).
WITHOUT_MAIN = {"protobuf"}
# Own ports whose project publishes on gitlab.freedesktop.org. `wayland` stands for the header of libdecor (#1578).
GITLAB = "https://gitlab.freedesktop.org"
GITLAB_PROJECTS = {"wayland": "libdecor/libdecor"}


@dataclasses.dataclass(frozen=True)
class Pin:
    """A version that stands in the text of one file; the first group of `pattern` is the version."""
    group: str
    name: str
    file: str
    pattern: str
    source: str  # "github:OWNER/REPO", "commit:OWNER/REPO", "pypi:NAME", "node" or "python"


# Files of others kept in this repository (group KEPT; none yet) and versions that no general rule below finds.
KEPT = "kept in the repository"
BUILD, WEBSITE, RESEARCH = "build and packages", "website", "tools for the original"
PINS = (
    Pin(BUILD, "clang-format", ".github/workflows/ci.yml", r"clang-format~=([\d.]+)", "pypi:clang-format"),
    Pin(BUILD, "Python (server)", ".github/workflows/ci.yml", r'python-version: "([\d.]+)"', "python"),
    Pin("own port of vcpkg", "libogg", "cmake/vcpkg-ports/openmoo2-vorbis/portfile.cmake", r"libogg-([\d.]+)\.tar", "github:xiph/ogg"),
    Pin(WEBSITE, "Node.js (server)", ".github/workflows/pages.yml", r'node-version: "([\d.]+)"', "node"),
    Pin(RESEARCH, "unicorn", "original/tools/oracle/requirements.txt", r"unicorn==([\d.]+)", "pypi:unicorn"),
    Pin(RESEARCH, "Gradle", "original/tools/ghidra/build-lx-loader.ps1", r"\$GradleVer = '([\d.]+)'",
        "github:gradle/gradle"),
    Pin(RESEARCH, "ghidra-lx-loader", "original/tools/ghidra/build-lx-loader.ps1", r"\$Commit = '([0-9a-f]{40})'",
        "commit:oshogbo/ghidra-lx-loader"),
)
# Files with addresses of downloads (github.com/OWNER/REPO/releases/download/TAG/...).
DOWNLOADS = ((".github/workflows/*.yml", BUILD), ("packaging/**/*.sh", BUILD), ("packaging/**/*.ps1", BUILD),
             ("scripts/*.ps1", RESEARCH))


@dataclasses.dataclass
class Row:
    """One line of the report."""
    group: str
    name: str
    used: str
    source: str
    newest: str = ""   # what can be taken today
    project: str = ""  # vcpkg only: the newest release of the project itself
    state: str = ""    # current, newer, look, not read, not asked


class CheckError(Exception):
    """A pin or a version list does not look as expected."""


def http_get(url: str) -> Answer:
    """Reads a public address."""
    log.debug("GET %s", url)
    try:
        with urllib.request.urlopen(urllib.request.Request(url, headers=HEADERS), timeout=60) as answer:
            return Answer(answer.geturl(), answer.read())
    except urllib.error.HTTPError as e:
        raise CheckError(f"{url}: HTTP {e.code}") from e
    except OSError as e:
        raise CheckError(f"{url}: {e}") from e


def numbers(version: str) -> tuple[int, ...]:
    """The version inside a text as numbers: 'is-7_1_1' -> (7, 1, 1), '1.2#3' -> (1, 2, 3); zeros at the end go."""
    match = re.search(r"\d+(?:[._+#]\d+)*", version)
    found = [int(n) for n in re.findall(r"\d+", match.group())] if match else []
    while found and found[-1] == 0:
        found.pop()
    return tuple(found)


def compare(used: str, newest: str) -> str:
    """'current' or 'newer'; 'look' when the two texts cannot be compared."""
    if used == newest:
        return "current"
    if re.fullmatch(r"[0-9a-f]{40}", used) or not numbers(used) or not numbers(newest):
        return "look"
    return "newer" if rank(newest) > rank(used) else "current"


PREVIEW = re.compile(r"[-._\d](alpha|beta|pre|rc)[.-]?(\d*)", re.I)


def rank(version: str) -> tuple:
    """What two versions are compared by: '0.4.0-alpha.13' lies before '0.4.0-alpha.14', and both before '0.4.0'."""
    base, port = split_port(version)
    preview = PREVIEW.search(version)
    return base, (0, preview.group(1).lower(), int(preview.group(2) or 0)) if preview else (1, "", 0), port


def split_port(version: str) -> tuple[tuple[int, ...], int]:
    """Version and port version of vcpkg ('1.0.4#2'): the port version counts only between equal versions."""
    base, _, port = version.partition("#")
    return numbers(base), int(port or 0)


def read_json(fetch: Fetch, url: str):
    """A list in JSON."""
    return json.loads(fetch(url).body)


# --- vcpkg ----------------------------------------------------------------------------------------------------------

SYSTEMS = ({"windows", "x64", "static", "staticcrt", "native"}, {"linux", "x64", "static", "native"})


def platform_holds(expression: str, system: set[str]) -> bool:
    """Whether a platform expression of vcpkg ('(!windows | mingw) & !osx') is true for a system."""
    tokens = re.findall(r"[()!&|,]|[\w-]+", expression)

    def factor() -> bool:
        """One name, a negation or a bracket."""
        token = tokens.pop(0) if tokens else ")"
        if token == "!":
            return not factor()
        if token == "(":
            value = either()
            if not tokens or tokens.pop(0) != ")":
                raise CheckError(f"platform expression without end: {expression!r}")
            return value
        if not re.fullmatch(r"[\w-]+", token):
            raise CheckError(f"platform expression not understood: {expression!r}")
        return token in system

    def both() -> bool:
        """Parts joined with '&'."""
        value = factor()
        while tokens and tokens[0] == "&":
            tokens.pop(0)
            value = factor() and value
        return value

    def either() -> bool:
        """Parts joined with '|' or ','."""
        value = both()
        while tokens and tokens[0] in "|,":
            tokens.pop(0)
            value = both() or value
        return value

    value = either()
    if tokens:
        raise CheckError(f"platform expression not understood: {expression!r}")
    return value


def wanted(entries: list, system: set[str]) -> list[dict]:
    """The dependencies of a list that count on a system; helpers of the package manager itself (host) do not."""
    full = [{"name": e} if isinstance(e, str) else e for e in entries]
    return [e for e in full if not e.get("host") and platform_holds(e.get("platform", "native"), system)]


def port_closure(direct: list, manifest: Callable[[str], dict | None]) -> list[str]:
    """Names of all ports that the direct dependencies bring along on Windows or Linux."""
    found: set[str] = set()
    for system in SYSTEMS:
        queue, seen = wanted(direct, system), set()
        while queue:
            entry = queue.pop()
            name = entry["name"]
            port = manifest(name)
            if port is None:
                continue
            found.add(name)
            features = [f if isinstance(f, str) else f["name"] for f in wanted(entry.get("features", []), system)]
            if entry.get("default-features", True):
                features += [f["name"] for f in wanted(port.get("default-features", []), system)]
            for part in ["", *features]:
                if (name, part) in seen:
                    continue
                seen.add((name, part))
                source = port if not part else port.get("features", {}).get(part, {})
                # A feature that names its own port only switches on more features of it.
                queue += wanted(source.get("dependencies", []), system)
    return sorted(found)


def port_text(entry: dict) -> str:
    """Version of a port in a baseline, with '#n' for its port version."""
    port = entry.get("port-version", 0)
    return f"{entry['baseline']}#{port}" if port else entry["baseline"]


def vcpkg_rows(root: pathlib.Path, fetch: Fetch | None) -> list[Row]:
    """The libraries of vcpkg.json and what they bring along; without the net only the direct ones."""
    project = json.loads((root / "vcpkg.json").read_text(encoding="utf-8"))
    baseline = project["builtin-baseline"]
    names = [d if isinstance(d, str) else d["name"] for d in project["dependencies"]]
    own = {}
    for path in sorted(root.glob("cmake/vcpkg-ports/*/vcpkg.json")):
        port = json.loads(path.read_text(encoding="utf-8"))
        own[port["name"]] = port
    rows = []
    for name, port in own.items():
        version = next((port[k] for k in ("version", "version-semver", "version-date", "version-string") if k in port), "")
        plain = re.sub(r"^openmoo2-", "", name)
        kind = "gitlab" if plain in GITLAB_PROJECTS else "preview" if PREVIEW.search(version) else "github"
        recipe = root / "cmake/vcpkg-ports" / name / "portfile.cmake"
        state = re.search(r"^\s*REF ([0-9a-f]{40})\s*$", recipe.read_text(encoding="utf-8"), re.M) if recipe.exists() else None
        if state and kind == "github":  # no release, but one state of the project's repository
            version, kind = state.group(1), "commit"
        origin = GITLAB_PROJECTS.get(plain) or UPSTREAM.get(plain, "")
        rows.append(Row("own port of vcpkg", name, version, f"{kind}:{origin}"))
    group, more = "vcpkg", "vcpkg, brought along"
    if fetch is None:
        return rows + [Row(group, n, f"baseline {baseline[:10]}", "") for n in dict.fromkeys(names) if n not in own]

    ours = read_json(fetch, f"{RAW}/microsoft/vcpkg/{baseline}/versions/baseline.json")["default"]
    newest = read_json(fetch, f"{RAW}/microsoft/vcpkg/master/versions/baseline.json")["default"]
    cache: dict[str, dict | None] = {}

    def manifest(name: str) -> dict | None:
        """The description of a port in our baseline."""
        if name not in cache:
            cache[name] = own.get(name) or read_json(fetch, f"{RAW}/microsoft/vcpkg/{baseline}/ports/{name}/vcpkg.json")
        return cache[name]

    for name in sorted(port_closure(project["dependencies"], manifest), key=lambda n: (n not in names, n)):
        if name in own:
            continue
        if name not in ours:
            raise CheckError(f"port '{name}' is not in the baseline {baseline}")
        row = Row(group if name in names else more, name, port_text(ours[name]), "")
        row.newest = port_text(newest[name]) if name in newest else "removed"
        row.state = compare(row.used, row.newest)
        if name in UPSTREAM:
            row.project = github_newest(UPSTREAM[name], fetch)
            used, offered = row.used.partition("#")[0], row.newest.partition("#")[0]
            if name in WITHOUT_MAIN:
                used, offered = used.partition(".")[2], offered.partition(".")[2]
            if compare(used, row.project) == "newer":
                row.state = "newer"
            elif numbers(offered) > numbers(row.project):
                row.state = "look"  # vcpkg is ahead of the project's releases: a preview
        rows.append(row)
    return rows


# --- the other pins -------------------------------------------------------------------------------------------------

def website_rows(root: pathlib.Path) -> list[Row]:
    """The website's own packages with the versions of its lock file."""
    package = json.loads((root / "website/package.json").read_text(encoding="utf-8"))
    lock = json.loads((root / "website/package-lock.json").read_text(encoding="utf-8"))["packages"]
    names = [*package.get("dependencies", {}), *package.get("devDependencies", {})]
    return [Row(WEBSITE, n, lock[f"node_modules/{n}"]["version"], f"npm:{n}") for n in names]


def action_rows(root: pathlib.Path) -> list[Row]:
    """The actions of the workflows; the version is the comment behind the commit."""
    found = {}
    for path in sorted(root.glob(".github/workflows/*.yml")):
        for line in path.read_text(encoding="utf-8").splitlines():
            match = re.search(r"uses:\s*([\w.-]+/[\w.-]+)[\w./-]*@(\S+)(?:\s*#\s*(\S+))?", line)
            if match:
                found[match.group(1), match.group(3) or match.group(2)] = None
    return [Row("actions of the server", repo, used, f"github:{repo}") for repo, used in sorted(found)]


def download_rows(root: pathlib.Path) -> list[Row]:
    """Programs that a script or a workflow downloads from a release page."""
    found = {}
    for pattern, group in DOWNLOADS:
        for path in sorted(root.glob(pattern)):
            text = path.read_text(encoding="utf-8-sig")
            for repo, tag in re.findall(r"github\.com/([\w.-]+/[\w.-]+)/releases/download/([^/\s\"']+)/", text):
                found[repo, urllib.parse.unquote(tag)] = group
    return [Row(group, repo.split("/")[1], tag, f"github:{repo}") for (repo, tag), group in sorted(found.items())]


def pin_rows(root: pathlib.Path, pins: tuple[Pin, ...]) -> list[Row]:
    """The versions of the table PINS; a pattern that finds nothing is an error, never a missing line."""
    rows = []
    for pin in pins:
        match = re.search(pin.pattern, (root / pin.file).read_text(encoding="utf-8-sig"))
        if not match:
            raise CheckError(f"{pin.name}: no version in {pin.file} (pattern {pin.pattern!r})")
        rows.append(Row(pin.group, pin.name, match.group(1), pin.source))
    return rows


# --- version lists --------------------------------------------------------------------------------------------------

def github_newest(repo: str, fetch: Fetch) -> str:
    """Tag of the newest release; without a release that has a version: the highest of the newest tags, no preview."""
    page, _, tag = urllib.parse.unquote(fetch(f"{GITHUB}/{repo}/releases/latest").url).partition("/releases/tag/")
    if numbers(tag):
        return tag
    tags = [t for t in github_tags(repo, fetch) if numbers(t) and not re.search(r"alpha|beta|rc|pre|work", t, re.I)]
    if not tags:
        raise CheckError(f"{page}: neither a release nor a tag with a version")
    return max(tags, key=numbers)


def github_tags(repo: str, fetch: Fetch) -> list[str]:
    """The newest tags of a project."""
    feed = fetch(f"{GITHUB}/{repo}/tags.atom").body.decode("utf-8")
    return re.findall(r"<id>tag:github\.com,2008:Repository/\d+/([^<]+)</id>", feed)


def preview_newest(repo: str, fetch: Fetch) -> str:
    """The highest of the newest tags, previews too: for a library we take as a preview."""
    tags = [t for t in github_tags(repo, fetch) if re.match(r"v?\d", t)]
    if not tags:
        raise CheckError(f"{GITHUB}/{repo}: no tag with a version")
    return max(tags, key=rank)


def newest_of(source: str, fetch: Fetch) -> str:
    """The newest version in the list that a source names."""
    kind, _, name = source.partition(":")
    if kind == "github" and name:
        return github_newest(name, fetch)
    if kind == "preview" and name:
        return preview_newest(name, fetch)
    if kind == "gitlab":
        listed = read_json(fetch, f"{GITLAB}/api/v4/projects/{urllib.parse.quote(name, safe='')}/repository/tags")
        tags = [t["name"] for t in listed if re.fullmatch(r"v?\d+(\.\d+)*", t["name"])]
        if not tags:
            raise CheckError(f"{GITLAB}/{name}: no tag with a version")
        return max(tags, key=rank)
    if kind == "commit":
        feed = fetch(f"{GITHUB}/{name}/commits.atom").body.decode("utf-8")
        match = re.search(r"Commit/([0-9a-f]{40})</id>", feed)
        if not match:
            raise CheckError(f"{name}: no commit in the list")
        return match.group(1)
    if kind == "npm":
        return read_json(fetch, f"https://registry.npmjs.org/{name}/latest")["version"]
    if kind == "pypi":
        return read_json(fetch, f"https://pypi.org/pypi/{name}/json")["info"]["version"]
    if kind == "node":  # only versions with long support, and only the main number: the server takes the newest of it
        versions = [v["version"] for v in read_json(fetch, "https://nodejs.org/dist/index.json") if v["lts"]]
        return str(max(numbers(v)[0] for v in versions))
    if kind == "python":  # the versions the server's setup step knows
        listed = read_json(fetch, f"{RAW}/actions/python-versions/main/versions-manifest.json")
        stable = max(numbers(v["version"]) for v in listed if v["stable"])
        return f"{stable[0]}.{stable[1]}"
    raise CheckError(f"no version list known for '{source}': add the project to UPSTREAM or PINS")


# --- report ---------------------------------------------------------------------------------------------------------

def collect(root: pathlib.Path, fetch: Fetch | None, pins: tuple[Pin, ...] = PINS) -> tuple[list[Row], list[str]]:
    """All rows of the report and the lists that could not be read. `fetch` None asks nothing."""
    errors: list[str] = []
    try:
        rows = vcpkg_rows(root, fetch)
    except CheckError as e:
        errors.append(str(e))
        rows = vcpkg_rows(root, None)
        for row in rows:
            row.state = "" if row.source else "not read"
    rows += website_rows(root) + action_rows(root) + download_rows(root) + pin_rows(root, pins)
    for row in rows:
        if row.state:
            continue
        if fetch is None:
            row.state = "not asked"
            continue
        try:
            row.newest = newest_of(row.source, fetch)
            row.state = compare(row.used, row.newest)
        except (CheckError, KeyError, IndexError, ValueError) as e:
            errors.append(f"{row.name}: {e}")
            row.state = "not read"
    return rows, errors


def check_notices(root: pathlib.Path, rows: list[Row]) -> list[str]:
    """Libraries that THIRD_PARTY_NOTICES.md does not name, or names with another version."""
    lines = (root / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8").splitlines()
    problems = []
    for row in rows:
        if row.group not in ("vcpkg", "own port of vcpkg", WEBSITE, KEPT) or row.source == "node":
            continue
        name = re.sub(r"^openmoo2-", "", row.name).lower()
        named = [line for line in lines if re.search(rf"(?<![\w-]){re.escape(name)}(?![\w-])", line.lower())]
        if not named:
            problems.append(f"THIRD_PARTY_NOTICES.md does not name {row.name}")
        elif row.group != "vcpkg" and not any(re.search(rf"(?<![\d.]){re.escape(row.used)}(?!\.?\d)", n) for n in named):
            problems.append(f"THIRD_PARTY_NOTICES.md names {row.name} without the version we use ({row.used})")
    return problems


def table(rows: list[Row], markdown: bool) -> str:
    """The report as text, newer versions first in each group."""
    head = ["Group", "Name", "Ours", "Newest", "Newest of the project", "State"]
    order = {"newer": 0, "look": 1, "not read": 2}
    groups = list(dict.fromkeys(r.group for r in rows))
    rows = sorted(rows, key=lambda r: (groups.index(r.group), order.get(r.state, 3), r.name.lower()))
    cells = [[r.group, r.name, short(r.used), short(r.newest), r.project, r.state] for r in rows]
    if markdown:
        return "\n".join("| " + " | ".join(c) + " |" for c in [head, ["---"] * len(head), *cells])
    widths = [max(len(c[i]) for c in [head, *cells]) for i in range(len(head))]
    return "\n".join("  ".join(t.ljust(w) for t, w in zip(c, widths)).rstrip() for c in [head, *cells])


def short(version: str) -> str:
    """A commit with its first ten digits; everything else as it is."""
    return version[:10] if re.fullmatch(r"[0-9a-f]{40}", version) else version


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", type=pathlib.Path, default=ROOT, help="repository to read (default: this one)")
    ap.add_argument("--markdown", action="store_true", help="table for a document or an issue")
    ap.add_argument("--offline", action="store_true", help="only list what we use, ask nothing")
    ap.add_argument("--verbose", action="store_true", help="name every address that is asked")
    args = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")
    try:
        rows, errors = collect(args.root, None if args.offline else http_get)
        problems = check_notices(args.root, rows)
    except (CheckError, OSError, KeyError, ValueError) as e:
        print(f"ERROR {e}", file=sys.stderr)
        return 1
    print(table(rows, args.markdown))
    print()
    for text in problems + errors:
        print(f"ERROR {text}")
    count = {s: sum(r.state == s for r in rows) for s in ("newer", "look", "not read")}
    print(f"{len(rows)} libraries and tools: {count['newer']} newer, {count['look']} to look at, {count['not read']} not read")
    return 2 if errors else 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
