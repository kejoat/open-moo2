#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# pipewire_archive.sh DOWNLOADS: puts the source archive of PipeWire (a part of SDL3 on Linux) into vcpkg's download folder.
# Since 2026-12-29 its server answers the address of the .tar.gz with the same tar packed by bzip2, and vcpkg refuses it. The tar inside
# is the same byte for byte, so packing it again with gzip gives the archive vcpkg asks for. The hash is vcpkg's own and is checked here
# and again by vcpkg. Nothing fits? Then nothing is put there, and vcpkg tells its own error. A newer PipeWire makes this file needless.
set -uo pipefail
version=1.6.12
hash=4dc757e8d7538f5d7845f85ba2267943c849f4acec4af049127f2f690b0a97b6c81802277782d548b9143511b4b24732e61bcdd867d0fc10fe7196b8eb999533
target="${1:?folder of the downloads}/pipewire-pipewire-$version.tar.gz"

fits() { [[ "$(sha512sum "$1" 2>/dev/null | cut -d' ' -f1)" == "$hash" ]]; }
fits "$target" && exit 0
for tool in curl bzip2 gzip sha512sum; do command -v "$tool" >/dev/null || { echo "pipewire_archive.sh: no $tool, left to vcpkg"; exit 0; }; done

work="$(mktemp -d)" || exit 0
trap 'rm -rf "$work"' EXIT
if ! curl -fsSL --retry 3 --max-time 120 -o "$work/got" "https://gitlab.freedesktop.org/pipewire/pipewire/-/archive/$version/pipewire-$version.tar.gz"; then
    echo "pipewire_archive.sh: the server did not answer, left to vcpkg"; exit 0
fi
if ! fits "$work/got"; then
    bzip2 -dc "$work/got" 2>/dev/null | gzip -n -6 > "$work/again" && mv "$work/again" "$work/got"
fi
if fits "$work/got"; then
    mv "$work/got" "$target.$$" && mv "$target.$$" "$target" && echo "pipewire_archive.sh: PipeWire $version is ready, its hash is right"
else
    echo "pipewire_archive.sh: the archive of PipeWire $version has another content than vcpkg expects, left to vcpkg"
fi
exit 0
