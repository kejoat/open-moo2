# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""What a package must hold: one list for the Windows setup and the Linux AppImage, made from the build itself (#2530, #2531).

    python3 -I packaging/contents.py stage FOLDER --build BUILD --system windows|linux --list FILE
    python3 -I packaging/contents.py package FOLDER --list FILE

`stage` looks at what `cmake --install` has put into FOLDER. Wanted are the programs, every file below data/ of these
sources (rule tables, the tutorial with its languages), the readme and licence files, and the licence text of every
library that vcpkg has built for this BUILD. Then it writes the names and check numbers of all files into FILE, as they
lie in the finished package. `package` compares an installed or unpacked package with that list.
Exit code 0 = everything is there, 1 = something is missing or another file (each one is named).
"""
import argparse
import hashlib
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DOCS = "share/doc/OpenMOO2"
# Built with the libraries, but no part of the programs (xcb-util-m4: help for building others, its licence text is empty)
TOOLS = re.compile(r"catch2|vcpkg-.*|xcb-util-m4")
# What a port leaves that only points to a library of the system: such a one brings nothing and needs no licence text.
POINTERS = re.compile(r".*\.(cmake|pc|json)|usage|vcpkg_abi_info\.txt")


def cache_value(build: Path, name: str) -> str:
    """A value of the CMake cache of the build."""
    found = re.search(rf"^{name}:[A-Z]+=(.+)$", (build / "CMakeCache.txt").read_text(encoding="utf-8"), re.M)
    if not found:
        raise SystemExit(f"contents: {build / 'CMakeCache.txt'} does not name {name} (not a vcpkg build?)")
    return found[1].strip()


def libraries(build: Path) -> list[str]:
    """The libraries in this build, from vcpkg's own lists of the files that each one has installed."""
    triplet = cache_value(build, "VCPKG_TARGET_TRIPLET")
    info = Path(cache_value(build, "VCPKG_INSTALLED_DIR")) / "vcpkg/info"
    names = []
    for file in sorted(info.glob(f"*_{triplet}.list")):
        port = file.name.split("_")[0]
        brought = [line for line in file.read_text(encoding="utf-8").splitlines() if line and not line.endswith("/")]
        if not TOOLS.fullmatch(port) and any(not POINTERS.fullmatch(line.rsplit("/", 1)[-1]) for line in brought):
            names.append(port)
    if not names:
        raise SystemExit(f"contents: no library of {triplet} in {info}")
    return names


def files_below(folder: Path) -> list[str]:
    return sorted(p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file())


def wanted(build: Path, system: str) -> list[str]:
    """The files the install step has to give, as it names them."""
    end = ".exe" if system == "windows" else ""
    names = [f"bin/openmoo2{end}", f"bin/openmoo2-tool{end}"]
    names.append("bin/OpenAL32.dll" if system == "windows" else "lib/libopenal.so.1")
    names += [f"data/{name}" for name in files_below(ROOT / "data")]
    names += [f"{DOCS}/{name}" for name in ("LICENSE", "COMMERCIAL.md", "THIRD_PARTY_NOTICES.md", "README.txt")]
    names += [f"{DOCS}/licenses/{port}.txt" for port in libraries(build)]
    if system == "linux":
        names.append("share/applications/openmoo2.desktop")
        for icon in sorted((ROOT / "packaging/icon").glob("openmoo2-*.png")):
            size = icon.stem.rsplit("-", 1)[1]
            names.append(f"share/icons/hicolor/{size}x{size}/apps/openmoo2.png")
    return names


def digest(file: Path) -> str:
    return hashlib.sha256(file.read_bytes()).hexdigest()


def in_package(name: str, system: str) -> str | None:
    """Where a file of the install step lies in the package; None = the setup does not take it."""
    if system == "linux":
        return name
    for before, after in (("bin/", ""), ("data/", "data/"), (f"{DOCS}/", "docs/")):
        if name.startswith(before):
            return after + name[len(before):]
    return None


def check_stage(stage: Path, build: Path, system: str) -> tuple[list[str], dict[str, str]]:
    """The faults, and the list for the package: name -> check number."""
    faults = []
    for name in wanted(build, system):
        file = stage / name
        if not file.is_file() or file.stat().st_size == 0:
            faults.append(f"the install step gave no {name}")
        elif name.startswith("data/") and digest(file) != digest(ROOT / name):
            faults.append(f"{name} is not the file of these sources")
    listed = {}
    for name in files_below(stage):
        place = in_package(name, system)
        if place is None:
            faults.append(f"the setup does not take {name} (packaging/windows/openmoo2.iss)")
        else:
            listed[place] = digest(stage / name)
    # Licences of parts that do not come from vcpkg: the setup and the AppImage take them from this folder.
    docs = "docs" if system == "windows" else DOCS
    for own in sorted((ROOT / "packaging/licenses" / system).glob("*.txt")):
        listed[f"{docs}/licenses/{own.name}"] = digest(own)
    return faults, listed


def check_package(folder: Path, listed: dict[str, str]) -> list[str]:
    faults = []
    for name, sha in listed.items():
        file = folder / name
        if not file.is_file():
            faults.append(f"missing in the package: {name}")
        elif digest(file) != sha:
            faults.append(f"not the file that was packed: {name}")
    return faults


def read_list(file: Path) -> dict[str, str]:
    lines = [line.split("  ", 1) for line in file.read_text(encoding="utf-8").splitlines() if line]
    if not lines:
        raise SystemExit(f"contents: {file} names no file")
    return {name: sha for sha, name in lines}


def main(arguments: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    what = parser.add_subparsers(dest="what", required=True)
    stage = what.add_parser("stage", help="check what the install step gave and write the list")
    stage.add_argument("--build", type=Path, required=True)
    stage.add_argument("--system", choices=("windows", "linux"), required=True)
    package = what.add_parser("package", help="compare an installed or unpacked package with the list")
    for part in (stage, package):
        part.add_argument("folder", type=Path)
        part.add_argument("--list", type=Path, required=True)
    a = parser.parse_args(arguments)
    if a.what == "stage":
        faults, listed = check_stage(a.folder, a.build, a.system)
        a.list.write_text("".join(f"{sha}  {name}\n" for name, sha in sorted(listed.items())), encoding="utf-8", newline="\n")
    else:
        listed = read_list(a.list)
        faults = check_package(a.folder, listed)
    for fault in faults:
        print(f"contents: {fault}", file=sys.stderr)
    print(f"contents: {len(listed)} files, {len(faults)} fault(s)")
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main())
