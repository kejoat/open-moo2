#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# vcpkg_commit.sh CLONE VCPKG.JSON: brings an older clone of vcpkg to the commit that vcpkg.json names (builtin-baseline) when it
# is older: vcpkg never fetches by itself. Its program belongs to the scripts of that commit, so it is removed and build.sh makes it
# anew. A clone that stands on the commit or later stays as it is. The files count, not what git knows: an update may have stopped halfway. The same for Windows: Update-Vcpkg in build.ps1.
set -euo pipefail
clone="${1:?folder of vcpkg}" file="${2:?path of vcpkg.json}"
commit="$(sed -n 's/^ *"builtin-baseline": "\([0-9a-f]*\)".*/\1/p' "$file")"
[[ "$commit" =~ ^[0-9a-f]{40}$ ]] || { echo "vcpkg_commit.sh: no builtin-baseline with 40 digits in $file, found '$commit'" >&2; exit 1; }
git -C "$clone" merge-base --is-ancestor "$commit" HEAD 2>/dev/null && exit 0
echo "vcpkg in $clone is older than commit $commit of vcpkg.json: updating"
git -C "$clone" cat-file -e "$commit^{commit}" 2>/dev/null || git -C "$clone" fetch -q origin
rm -f "$clone/vcpkg"
git -C "$clone" checkout -q --detach "$commit"
