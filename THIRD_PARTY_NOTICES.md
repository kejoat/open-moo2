# Third-party notices

OpenMOO2 is licensed under AGPL-3.0-only ([LICENSE](LICENSE)). Code adapted from the owner's own OpenA4 project
(logging, crash handler, SHA-256, build scripts, scaling rules, the platform layer, the closed room for scripts; a4 commit
`c990b4e16ef4a2e96c7fe3e3b459c06b145bbdee`) is the owner's own work under the same licence; it contains no game data.

Libraries (fetched with vcpkg, not part of this repository; versions pinned by the baseline in `vcpkg.json`;
before every release they are checked for new ones, [`docs/release.md`](docs/release.md)):

| Library | Used for | Licence |
|---|---|---|
| [SDL3](https://libsdl.org/) | window, events (platform layer only) | zlib |
| [spdlog](https://github.com/gabime/spdlog) (with [fmt](https://github.com/fmtlib/fmt)) | logging backend (core, private) | MIT |
| [cpptrace](https://github.com/jeremy-rifkin/cpptrace) | stack traces in crash reports (core, private) | MIT |
| [libdwarf](https://github.com/davea42/libdwarf-code) | Linux: names in stack traces (brought by cpptrace) | LGPL-2.1 |
| [zlib](https://zlib.net/), [zstd](https://github.com/facebook/zstd) | Linux: compressed debug information (brought by libdwarf) | Zlib, BSD-3-Clause |
| [liburing](https://github.com/axboe/liburing) | Linux: file access (brought by SDL3) | MIT or LGPL-2.1 |
| [Wuffs](https://github.com/google/wuffs) 0.4.0-alpha.13 | the player's own pictures that are no PNG: JPEG, WebP, BMP, TGA, GIF (formats, private); the project's release file, unchanged, with a recipe of our own (`cmake/vcpkg-ports/openmoo2-wuffs`) | MIT (or Apache-2.0), Copyright 2023 The Wuffs Authors |
| [libdecor](https://gitlab.freedesktop.org/libdecor/libdecor) 0.2.5 | Linux: the title bar on GNOME. Only its header is used to build SDL3 (`cmake/vcpkg-ports/wayland`); the library is loaded from the player's system, when it is there | MIT, Copyright 2017-2018 Red Hat Inc., 2018 Jonas Ådahl, 2019 Christian Rauch: `licenses/wayland.txt` |
| [Catch2](https://github.com/catchorg/Catch2) | unit tests only | BSL-1.0 |
| [libFLAC](https://github.com/xiph/flac) 1.5.0 | Remake: own music and sounds that are FLAC (formats, private); only its reader, unchanged, with a recipe of our own (`cmake/vcpkg-ports/openmoo2-flac`) | BSD-3-Clause, Copyright (C) 2000-2009 Josh Coalson, 2011-2025 Xiph.Org Foundation: `licenses/openmoo2-flac.txt` |
| [libvorbis](https://github.com/xiph/vorbis), [state of 2026-08-04](https://github.com/xiph/vorbis/tree/1b75110b5a2754ba1931d82dd83cb822b266a21d) | Remake: own music and sounds that are OGG (formats, private); only its reader, one state of the project's repository with four small changes of ours, and the reader of bits of [libogg](https://github.com/xiph/ogg) 1.3.6; a recipe of our own (`cmake/vcpkg-ports/openmoo2-vorbis`) | BSD-3-Clause, Copyright (c) 2002-2020 Xiph.org Foundation: `licenses/openmoo2-vorbis.txt` |
| [Inter](https://github.com/rsms/inter) 4.1 | the letters for long texts in the campaign editor (ui, private); the project's font file, unchanged, with a recipe of our own (`cmake/vcpkg-ports/openmoo2-inter`); a tool of the build makes pictures of its letters, the font file itself is not shipped | SIL OFL 1.1, Copyright (c) 2016 The Inter Project Authors |
| [OpenAL Soft](https://github.com/kcat/openal-soft) 1.25.2 | Remake: sounds with a place in battles, also around the head with headphones, and the echo of rooms (platform, private); a file of its own (`OpenAL32.dll`, `libopenal.so.1`) that is loaded when it is needed; built with small changes (`cmake/vcpkg-ports/openmoo2-openal`); it brings {fmt} 11.2.0, Microsoft GSL and PFFFT | LGPL-2.1 (the project: LGPL-2.0-or-later), parts BSD-3-Clause and MIT, Copyright (C) 1999-2026 by its authors: `licenses/openmoo2-openal.txt` |
| [Lua](https://www.lua.org/) 5.5.1 | scripts of campaigns (scripting layer, private); compiled with small changes (`cmake/vcpkg-ports/openmoo2-lua`) | MIT, Copyright (C) 1994-2026 Lua.org, PUC-Rio |
| [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets) (GNS) 1.6.1 | network play: the line between two programs (net, private); the project's release with a recipe of our own (`cmake/vcpkg-ports/openmoo2-gns`): static, without its way through routers and its log file | BSD-3-Clause, Copyright (c) 2018, Valve Corporation; its SHA-1 comes from wpa_supplicant, BSD-3-Clause, Copyright (c) 2002-2012, Jouni Malinen and contributors: `licenses/openmoo2-gns.txt` |
| [libsodium](https://github.com/jedisct1/libsodium) | network play: the encryption and the proof of the code word (net, private) | ISC, Copyright (c) 2013-2026 Frank Denis |
| [protobuf](https://github.com/protocolbuffers/protobuf) with its utf8-range | the messages inside of GameNetworkingSockets (brought by it) | BSD-3-Clause, Copyright 2008 Google Inc.; utf8-range: MIT, Copyright (c) 2019 Yibo Cai, 2022 Google LLC |
| [abseil](https://github.com/abseil/abseil-cpp) | brought by protobuf | Apache-2.0 |

Release packages ship the licence text of every library that is part of the programs, as vcpkg recorded it for that
build (folder `licenses`, `<library>.txt`). The folder lists every library that was built for the package, on Linux also
some that the program only loads from the system when it runs.

**OpenAL Soft** is under the GNU Lesser General Public License 2.1. You may change it and put your own file in place of
ours; nothing checks it ([`docs/installation.md`](docs/installation.md#the-sound-library)). You may also reverse engineer
the program to find faults of such a change. The source of exactly this file (the project's archive, our recipe and our
patches) lies as `OpenMOO2-<version>-openal-soft-source.zip` at the same place as the packages of every release.
The built-in head data (for headphones) come from the [KEMAR measurements](http://sound.media.mit.edu/resources/KEMAR.html)
by Bill Gardner and Keith Martin, Copyright 1994 MIT Media Laboratory.

Parts of the packages that do not come from vcpkg:

| Part | Where | Licence |
|---|---|---|
| [AppImage type-2 runtime](https://github.com/AppImage/type2-runtime/tree/20251108), with musl, libfuse, squashfuse, zstd, zlib and mimalloc | the start program at the beginning of the AppImage, unchanged | MIT; the libraries MIT, LGPL-2.1, BSD, Zlib: `licenses/appimage-runtime.txt` |
| [Inno Setup](https://jrsoftware.org/isinfo.php) | the Windows setup and the uninstaller | Inno Setup License: `licenses/inno-setup.txt` |
| [Microsoft Visual C++ runtime](https://learn.microsoft.com/cpp/windows/redistributing-visual-cpp-files) (`msvcp140*.dll`, `vcruntime140*.dll`, `concrt140.dll`) | Windows: files beside the programs, unchanged | Microsoft Software License Terms |

Their texts are kept in `packaging/licenses/` (those of Microsoft: the link). A new version of the AppImage runtime or of
Inno Setup needs a look at its licences too.

## Website (`website/`, issue #64)

npm packages, installed from `website/package-lock.json` at build time (not part of this repository); only the built
pages, the fonts and the search script are published. Checked 2026-12-16: `npm audit signatures` verified the registry
signatures of all 374 packages, no package has an install script, publishers are the projects' own npm accounts.

| Package | Version | Used for | Licence |
|---|---|---|---|
| [Astro](https://astro.build/) (`astro`) | 7.4.14 | static site generator | MIT |
| [Starlight](https://starlight.astro.build/) (`@astrojs/starlight`) | 0.43.2 | documentation theme (brings [Pagefind](https://pagefind.app/) 1.6.0 for the search, MIT) | MIT |
| [`starlight-links-validator`](https://github.com/HiDeoo/starlight-links-validator) | 0.27.1 | build fails on broken internal links | MIT |
| [Space Grotesk](https://github.com/floriankarsten/space-grotesk) (`@fontsource-variable/space-grotesk`) | 5.3.0 | heading font, self-hosted | SIL OFL 1.1 |
| [IBM Plex Sans](https://github.com/IBM/plex) (`@fontsource-variable/ibm-plex-sans`) | 5.3.0 | body font, self-hosted | SIL OFL 1.1 |
| [Fira Code](https://github.com/tonsky/FiraCode) (`@fontsource-variable/fira-code`) | 5.3.0 | code font, self-hosted | SIL OFL 1.1 |
| [GoatCounter](https://github.com/arp242/goatcounter), only its counting script `count.js` | v5 (from release 2.7.0) | counting visits after a yes (#1897); no npm package, the unchanged file is `website/public/vendor/goatcounter-count.v5.js` | ISC, Copyright (c) Martin Tournoij: `website/public/licenses/goatcounter-ISC.txt` |
| [Simple Icons](https://simpleicons.org/), only the paths of four signs | 16.42.0 | the makers of AI models on the statistics page (#2511), in `website/src/lib/maker-signs.ts`; no npm package; the marks belong to their owners | CC0 1.0: `website/public/licenses/simple-icons-CC0.txt` |
| `@astrojs/check`, `typescript` | 0.9.12, 6.0.3 | type check (development only) | MIT, Apache-2.0 |

The licence texts of the fonts and of GoatCounter's script are in `website/public/licenses/` and published with the site. Google's
`gtag.js` is not part of this repository: after a yes the visitor's browser loads it from Google. The other packages in the
lock file are dependencies of these (MIT, ISC, BSD, Apache-2.0 and similar; the build tools `lightningcss` (MPL-2.0)
and `sharp`'s libvips binaries (LGPL-3.0-or-later) are used only during the build and are not published). Known
advisory: `npm audit` reports a moderate issue in `css-what` (used through Astro's SVG optimiser at build time only,
on the project's own files; no fixed version within Astro's range yet).

Game data (graphics, sounds, music, texts) of *Master of Orion II* is not part of this project and is never
distributed; the program uses the player's own copy.
