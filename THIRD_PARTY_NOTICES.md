# Third-party notices

OpenMOO2 is licensed under AGPL-3.0-only ([LICENSE](LICENSE)). Code adapted from the owner's own OpenA4 project
(logging, crash handler, SHA-256, build scripts, scaling rules, the platform layer; a4 commit
`c990b4e16ef4a2e96c7fe3e3b459c06b145bbdee`) is the owner's own work under the same licence; it contains no game data.

Libraries (fetched with vcpkg, not part of this repository; versions pinned by the baseline in `vcpkg.json`;
before every release they are checked for new ones, [`docs/release.md`](docs/release.md)):

| Library | Used for | Licence |
|---|---|---|
| [SDL3](https://libsdl.org/) | window, events (platform layer only) | zlib |
| [spdlog](https://github.com/gabime/spdlog) (with [fmt](https://github.com/fmtlib/fmt)) | logging backend (core, private) | MIT |
| [cpptrace](https://github.com/jeremy-rifkin/cpptrace) | stack traces in crash reports (core, private) | MIT |
| [Wuffs](https://github.com/google/wuffs) 0.4.0-alpha.13 | the player's own pictures that are no PNG: JPEG, WebP, BMP, TGA, GIF (formats, private); the project's release file, unchanged, with a recipe of our own (`cmake/vcpkg-ports/openmoo2-wuffs`) | MIT (or Apache-2.0), Copyright 2023 The Wuffs Authors |
| [Catch2](https://github.com/catchorg/Catch2) | unit tests only | BSL-1.0 |

Release packages ship the licence text of every library that is part of the programs, as vcpkg recorded it for that
build (folder `licenses`, `<library>.txt`). The folder lists every library that was built for the package, on Linux also
some that the program only loads from the system when it runs.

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
| `@astrojs/check`, `typescript` | 0.9.12, 6.0.3 | type check (development only) | MIT, Apache-2.0 |

The font licence texts are in `website/public/licenses/` and published with the site. The other packages in the
lock file are dependencies of these (MIT, ISC, BSD, Apache-2.0 and similar; the build tools `lightningcss` (MPL-2.0)
and `sharp`'s libvips binaries (LGPL-3.0-or-later) are used only during the build and are not published). Known
advisory: `npm audit` reports a moderate issue in `css-what` (used through Astro's SVG optimiser at build time only,
on the project's own files; no fixed version within Astro's range yet).

Game data (graphics, sounds, music, texts) of *Master of Orion II* is not part of this project and is never
distributed; the program uses the player's own copy.
