# Building OpenMOO2

C++20, CMake presets, vcpkg with a pinned baseline ([ADR 0003](decisions/0003-language-and-build.md)). The build
system is adapted from the OpenA4 project (commit `c990b4e16ef4a2e96c7fe3e3b459c06b145bbdee` of the owner's a4 repo).
No game data is needed to build or to run the tests.

## Prerequisites

| Platform | Needed |
|---|---|
| Windows | Visual Studio Build Tools (or Visual Studio) with the **C++ x64 workload**, CMake >= 3.28, Ninja, Git, Python 3 (`py -3`) |
| Linux | GCC >= 13 or Clang >= 17, CMake >= 3.28, Ninja, Git, curl, zip, unzip, tar, pkg-config, Python 3, and the system packages vcpkg's SDL3 build needs (Debian/Ubuntu: `libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxrender-dev libxtst-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev libudev-dev libltdl-dev libtool-bin autoconf automake libtool autoconf-archive gettext autopoint gperf bison flex python3-venv`). `libdecor-0-dev` is not needed: `cmake/vcpkg-ports/wayland` brings its header (#1578) |

vcpkg is cloned and bootstrapped by the build scripts into `local/tools/vcpkg` (Windows) and `local/tools/vcpkg-linux`
(Linux/WSL); its downloads and binary caches stay in `local/cache/`. Everything under `local/` is git-ignored. In a git
worktree the tools and caches of the main working tree are used (override: `OPENMOO2_LOCAL_DIR`).

On Windows, `build.ps1` runs under PowerShell 7 (`pwsh`) and under Windows PowerShell 5.1. Keep the path of the folder for
tools and caches short: the libraries of vcpkg build deep trees below it, and Windows programs stop at 260 characters.
Above 60 characters the script warns before it begins; then set `OPENMOO2_LOCAL_DIR` to a short folder, for example
`C:\om2local` (#1935).

The first build compiles all libraries, later ones take them from the binary cache. The longest is protobuf, which comes with the library of
network play (#2483): 12 minutes on one of our machines. On Windows the host triplet is the target's, so its tool is not built a second time.

## Build and test

One command each (configure, build, test; low CPU priority, parallelism capped at max(2, cores / 4), override with
`OPENMOO2_JOBS`; CI runs at full speed):

```powershell
.\build.ps1                              # Windows, preset windows-debug
.\build.ps1 build -Preset windows-release
.\build.ps1 test -Preset windows-asan
.\build.ps1 -BuildDir local\build\mine   # own build folder (parallel builds)
```

```sh
./build.sh                               # Linux / WSL, preset linux-gcc-debug
./build.sh all linux-clang-sanitize      # ASan + UBSan
./build.sh build linux-gcc-release
```

### Fuzzing (Linux, clang)

The parser fuzzers are built by the `linux-clang-sanitize` preset; `ctest` runs each for a few seconds as
`fuzz-smoke.*` (corpus in the build tree). A longer manual campaign:

```sh
./build.sh all linux-clang-sanitize                        # once
OPENMOO2_FUZZ_TARGETS="fuzz_lbx" OPENMOO2_FUZZ_SECONDS=120 ./build.sh fuzz linux-clang-sanitize
```

New inputs (libFuzzer names them by their SHA-1) go to the scratch folder `local/fuzz/<target>/corpus` (git-ignored);
the committed folders `tests/fuzz/*-seeds/` are passed only as a second, read-only corpus and never change (#58).
Never run a fuzz binary by hand with a seed folder as its first corpus argument. Copy an input worth keeping into the
seed folder yourself and commit it with a readable name.

Output goes to `local/build/<preset>`. Without the scripts: set `VCPKG_ROOT` and run
`cmake --preset <preset>`, `cmake --build local/build/<preset>`, `ctest --test-dir local/build/<preset>`.

## Presets

| Preset | Compiler | Notes |
|---|---|---|
| `windows-debug` / `windows-release` | MSVC | triplet `x64-windows-static-md`; release = RelWithDebInfo |
| `windows-checked` | MSVC | optimised, but asserts and the bounds checks of the standard containers stay on; for the tests against the original ([reference suite](tools/reference-suite.md)) |
| `windows-debug-fast` | MSVC | Debug with optimisation: the checked iterators of the debug libraries, no check for unset variables |
| `windows-asan` | MSVC | Debug + AddressSanitizer |
| `linux-gcc-debug` / `linux-gcc-release` | g++ | debug has `_GLIBCXX_ASSERTIONS` |
| `linux-clang-sanitize` | clang++ | Debug + AddressSanitizer + UndefinedBehaviorSanitizer, `-fno-sanitize-recover`; line tables only as debug information (reports name function, file and line; for a debugger with variables add `-DCMAKE_CXX_FLAGS_DEBUG=-g`), linked with lld where found, one program at a time (the largest link took 9.2 GB before, 6.9 GB now) |
| `linux-clang-thread` | clang++ | Debug + ThreadSanitizer, by hand for what runs on two threads (`ctest -R "side loop|import flow|stop: |errand|load page|turn"`, #2408, #2536) |
| `macos-clang-debug` | Apple clang | only for the check whether it compiles ([`ci-runners.md`](ci-runners.md)); warnings are no errors |

Windows and Linux are built for x64 only: the network library refuses libsodium on ARM.

Warnings are errors (`OPENMOO2_WARNINGS_AS_ERRORS=OFF` to relax locally). Formatting: `.clang-format` (Google-based,
4 spaces, 120 columns); static analysis: `.clang-tidy`.

## Layout and layer rule

`src/<layer>/` is one CMake target `openmoo2::<layer>` per layer of
[ADR 0005](decisions/0005-architecture-and-determinism.md); the namespace is `openmoo2::<layer>`, headers are
`openmoo2/<layer>/...`:

`core` (0) < `formats` (1) < `sim`, `package`, `scripting` (2) < `content`, `save`, `campaign`, `mods` (3) < `editor`, `render`, `audio` (4) <
`ui`, `platform`, `net` (5) < `app`, `cli`, `viewer` (6). `ui` draws into render's canvas, so it sits above `render`, beside
`platform` (#61; the screen structure: [`design/ui-screens.md`](design/ui-screens.md)). Layers without code yet are INTERFACE libraries. The asset viewer is its own program, `openmoo2-viewer` ([`tools/viewer.md`](tools/viewer.md)).

A layer may link and include only layers with a lower number, and only `platform` uses SDL3 and OpenAL Soft. Two checks enforce it:
`openmoo2_add_module()` in `cmake/OpenMOO2Options.cmake` stops the configure step on a linking violation, and
`scripts/ci/check_layers.py` (ctest `layer_check`, also run by CI) checks `#include`s, CMake link lists and the SDL3
rule, and that threads are started by `CoveredThread` or `covered_async` alone (`core/covered_thread.hpp`, #2612), which bring the cover for crash reports. A new layer goes into both tables.
`scripts/ci/check_empire_codes.py` (CI) refuses raw empire numbers and plain offsets of the fields per empire in `src/sim`,
`src/save`, `src/app`, `src/ui` and `src/render`, and arrays (not in the last two), masks and loops for eight empires
([`design/more-empires.md`](design/more-empires.md), sections 2.1 to 2.6).
`scripts/ci/check_website_numbers.py` (`ci.yml` and `pages.yml`) compares the numbers in the tables of seven rules pages of the
website, English and German, with `data/rules/classic-1.31`, and wants the repairs that "Recommended" leaves out to come
from the register. It does not compare most labels of the rows, worked examples or other pages; its head names what is left out.
`scripts/ci/check_switch_tests.py` (CI) refuses a switch of the Rules window that no test asks for ([`design/rule-options.md`](design/rule-options.md)
"A test asks for every switch").
`scripts/ci/check_game_rules.py` (CI) refuses ways to the rule tables without the switches of the running game
([`design/rule-options.md`](design/rule-options.md) "One way to the rules").

## Programs

- `openmoo2`: the game program. It starts in the main menu; without game data a person first gets the import screen
  ([`installation.md`](installation.md)), and a headless or scripted run shows a test picture. `--load SAVEn.GAM` opens
  a save and plays on from it (pictures from `--data DIR` or the importer's default folder). `--classic` = exactly 640x480 at a whole-number factor (ADR 0004);
  the default, Remake = the picture fills the window (`widescreen` in [`configuration.md`](configuration.md): `fill` enlarges 480 rows by any factor, `crisp` uses whole pixel sizes, `off` is 640x480 with bars).
  `--headless` (dummy video and audio drivers, software renderer) with `--frames N` for tests; `--snap PATH` writes
  the 640x480 screen as PNG at the end (game data: never commit it); `--input-script FILE` and `--snap-at TICK PATH`
  (headless only) feed scripted keys/clicks at ticks and take screenshots at ticks for navigation tests, see
  [`tools/input-script.md`](tools/input-script.md); `--help` lists the rest.
  At start the program reads the rule tables (`data/rules/classic-1.31`, found next to the program or in a parent folder;
  `--rules DIR` or `OPENMOO2_RULES_DIR` override, see [`tools/rule-tables.md`](tools/rule-tables.md)) and stops with a clear
  message when they are missing or damaged.
  `--data DIR` is any folder that directly holds the game's `*.LBX` files: the importer's output folder (the default)
  or an installed game folder (read only, nothing is written there). The program identifies the folder with the
  importer's edition detection and logs a warning (it never refuses) when the data is not the official 1.31 that 1.31
  saves expect: an older edition (1.1, 1.2), the digital 1.40b-era English data, a folder no known edition matches, or
  another default language. Hashing a full folder takes seconds, so the verdict is cached in `edition-check.cache`
  in the user's folder (headless runs: in the folder of `OPENMOO2_CONFIG_DIR` or `--settings`, else in the system's
  temporary folder), keyed by the `*.LBX` names, sizes and times (an unchanged folder is judged in
  milliseconds; `--headless`/`--frames` runs wait for the check, so only the first run per folder is slow). Without `--log`/`OPENMOO2_LOG` the console shows warnings and errors only (each error
  once); the log file (`--log-file`) keeps the ADR 0011 levels. A save whose fields the map uses are out of range is
  refused with the offset and value (`SAVE1.GAM: at offset 0x31BE4: ... value 7 ...`); damage in links the map does
  not read gives a warning (see [`design/ui-screens.md`](design/ui-screens.md), "Save sanity checks").
- `openmoo2-tool`: the fan and modding tool (`<area> <action>`, `--json`, `--help` with examples on every command,
  documented exit codes, no prompts): see [`tools/README.md`](tools/README.md).
- `openmoo2-viewer`: the window that shows archives and pictures of your own copy
  ([`tools/viewer.md`](tools/viewer.md)). It is built with the others but is not part of the release packages.

## Tests

Catch2 3 (`tests/<module>/*_test.cpp`, picked up automatically, one executable `openmoo2_tests`; `openmoo2_script_refusal_tests` and
`openmoo2_sound_thread_tests` replace the memory functions and are programs of their own), plus ctest entries such as
`layer_check`, `mode_check`, `save_field_tables` and `smoke_openmoo2_*` (the real programs, headless, a few frames). Tests never play sound or open a
visible window: `SDL_VIDEO_DRIVER=offscreen`, `SDL_AUDIO_DRIVER=dummy` are set per test.

Data-gated tests skip without the player's data: `MOO2_LBX_DIR` (LBX round trip), `MOO2_SAVE_DIR` (save round trip; set it before configuring to also register the
parity test against `savecmp.py`, see [`tools/save.md`](tools/save.md)) and `OPENMOO2_RNG_RECORDING` (RNG
parity: a recording made with `original/tools/rng_record.py`, see [`re/rng.md`](re/rng.md)) and
`OPENMOO2_GALAXY_CASES` with `MOO2_LBX_DIR` (the galaxy map against DOSBox captures, a local case file, see
[`re/galaxy-map.md`](re/galaxy-map.md) and `tests/ui/galaxy_map_data_test.cpp`) and `OPENMOO2_ECONOMY_CASES` with
`MOO2_SAVE_DIR` (the economy on real saves against the model, see [`re/economy.md`](re/economy.md) "C++ port") and `OPENMOO2_LEADERS_CASES` with
`MOO2_SAVE_DIR` (leaders, events, council and end of the game on real saves, see [`re/council.md`](re/council.md) "C++ port"). Never on
CI runners. **One command sets all of these** and runs them: [`tools/reference-suite.md`](tools/reference-suite.md) (before every merge to `main`).

`OPENMOO2_PICTURES_DIR` and `OPENMOO2_SCREEN_DUMP` (a folder each) write pictures of windows to look at. In some tests they also change what the test does (more ticks
while a picture is taken), so a data test counts as green only in a run without them.

## Logging and crash reports

Files, sizes and bug reports: [`logging.md`](logging.md); which level for what: [`coding-style.md`](coding-style.md).
[ADR 0011](decisions/0011-logging-and-crash-reports.md): `openmoo2/core/log.hpp` (levels, per-module levels via
`--log info,platform=debug` or the environment variable `OPENMOO2_LOG`, breadcrumbs with `OPENMOO2_LOG_SCOPE`),
`openmoo2/core/crash.hpp` (report with stack trace, breadcrumbs and last log lines; minidump on Windows).

## The number of the build

Two builds between two releases have the same version. So every build also has a number (#943): the first ten digits of a SHA-256 over the
program's sources (`src`), its rule tables (`data/rules`) and what its libraries are made of (`vcpkg.json`, `cmake/vcpkg-ports`), without
carriage returns, so the same sources have the same number on every system. `cmake/BuildNumber.cmake` makes it at every build, without git, and writes its file only when the number changed. The log, the
crash report, `openmoo2 --version` and recordings show it (`full_version()`); saves, the setup and `openmoo2-tool` show the version alone.

## Version number

Until 1.0 the version is `0.N.F` (#2642): 0 is the major version, N counts our builds, F counts a further fix within the same build (rare). A build is a batch
of changes that brings a new program to `main`, and N is the number of that batch: batch 165 is `0.165.0`. Every such batch raises it, in the one place
`project(VERSION)` in `CMakeLists.txt`; changes of documents or the website alone do not. The Remake shows it at the lower right of the main menu, where Classic
keeps the original's "Version 1.31". The number of the build (above) tells two programs of one version apart.

A higher version only says "newer": saves of older versions still load. A recording of an older version can be watched when it names the way its
turns were calculated and has the same rule tables; one without that number (from before 2026-12-25) only with the version that made it
([`design/replay.md`](design/replay.md)). A mod or campaign that names a version (`needs_game`) needs that one or
a later one, so a package made for 1.0.0 is still refused before 1.0.

## Release packages

The Windows setup (Inno Setup 7, per user, portable option, unattended mode, start menu entries for Remake and Classic)
and the Linux AppImage are built from a release build; one version number (`project(VERSION)` in `CMakeLists.txt`) feeds
`--version`, the setup and the AppImage. `cmake --install <build> --prefix <stage>` produces the layout of
`cmake/OpenMOO2Install.cmake` (`openmoo2` and `openmoo2-tool`, rule tables, campaigns, licence, third-party notices, the licence of every vcpkg library,
desktop entry and icons); the packaging scripts take it from there. No game data goes into a package. The package's
readme is `packaging/README.txt` (English and German). On Windows the two programs carry an icon, a version resource
and a manifest that makes paths and arguments UTF-8 (`cmake/OpenMOO2WindowsProgram.cmake`); builds other than Debug
keep no source or symbol folder of the build machine in our own code (libraries from vcpkg still name their build
folders), and the AppImage's programs are stripped.

```powershell
.\build.ps1 configure -Preset windows-release -BuildDir local\build\windows-release
.\build.ps1 build -Preset windows-release -BuildDir local\build\windows-release
.\packaging\windows\build-installer.ps1 -BuildDir local\build\windows-release   # needs Inno Setup 7 (-Iscc, $env:OPENMOO2_ISCC, local\tools\innosetup-*)
```

```sh
./build.sh configure linux-gcc-release
./build.sh build linux-gcc-release
bash packaging/linux/build-appimage.sh local/build/linux-gcc-release local/package/linux   # downloads appimagetool, hash-checked
```

CI builds both only when started by hand: *Actions > Packages > Run workflow* with `build_packages` ticked (off by default;
`.github/workflows/package.yml`). The run smoke-tests them (`packaging/windows/smoke-test.ps1`, on a throw-away machine
only: silent install, version, every file of the list, a first start, an update that keeps the player's files, portable mode beside an
installed copy and the folders it refuses, uninstall, a headless start that must not open the import screen) and keeps them as artifacts of the run for a few days.
**What a package must hold** says one list for both (`packaging/contents.py`, #2530, #2531), made from the build itself: the programs, every file
below `data/`, the readme and notices, and the licence text of every library that vcpkg has built for it. A file that is missing stops the package. The list
with check numbers lies beside the package as `contents.txt`, and the smoke tests compare the installed or unpacked package with it.
**A first start** (`packaging/first_start.py`, #2533) runs the program with a window of SDL's invisible driver, without game data and with folders of
its own: settings file, small log, import screen, a second start that keeps a changed setting. Both also run in every build (`smoke_package_layout`). By
hand stay: a window on a real screen, the AppImage by double click (FUSE), an account whose name has an umlaut, "all users".
Both scripts put the symbols of the programs into the folder `symbols` beside the package, and the run keeps them too:
without the symbols of exactly that build a crash report shows addresses instead of names. For a release they must be
kept as long as the release; they name folders of the machine that built them.
Licences of parts that vcpkg does not know lie in `packaging/licenses/`.
OpenAL Soft (#1878) is the one library that is not part of the programs: vcpkg builds it as a shared file
(`cmake/vcpkg-ports/openmoo2-openal`), the build copies it beside `openmoo2` and the tests, `src/platform` loads it when it is needed.
Both scripts put its source beside the package (`packaging/library_source.py`): it has to go out with it.
Nothing is published, no tag, no release: releases happen only on the owner's word
([`release.md`](release.md), with the check for new versions of all libraries). The icons come from
`packaging/make_icons.py` (an own design, committed). Usage for players: [`installation.md`](installation.md).

## Continuous integration

`.github/workflows/ci.yml` runs on pushes to `main` and manual runs only (feature branches are verified with the
commands above, or on GitHub's machines with `build-branch.yml`: [`ci-runners.md`](ci-runners.md#building-a-branch-on-github)). Jobs: `changes`, `guard` (no game data, licence headers), `tests (python)` (incl. the checks of layers, modes, empire numbers, rules and the fix register), `format` (clang-format 21), `linux`
(`linux-clang-sanitize`, `linux-gcc-release`, `linux-gcc-debug`), `windows` (`windows-debug`, and the small program
`openmoo2_reader_tests` from `windows-checked`), `linux-parts` (proves that every test ran once when the sanitizer tests run in three
parts, which they do on GitHub's machines only), and the required `gate`. `macos.yml` tries once a week whether it
compiles on macOS. Of the Linux jobs only `linux-clang-sanitize` runs on the
shared self-hosted runners, when the repository variable `USE_SELF_HOSTED` is `true`; the others on `ubuntu-24.04`
([`ci-runners.md`](ci-runners.md)); Windows on the self-hosted
one while `USE_SELF_HOSTED_WINDOWS` is `true`, else on `windows-latest`. sccache and the vcpkg caches are used
everywhere (on our machines on their own disk). A push that changes only `**/*.md`, `docs/**` or `website/**` starts no run.
