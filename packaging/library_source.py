# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The source of the library that is shipped as a file of its own (OpenAL Soft, LGPL 2.1; #1878) for offering it beside the packages.

    python3 -I packaging/library_source.py --out local/package/windows [--downloads local/cache/vcpkg-downloads]

Writes OpenMOO2-<version>-openal-soft-source.zip: the project's unchanged archive, our recipe with its patches and a short
readme. The licence wants it at the same place as the packages, for every release (docs/release.md). The archive comes
from vcpkg's downloads or else from the address in the recipe; either way its hash must be the one of the recipe.
Exit code 1 = the source is not complete, so the package must not go out.
"""
import argparse
import hashlib
import logging
import re
import sys
import urllib.request
import zipfile
from pathlib import Path

log = logging.getLogger("library-source")
ROOT = Path(__file__).resolve().parents[1]
RECIPE = "cmake/vcpkg-ports/openmoo2-openal"
README = """OpenAL Soft {version}, as it is part of OpenMOO2 {ours}
https://github.com/kcat/openal-soft - GNU Lesser General Public License 2.1 (recipe/lgpl-2.1.txt), parts BSD and MIT.

{archive}  the source, unchanged, from the project itself
recipe/  how we build it with vcpkg (portfile.cmake: every switch), and our changes as *.patch

Build: unpack the source, apply the patches in the order of portfile.cmake (patch -p1), then cmake with the switches of portfile.cmake.
Put the file (OpenAL32.dll, libopenal.so.1) in place of ours: docs/installation.md of OpenMOO2, "The sound library".
"""


def recipe_facts(recipe: Path) -> tuple[str, str]:
    """Version and SHA-512 of the source that the recipe names."""
    version = re.search(r'"version-semver": "([^"]+)"', (recipe / "vcpkg.json").read_text(encoding="utf-8"))
    sha = re.search(r"\bSHA512 ([0-9a-f]{128})\b", (recipe / "portfile.cmake").read_text(encoding="utf-8"))
    if not version or not sha:
        raise SystemExit(f"library-source: no version or no SHA512 in {recipe}")
    return version[1], sha[1]


def source_archive(version: str, sha: str, downloads: Path | None) -> bytes:
    """The project's archive, checked."""
    kept = downloads / f"kcat-openal-soft-{version}.tar.gz" if downloads else None
    if kept and kept.is_file():
        log.info("source from %s", kept)
        data = kept.read_bytes()
    else:
        address = f"https://github.com/kcat/openal-soft/archive/{version}.tar.gz"
        log.info("source from %s", address)
        with urllib.request.urlopen(address, timeout=120) as answer:  # a fixed https address
            data = answer.read()
    found = hashlib.sha512(data).hexdigest()
    if found != sha:
        raise SystemExit(f"library-source: the source has the SHA-512 {found}, the recipe wants {sha}")
    return data


def write(root: Path, out: Path, downloads: Path | None) -> Path:
    """Makes the file and gives its path."""
    recipe = root / RECIPE
    version, sha = recipe_facts(recipe)
    ours = re.search(r"project\(OpenMOO2\s+VERSION (\d+\.\d+\.\d+)", (root / "CMakeLists.txt").read_text(encoding="utf-8"))
    if not ours:
        raise SystemExit("library-source: no version in CMakeLists.txt")
    archive = f"openal-soft-{version}.tar.gz"
    data = source_archive(version, sha, downloads)
    out.mkdir(parents=True, exist_ok=True)
    target = out / f"OpenMOO2-{ours[1]}-openal-soft-source.zip"
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as made:
        made.writestr("README.txt", README.format(version=version, ours=ours[1], archive=archive))
        made.writestr(archive, data)
        for file in sorted(recipe.iterdir()):
            made.write(file, f"recipe/{file.name}")
    return target


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", type=Path, required=True, help="folder of the packages")
    parser.add_argument("--downloads", type=Path, help="vcpkg's downloads, looked at before the net")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO if args.verbose else logging.WARNING, format="%(message)s")
    print(f"library source: {write(ROOT, args.out, args.downloads)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
