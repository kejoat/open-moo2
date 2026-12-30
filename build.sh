#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Configure, build and test OpenMOO2 on Linux (GCC/Clang + Ninja + vcpkg), one command. See docs/building.md.
#   ./build.sh [all|configure|build|test|fuzz|clean] [preset] [build-dir]   (default: all linux-gcc-debug)
#   fuzz = manual libFuzzer campaign (preset linux-clang-sanitize, already built): OPENMOO2_FUZZ_TARGETS="fuzz_lbx ..."
#   (default: all), OPENMOO2_FUZZ_SECONDS=60 per target; new inputs go to local/fuzz/<target>/corpus, never the seeds
set -euo pipefail

# Keep the machine usable: low CPU/IO priority and capped parallelism (not in CI). Default jobs = max(2, cores / 4);
# OPENMOO2_JOBS overrides. CI (env CI set) keeps full speed.
if [[ -z "${CI:-}" ]]; then
    jobs="${OPENMOO2_JOBS:-}"
    if ! [[ "$jobs" =~ ^[1-9][0-9]*$ ]]; then jobs=$(( $(nproc) / 4 )); (( jobs < 2 )) && jobs=2; fi
    export CMAKE_BUILD_PARALLEL_LEVEL="$jobs" CTEST_PARALLEL_LEVEL="$jobs" VCPKG_MAX_CONCURRENCY="$jobs"
    if [[ -z "${OPENMOO2_NICED:-}" ]]; then
        export OPENMOO2_NICED=1
        if command -v ionice >/dev/null; then exec nice -n 10 ionice -c 3 "$0" "$@"; else exec nice -n 10 "$0" "$@"; fi
    fi
elif [[ -z "${CTEST_PARALLEL_LEVEL:-}" ]]; then
    CTEST_PARALLEL_LEVEL="$(nproc 2>/dev/null || sysctl -n hw.ncpu)"   # macOS has no nproc
    export CTEST_PARALLEL_LEVEL
fi
action="${1:-all}"
preset="${2:-linux-gcc-debug}"
repo="$(cd "$(dirname "$0")" && pwd)"
# Tools/caches are shared: in a linked git worktree use the main tree's local/; OPENMOO2_LOCAL_DIR overrides.
if [[ -n "${OPENMOO2_LOCAL_DIR:-}" ]]; then
    local_dir="$OPENMOO2_LOCAL_DIR"
elif common="$(git -C "$repo" rev-parse --path-format=absolute --git-common-dir 2>/dev/null)"; then
    local_dir="$(dirname "$common")/local"
elif [[ -f "$repo/.git" ]] && command -v wslpath >/dev/null; then
    # WSL in a worktree made by Windows git: .git says "gitdir: C:/<repo>/.git/worktrees/<name>", which Linux git
    # cannot read; map it to /mnt/c/<repo> instead of cloning a second vcpkg into the worktree.
    gitdir="$(sed -n 's/^gitdir: //p' "$repo/.git" | tr -d '\r')"
    local_dir="$(dirname "$(dirname "$(dirname "$(wslpath -u "$gitdir")")")")/local"
else
    local_dir="$repo/local"
fi
dir="${3:-$repo/local/build/$preset}"   # build output stays per worktree; own build folder allows parallel builds
[[ -n "${VERBOSE:-}" ]] && echo "tools/cache dir: $local_dir" >&2

