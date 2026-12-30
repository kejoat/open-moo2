# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI check of the layer order (ADR 0005): lower layers never link or include higher ones, only platform uses SDL3.

Checks, for every module under src/:
  * `openmoo2::<other>` names in its CMakeLists.txt and `#include "openmoo2/<other>/..."` in its sources and headers
    must point to a strictly lower layer (the same table as cmake/OpenMOO2Options.cmake, which also fails the
    configure step for a link violation);
  * SDL3 (`#include <SDL3/...>`, `SDL3::` in CMake) only in src/platform and in tests/platform;
  * OpenAL Soft (`#include <AL/...>`) only in src/platform, and nobody links it: it is a file the player can exchange (#1878);
  * GameNetworkingSockets and libsodium (`#include <steam/...>`, `<sodium.h>`, their CMake targets) only in src/net,
    tests/net and tests/fuzz: everybody else talks to the interfaces of net/connection.hpp (S52, #2483);
  * threads are started in core/covered_thread.hpp alone, which gives each the cover for crash reports (#2612), and by
    run_on_stack;
  * the box of a failed start (`show_error_box`) is opened by main() of the game alone, never by a test (#1093).
Run: python3 -I scripts/ci/check_layers.py [--verbose]. Exit code 1 lists every violation.
"""
import argparse
import logging
import re
import sys
from pathlib import Path

log = logging.getLogger("layers")

# Keep in sync with cmake/OpenMOO2Options.cmake. ui draws into render's canvas, so it sits above render, beside platform.
LAYERS = {
    "core": 0, "formats": 1, "sim": 2, "package": 2, "scripting": 2, "content": 3, "save": 3, "campaign": 3, "mods": 3,
    "editor": 4, "render": 4, "audio": 4, "ui": 5, "platform": 5, "net": 5, "app": 6, "cli": 6, "viewer": 6,
}
SOURCE_SUFFIXES = {".cpp", ".hpp", ".h", ".cc", ".in"}
INCLUDE_RE = re.compile(r'#\s*include\s+"openmoo2/([a-z0-9_]+)/')
CMAKE_DEP_RE = re.compile(r"openmoo2::([a-z0-9_]+)")
BOX_RE = re.compile(r"\b(show_error_box|SDL_Show\w*MessageBox)\b")
BOX_FILES = {"src/app/main.cpp", "src/platform/include/openmoo2/platform/dialogs.hpp", "src/platform/src/dialogs.cpp"}
SDL_INCLUDE_RE = re.compile(r"#\s*include\s*[<\"]SDL3?/")
AL_INCLUDE_RE = re.compile(r"#\s*include\s*[<\"]AL/")
AL_LINK_RE = re.compile(r"\bOpenAL::|find_package\(\s*OpenAL", re.I)
NET_INCLUDE_RE = re.compile(r"#\s*include\s*[<\"](steam/|sodium[./])")
NET_LINK_RE = re.compile(r"\bGameNetworkingSockets\b|\bunofficial-sodium\b")

# Every way to start a thread. `std::thread::id` and the like start none.
THREAD_RE = re.compile(r"\bstd::j?thread\b(?!\s*::)|\bstd::async\b")
SYSTEM_THREAD_RE = re.compile(r"\b(?:_beginthread(?:ex)?|pthread_create|CreateThread|SDL_CreateThread\w*)\b")
THREAD_FILE = "src/core/include/openmoo2/core/covered_thread.hpp"  # with the cover for crash reports
SYSTEM_THREAD_FILE = "src/core/src/run_on_stack.cpp"  # likewise, on a stack of a stated size
COMMENT_RE = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)


def threads(text: str, rel: str) -> list[int]:
    """The lines that start a thread, or name the type for it, in a file that may not."""
    code = COMMENT_RE.sub(lambda m: "\n" * m[0].count("\n"), text)
    found = [] if rel == THREAD_FILE else [m.start() for m in THREAD_RE.finditer(code)]
    found += [] if rel == SYSTEM_THREAD_FILE else [m.start() for m in SYSTEM_THREAD_RE.finditer(code)]
    return sorted({code.count("\n", 0, at) + 1 for at in found})


def check(root: Path) -> list[str]:
    """All violations below root/src, as readable lines."""
    problems: list[str] = []
    src = root / "src"
    present = {p.name for p in src.iterdir() if p.is_dir()}
    for unknown in sorted(present - LAYERS.keys()):
        problems.append(f"src/{unknown}: not in the layer table of scripts/ci/check_layers.py (ADR 0005)")
    for module in sorted(present & LAYERS.keys()):
        level = LAYERS[module]
        for path in sorted((src / module).rglob("*")):
            if not path.is_file():
                continue
            rel = path.relative_to(root).as_posix()
            text = path.read_text(encoding="utf-8", errors="replace")
            if path.name == "CMakeLists.txt":
                deps = [(m, "links") for m in CMAKE_DEP_RE.findall(text)]
                if "SDL3::" in text and module != "platform":
                    problems.append(f"{rel}: only platform may link SDL3")
                if AL_LINK_RE.search(text):
                    problems.append(f"{rel}: nothing links OpenAL Soft, platform loads its file (#1878)")
                if NET_LINK_RE.search(text) and module != "net":
                    problems.append(f"{rel}: only net may link the libraries of network play (#2483)")
            elif path.suffix in SOURCE_SUFFIXES:
                deps = [(m, "includes") for m in INCLUDE_RE.findall(text)]
                if SDL_INCLUDE_RE.search(text) and module != "platform":
                    problems.append(f"{rel}: only platform may include SDL")
                if AL_INCLUDE_RE.search(text) and module != "platform":
                    problems.append(f"{rel}: only platform may include OpenAL Soft")
                if NET_INCLUDE_RE.search(text) and module != "net":
                    problems.append(f"{rel}: only net may include the libraries of network play (#2483)")
                if BOX_RE.search(text) and rel not in BOX_FILES:
                    problems.append(f"{rel}: only src/app/main.cpp may open a box of the system")
                problems += [f"{rel}:{line}: threads are started by CoveredThread or covered_async alone "
                             "(openmoo2/core/covered_thread.hpp), which bring the cover for crash reports" for line in threads(text, rel)]
            else:
                continue
            for other, verb in deps:
                if other == module:
                    continue
                if other not in LAYERS:
                    problems.append(f"{rel}: {verb} unknown module '{other}'")
                elif LAYERS[other] >= level:
                    problems.append(
                        f"{rel}: module '{module}' (layer {level}) {verb} '{other}' (layer {LAYERS[other]}); "
                        "lower layers never use higher or equal ones")
    # Tests may use anything, but SDL stays in the platform tests.
    tests = root / "tests"
    if tests.is_dir():
        for path in sorted(tests.rglob("*")):
            if not path.is_file() or path.suffix not in SOURCE_SUFFIXES:
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            rel = path.relative_to(root).as_posix()
            if SDL_INCLUDE_RE.search(text) and path.relative_to(tests).parts[0] != "platform":
                problems.append(f"{rel}: only the platform tests may include SDL")
            if NET_INCLUDE_RE.search(text) and path.relative_to(tests).parts[0] not in ("net", "fuzz"):
                problems.append(f"{rel}: only the net tests may include the libraries of network play")
            if BOX_RE.search(text):
                problems.append(f"{rel}: no test may open a box of the system")
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")
    problems = check(args.root)
    for p in problems:
        log.error("layer check: %s", p)
    log.info("layer check: %s", "FAILED (%d violations)" % len(problems) if problems else "ok")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
