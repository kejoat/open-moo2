#!/usr/bin/env bash
# Configure, build and test OpenMOO2 on Linux (GCC/Clang + Ninja + vcpkg), one command. See docs/building.md.
#   ./build.sh [all|configure|build|test|clean] [preset] [build-dir]   (default: all linux-gcc-debug)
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
    CTEST_PARALLEL_LEVEL="$(nproc)"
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

case "$action" in all|configure|build|test|clean) ;; *) echo "unknown action: $action" >&2; exit 2 ;; esac
cd "$repo"
[[ "$dir" == /* ]] || dir="$repo/$dir"

if [[ "$action" == clean ]]; then rm -rf "$dir"; echo "removed $dir"; exit 0; fi

for tool in cmake ninja git; do
    command -v "$tool" >/dev/null || { echo "missing tool: $tool (see docs/building.md)" >&2; exit 1; }
done

# vcpkg and all its caches live inside the repository (project rule: nothing outside the repo folder).
vcpkg="$local_dir/tools/vcpkg-linux"
[[ -d "$vcpkg/.git" ]] || git clone -q https://github.com/microsoft/vcpkg "$vcpkg"
[[ -x "$vcpkg/vcpkg" ]] || "$vcpkg/bootstrap-vcpkg.sh" -disableMetrics
export VCPKG_ROOT="$vcpkg"
export VCPKG_DOWNLOADS="$local_dir/cache/vcpkg-downloads"
export VCPKG_DEFAULT_BINARY_CACHE="$local_dir/cache/vcpkg-binary-linux"
export VCPKG_DISABLE_METRICS=1
mkdir -p "$VCPKG_DOWNLOADS" "$VCPKG_DEFAULT_BINARY_CACHE"

# vcpkg's buildtrees/packages are not locked across build folders: each build folder gets its own; finished ports
# still come from the shared binary cache.
vcpkg_opts="--x-buildtrees-root=$dir/vcpkg-buildtrees;--x-packages-root=$dir/vcpkg-packages"

if [[ "$action" == all || "$action" == configure ]]; then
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
echo "done: $action ($preset)"