case "$action" in all|configure|build|test|fuzz|clean) ;; *) echo "unknown action: $action" >&2; exit 2 ;; esac
cd "$repo"
[[ "$dir" == /* ]] || dir="$repo/$dir"

if [[ "$action" == clean ]]; then rm -rf "$dir"; echo "removed $dir"; exit 0; fi

for tool in cmake ninja git; do
    command -v "$tool" >/dev/null || { echo "missing tool: $tool (see docs/building.md)" >&2; exit 1; }
done

# vcpkg and all its caches live inside the repository (project rule: nothing outside the repo folder).
vcpkg="$local_dir/tools/vcpkg-linux"
[[ -d "$vcpkg/.git" ]] || git clone -q https://github.com/microsoft/vcpkg "$vcpkg"
bash "$repo/scripts/vcpkg_commit.sh" "$vcpkg" "$repo/vcpkg.json"  # an older clone does not know newer libraries
[[ -x "$vcpkg/vcpkg" ]] || "$vcpkg/bootstrap-vcpkg.sh" -disableMetrics
export VCPKG_ROOT="$vcpkg"
export VCPKG_DOWNLOADS="$local_dir/cache/vcpkg-downloads"
export VCPKG_DEFAULT_BINARY_CACHE="$local_dir/cache/vcpkg-binary-linux"
export VCPKG_DISABLE_METRICS=1
mkdir -p "$VCPKG_DOWNLOADS" "$VCPKG_DEFAULT_BINARY_CACHE"

# vcpkg's buildtrees/packages are not locked across build folders: each build folder gets its own; finished ports
# still come from the shared binary cache.
vcpkg_opts="--x-buildtrees-root=$dir/vcpkg-buildtrees;--x-packages-root=$dir/vcpkg-packages;--clean-buildtrees-after-build;--clean-packages-after-build"

if [[ "$action" == all || "$action" == configure ]]; then
    [[ "$(uname -s)" == Linux ]] && bash "$repo/scripts/pipewire_archive.sh" "$VCPKG_DOWNLOADS"  # its server packs it differently now
    preload=()
    # WSL on a Windows drive: Windows (e.g. Defender's on-access scan) briefly holds files vcpkg has just written, so
    # its renames of extracted sources fail at random with "Permission denied". A small LD_PRELOAD shim retries them
    # (scripts/wsl/rename-retry.c), for the configure step only.
    if [[ "$dir" == /mnt/* ]] && grep -qi microsoft /proc/version 2>/dev/null; then
        mkdir -p "$dir"
        cc -O2 -shared -fPIC -o "$dir/rename-retry.so" "$repo/scripts/wsl/rename-retry.c" -ldl
        preload=(env "LD_PRELOAD=$dir/rename-retry.so")
    fi
    ${preload[@]+"${preload[@]}"} cmake --preset "$preset" -B "$dir" "-DVCPKG_INSTALL_OPTIONS=$vcpkg_opts"
fi
if [[ "$action" == all || "$action" == build ]]; then cmake --build "$dir"; fi
if [[ "$action" == all || "$action" == test ]]; then
    # Extra ctest arguments: OPENMOO2_CTEST_ARGS="-R smoke" ./build.sh test
    read -r -a ctest_extra <<< "${OPENMOO2_CTEST_ARGS:-}"
    export SDL_AUDIO_DRIVER=dummy SDL_AUDIODRIVER=dummy OPENMOO2_MUTE=1 SDL_VIDEO_DRIVER=offscreen
    ctest --test-dir "$dir" --output-on-failure --no-tests=error ${ctest_extra[@]+"${ctest_extra[@]}"}
fi
if [[ "$action" == fuzz ]]; then
    # libFuzzer writes every new input into its FIRST corpus folder: that is a scratch folder under local/ (git-ignored),
    # the committed seed folder is only a read-only extra corpus (listed second), so a run never changes tests/.
    export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1}"
    seconds="${OPENMOO2_FUZZ_SECONDS:-60}"
    [[ "$seconds" =~ ^[1-9][0-9]*$ ]] || { echo "OPENMOO2_FUZZ_SECONDS must be a positive integer, got: $seconds" >&2; exit 2; }
    targets="${OPENMOO2_FUZZ_TARGETS:-}"
    if [[ -z "$targets" ]]; then
        for f in "$dir"/tests/fuzz_*; do [[ -x "$f" && -f "$f" ]] && targets+="$(basename "$f") "; done
    fi
    [[ -n "$targets" ]] || { echo "no fuzz targets in $dir/tests (build preset linux-clang-sanitize first)" >&2; exit 1; }
    for t in $targets; do
        [[ -x "$dir/tests/$t" ]] || { echo "fuzz target not found: $dir/tests/$t" >&2; exit 1; }
        scratch="$repo/local/fuzz/$t"
        mkdir -p "$scratch/corpus"
        seeds="$repo/tests/fuzz/${t#fuzz_}-seeds"
        seed_args=(); [[ -d "$seeds" ]] && seed_args=("$seeds")
        echo "fuzzing $t for ${seconds}s (corpus $scratch/corpus, read-only seeds ${seed_args[*]:-none})"
        (cd "$scratch" && "$dir/tests/$t" -max_total_time="$seconds" -timeout=20 -rss_limit_mb=2048 -max_len=65536 \
            "-artifact_prefix=$scratch/" "$scratch/corpus" ${seed_args[@]+"${seed_args[@]}"})
    done
fi
echo "done: $action ($preset)"
