# Third-party notices

OpenMOO2 is licensed under AGPL-3.0-only ([LICENSE](LICENSE)). Code adapted from the owner's own OpenA4 project
(logging, crash handler, SHA-256, build scripts, scaling rules, the platform layer; a4 commit
`c990b4e16ef4a2e96c7fe3e3b459c06b145bbdee`) is the owner's own work under the same licence; it contains no game data.

Libraries (fetched with vcpkg, not part of this repository; versions pinned by the baseline in `vcpkg.json`):

| Library | Used for | Licence |
|---|---|---|
| [SDL3](https://libsdl.org/) | window, events (platform layer only) | zlib |
| [spdlog](https://github.com/gabime/spdlog) (with [fmt](https://github.com/fmtlib/fmt)) | logging backend (core, private) | MIT |
| [cpptrace](https://github.com/jeremy-rifkin/cpptrace) | stack traces in crash reports (core, private) | MIT |
| [Catch2](https://github.com/catchorg/Catch2) | unit tests only | BSL-1.0 |

Their licence texts come with the packages under `vcpkg_installed/<triplet>/share/<port>/copyright`. Release packages
will ship them (work item of the packaging milestone).

Game data (graphics, sounds, music, texts) of *Master of Orion II* is not part of this project and is never
distributed; the program uses the player's own copy.
