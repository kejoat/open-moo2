# Release

The steps from `main` to a release, in this order. Nothing is published, tagged or announced without the word of the
owner. What has to be true for version 1.0 stands in the
[release checklist](roadmap/parity-1.0.md#3-release-checklist-c7); how the packages are built stands in
[`building.md`](building.md#release-packages). A step for publishing (tag, release page, download page) follows when the
first release is decided; today no workflow does it.

## 1. Libraries of others (rule of the owner, #1241)

Before **every** release we look for new versions of all libraries and tools of others, take them in and test them.

### Look

```powershell
py -3 -I scripts/check_libraries.py              # --markdown for an issue, --offline lists only what we use
```

The script only reports. It asks the public version lists of vcpkg, GitHub, npm, PyPI, Node.js and the Python versions
of the server; a request holds the address of the list and the general program name `version-check`, nothing about us.
Its test (`scripts/ci/test_check_libraries.py`) works without the net.

| Where our version stands | What it holds |
|---|---|
| `vcpkg.json`, `builtin-baseline` | the libraries of the program and everything they bring along on Windows and Linux |
| `cmake/vcpkg-ports/*/vcpkg.json` | libraries with a recipe of our own (Lua, OpenAL Soft #1878, libFLAC #2091, libvorbis #2123, Wuffs #1177, the font Inter #1726, and `wayland`: the header of libdecor, #1578); one that is a preview is compared with previews |
| `PINS` in the script, group `KEPT` | files of others kept in the repository (none today) |
| `website/package-lock.json` | the website's own packages; what those bring along is not listed |
| `.github/workflows/`, `packaging/`, `scripts/*.ps1` | actions, download addresses, Python, Node.js, clang-format |
| `original/tools/` | tools for the research; no part of the program |

A new library needs its line in `UPSTREAM` or `PINS`; the script or its test says so when it is missing. The compilers,
CMake and the system packages of Linux come from the build machine and are not listed.

| State | Meaning |
|---|---|
| `newer` | there is a newer version, in vcpkg or at the project itself |
| `look` | the two cannot be compared, or vcpkg holds a preview that the project has not released yet |
| `not read` | a list did not answer; the exit code is 2 and the report has a gap: run it again |

### Read

For every line that is not `current`: the project's own list of changes and its page of security notices (on GitHub
*Security > Advisories*). Note for each: does the notice concern our version, our systems (64 bit Windows and Linux) and
a function we use. Look at the notices of the lines that are `current` too: a fault can be known before its repair is out.

### Decide

1. Security repairs that concern us come first, also between releases.
2. Small versions of everything else are taken in together.
3. A new main version, a preview or a change of the compiler or formatter is a decision of its own with an issue. Previews
   are not used for a release, except Wuffs: only its preview reads JPEG and WebP (decision S133), so each new preview is
   taken in like a small version, and the final 0.4 as soon as it is out. Fixed on purpose: clang-format 21 (another version formats the whole code anew) and the
   Ghidra tools, which fit only one version of Ghidra.
4. A completely **new** library needs the owner's yes first.

### Take in and test

A batch of its own, nothing else in it, one commit for each group (vcpkg, website, server, packaging):

- vcpkg: a new `builtin-baseline`. The build scripts bring an older clone of vcpkg to that commit by themselves. If one library must stay behind, an entry in `overrides` with the reason in its issue.
- Own recipes (`cmake/vcpkg-ports`): the version, and the hashes in `portfile.cmake`. For Wuffs download the file from both
  addresses in the recipe and compare them, read the project's list of changes and its open issues for the five readers,
  then run `fuzz_picture` for some minutes and the
  tests `picture files` in an optimised build of each compiler, also when only a compiler is new (the server runs them with `windows-checked`,
  the build of the Windows setup with `windows-release`): MSVC once dropped a check
  ([`own-pictures.md`](design/own-pictures.md#a-check-that-the-compiler-dropped)).
  For libFLAC: only what touches `stream_decoder.c` and the files beside it in the recipe counts for us; read the list of changes and the
  open issues for those, then run `fuzz_sound` and `fuzz_flac` for some minutes and the tests `own sounds`.
  For libvorbis: its recipe takes one state of the project's repository, because the last release is of 2020. Read what came since
  (changes and open reports for the files in the recipe), take a release as soon as there is one, leave out each patch the project has
  itself, and run the tests `own sounds` once without each of the others: one must fail. Then `fuzz_sound` and `fuzz_flac` for some
  minutes. libogg stands in the same recipe, only its reader of bits.
  For Inter: the commit of its release and all three hashes ([`reading-font.md`](design/reading-font.md) "A new version"), then look at the letters in every size.
  For OpenAL Soft: nobody publishes security notices for it, so read its list of changes for the mixer, sources, head data and the loopback
  mode; apply the three patches anew (`newer-compilers` and `rooms-with-headphones` are gone when the project's own release has the repairs) and look for new calls of
  `getenv`, new files and new sound systems; then the tests `spatial*`, which would notice settings from outside. The loudness for two
  speakers follows its table `StereoConfig` (`src/platform/src/spatial_mixer.cpp`).
  For GameNetworkingSockets (strangers can reach it from the internet, so a repair of a hole there means a release within days): the
  project's list of changes, its commits with "security", "crash", "bounds" or "malicious", and NVD under "Game Networking Sockets"
  (the project publishes no notices of its own); then the tests of `net` on Windows and Linux. Its recipe switches the library's log file off and stops when that place has changed. It is compiled anew with every new protobuf.
  For protobuf only notices for C++ count, for libsodium those for `crypto_scalarmult_ristretto255`, `crypto_secretstream`, AES-256-GCM, X25519 and Ed25519.
- Website: change `package.json`, build the lock file anew, `npm run check`, `npm run build`, and look at the pages.
- Downloads: change address **and** hash together. Actions: the full commit, with the exact version as comment.
- `THIRD_PARTY_NOTICES.md` in the same commit: versions, new or changed licences, known notices. The script compares the
  names and the versions that stand there.

Then all tests: every system, the memory check with sanitizers, the comparisons with the original, and both packages once
(started by hand). If something breaks, the old version stays and the reason stands in an issue.

## 2. Everything else

- [ ] The [release checklist](roadmap/parity-1.0.md#3-release-checklist-c7); `py -3 -I scripts/parity_status.py` counts it.
- [ ] The tests that need a graphics card, on a Windows PC that has one. No run of CI or `build.ps1` reaches them (their
      video driver draws without a card). The windows stay hidden; a skipped case is a failure here:

      ```powershell
      $env:SDL_VIDEO_DRIVER = $null; $env:OPENMOO2_CARD_TESTS = '1'; $env:OPENMOO2_MUTE = '1'; $env:SDL_AUDIO_DRIVER = 'dummy'
      .\local\build\windows-release\tests\openmoo2_tests.exe "[card]"
      ```
- [ ] `main` is green on the server, and the packages were built from exactly this commit and tried once on a clean
      Windows and a clean Linux.
- [ ] `OpenMOO2-<version>-openal-soft-source.zip` lies beside the packages (licence of OpenAL Soft; both package scripts make it).
- [ ] The version in `project(VERSION)` of `CMakeLists.txt` is the new one.
- [ ] The owner says "release".
