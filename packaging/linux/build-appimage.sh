#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Builds the OpenMOO2 AppImage (ADR 0010) from a configured and built release build folder:
#   packaging/linux/build-appimage.sh [build-dir] [out-dir]   (default: local/build/linux-gcc-release local/package/linux)
# 1. cmake --install into <out>/AppDir/usr (programs, licences, notices, desktop entry, icons; never game data)
# 2. the version from "openmoo2 --version" (the CMake project version), AppDir entry links, AppRun
# 3. the symbols of both programs into <out>/symbols: a crash report of this package is read with them
# 4. appimagetool with a pinned type-2 runtime -> <out>/OpenMOO2-<version>-x86_64.AppImage
# 5. the source of OpenAL Soft beside it (packaging/library_source.py)
# The tools are downloaded once into local/tools/appimage and checked against pinned SHA-256 hashes. Nothing is
# published (docs/building.md "Release packages"). VERBOSE=1 prints the steps.
set -euo pipefail
[[ -n "${VERBOSE:-}" ]] && set -x

repo="$(cd "$(dirname "$0")/../.." && pwd)"
build="${1:-$repo/local/build/linux-gcc-release}"
out="${2:-$repo/local/package/linux}"
# Tools are shared with the main working tree (git worktrees), like build.sh does it
if [[ -n "${OPENMOO2_LOCAL_DIR:-}" ]]; then
    local_dir="$OPENMOO2_LOCAL_DIR"
elif common="$(git -C "$repo" rev-parse --path-format=absolute --git-common-dir 2>/dev/null)"; then
    local_dir="$(dirname "$common")/local"
else
    local_dir="$repo/local"
fi
tools="$local_dir/tools/appimage"

# Pinned tool versions (update both URL and hash together)
appimagetool_url="https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage"
appimagetool_sha256="ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0"
runtime_url="https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64"
runtime_sha256="2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d"

die() { echo "build-appimage: $*" >&2; exit 1; }

fetch() {  # fetch <url> <sha256> <file>
    local url="$1" sha="$2" file="$3"
    if [[ ! -f "$file" ]] || ! echo "$sha  $file" | sha256sum -c --status; then
        echo "downloading $url"
        mkdir -p "$(dirname "$file")"
        curl -fsSL --retry 3 -o "$file.part" "$url" || die "download failed: $url"
        echo "$sha  $file.part" | sha256sum -c --status || die "SHA-256 mismatch for $url (expected $sha)"
        mv "$file.part" "$file"
    fi
}

[[ "$(uname -m)" == x86_64 ]] || die "only x86_64 is packaged (ADR 0010)"
[[ -f "$build/CMakeCache.txt" ]] || die "no configured build in $build (configure and build linux-gcc-release first)"
command -v cmake >/dev/null || die "cmake not found"
command -v objcopy >/dev/null || die "objcopy not found (binutils)"

fetch "$appimagetool_url" "$appimagetool_sha256" "$tools/appimagetool-1.9.1-x86_64.AppImage"
fetch "$runtime_url" "$runtime_sha256" "$tools/runtime-20251108-x86_64"
chmod +x "$tools/appimagetool-1.9.1-x86_64.AppImage"

appdir="$out/AppDir"
rm -rf "$appdir"
mkdir -p "$out"
# Stripped: the debug information of the release build does not go into the package but beside it (symbols, below).
cmake --install "$build" --prefix "$appdir/usr" --strip
[[ -x "$appdir/usr/bin/openmoo2" ]] || die "the install step did not produce usr/bin/openmoo2"
ls "$appdir/usr/share/doc/OpenMOO2/licenses/"*.txt >/dev/null 2>&1 || die "the install step copied no third-party licence texts"
# The runtime in front of the package is not from vcpkg: its licences are kept in this repository.
install -m644 "$repo/packaging/licenses/linux/"*.txt "$appdir/usr/share/doc/OpenMOO2/licenses/"
[[ -d "$appdir/usr/data/rules" ]] || die "the install step copied no rule tables (usr/data/rules)"
[[ -f "$appdir/usr/share/doc/OpenMOO2/THIRD_PARTY_NOTICES.md" && -f "$appdir/usr/share/doc/OpenMOO2/LICENSE" ]] || die "the install step copied no licence or notices"
icon="usr/share/icons/hicolor/256x256/apps/openmoo2.png"
[[ -f "$appdir/$icon" && -f "$appdir/usr/share/applications/openmoo2.desktop" ]] || die "the install step copied no desktop entry or icon"

# OpenAL Soft (#1878): a file of its own, which the player can exchange (LGPL)
[[ -f "$appdir/usr/lib/libopenal.so.1" ]] || die "the install step copied no usr/lib/libopenal.so.1 (sounds with a place)"
[[ -s "$appdir/usr/share/doc/OpenMOO2/licenses/openmoo2-openal.txt" ]] || die "the licence text of OpenAL Soft is missing"
strip --strip-unneeded "$appdir/usr/lib/libopenal.so.1"
# The oldest system that the readme promises (#2390)
bash "$repo/packaging/linux/check-needs.sh" "$appdir/usr/bin/openmoo2" "$appdir/usr/bin/openmoo2-tool" "$appdir/usr/lib/libopenal.so.1"

version_line="$("$appdir/usr/bin/openmoo2" --version)"
[[ "$version_line" =~ ^OpenMOO2\ ([0-9]+\.[0-9]+\.[0-9]+) ]] || die "unexpected output of openmoo2 --version: '$version_line'"
version="${BASH_REMATCH[1]}"
echo "OpenMOO2 $version"

symbols="$out/symbols"
rm -rf "$symbols"
mkdir -p "$symbols"
for program in src/app/openmoo2 src/cli/openmoo2-tool; do
    [[ -f "$build/$program" ]] || die "the build has no $program"
    objcopy --only-keep-debug "$build/$program" "$symbols/$(basename "$program").debug"
done

ln -sf usr/share/applications/openmoo2.desktop "$appdir/openmoo2.desktop"
ln -sf "$icon" "$appdir/openmoo2.png"
ln -sf openmoo2.png "$appdir/.DirIcon"
install -Dm755 "$repo/packaging/linux/AppRun" "$appdir/AppRun"

target="$out/OpenMOO2-$version-x86_64.AppImage"
rm -f "$target"
# APPIMAGE_EXTRACT_AND_RUN: appimagetool is itself an AppImage; CI runners have no FUSE
APPIMAGE_EXTRACT_AND_RUN=1 ARCH=x86_64 VERSION="$version" \
    "$tools/appimagetool-1.9.1-x86_64.AppImage" --no-appstream --runtime-file "$tools/runtime-20251108-x86_64" \
    "$appdir" "$target"
[[ -f "$target" ]] || die "appimagetool did not write $target"
# The source of OpenAL Soft goes out at the same place as the package.
python3 -I "$repo/packaging/library_source.py" --out "$out" --downloads "${VCPKG_DOWNLOADS:-$local_dir/cache/vcpkg-downloads}"
echo "AppImage: $target ($(du -h "$target" | cut -f1))"
