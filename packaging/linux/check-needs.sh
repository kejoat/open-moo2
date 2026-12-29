#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# check-needs.sh FILE...: do these programs run on every Linux that packaging/README.txt promises? The version of the C library
# (glibc) and of the C++ library (GLIBCXX, by the GCC it comes with) that they ask for must not be newer than the ones there.
# Ends with 1 and the reason if they are; build-appimage.sh calls it for what goes into the package (#2390).
set -euo pipefail
readme="$(cd "$(dirname "$0")/.." && pwd)/README.txt"
glibc="$(sed -n 's/.*glibc \([0-9][0-9.]*[0-9]\) or later.*/\1/p' "$readme")"
gcc="$(sed -n 's/.*GCC \([0-9][0-9.]*[0-9]\) or later.*/\1/p' "$readme")"
# The number of the C++ library that this GCC brings (its ABI policy); a new promise in the readme needs its line here.
case "$gcc" in
    13.2) glibcxx=3.4.32 ;;
    14.1) glibcxx=3.4.33 ;;
    *) echo "check-needs: no known C++ library for GCC '$gcc' of $readme" >&2; exit 1 ;;
esac
[[ -n "$glibc" ]] || { echo "check-needs: $readme names no version of glibc" >&2; exit 1; }
[[ $# -gt 0 ]] || { echo "check-needs: no program named" >&2; exit 1; }

bad=0
for file in "$@"; do
    symbols="$(objdump -T "$file")"
    for pair in "GLIBC $glibc" "GLIBCXX $glibcxx"; do
        read -r kind most <<< "$pair"
        needs="$(grep -oE "\b${kind}_[0-9.]+" <<< "$symbols" | sed "s/^${kind}_//" | sort -Vu | tail -1 || true)"
        [[ -n "$needs" ]] || { echo "check-needs: $file asks for no $kind: this check does not fit the build any more" >&2; bad=1; continue; }
        if [[ "$(printf '%s\n%s\n' "$needs" "$most" | sort -V | tail -1)" != "$most" ]]; then
            echo "check-needs: $file needs ${kind}_$needs, but packaging/README.txt promises to run with $most" >&2; bad=1
        else
            echo "$(basename "$file"): ${kind}_$needs (promised: $most)"
        fi
    done
done
exit "$bad"
