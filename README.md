# OpenMOO2

<p align="center">
<a href="https://github.com/sponsors/kejoat"><img src="https://img.shields.io/badge/Sponsor-GitHub-EA4AAA?logo=githubsponsors&logoColor=white" alt="Sponsor on GitHub"></a>
<a href="https://ko-fi.com/kejoat"><img src="https://img.shields.io/badge/Support%20on-Ko--fi-FF5E5B?logo=ko-fi&logoColor=white" alt="Support on Ko-fi"></a>
<a href="https://paypal.me/kejoat"><img src="https://img.shields.io/badge/Donate-PayPal-00457C?logo=paypal&logoColor=white" alt="Donate via PayPal"></a>
</p>
<p align="center"><sub>Donations (GitHub Sponsors, Ko-fi, PayPal) are voluntary and support development. The project stays free.</sub></p>

Reverse engineering of **Master of Orion II: Battle at Antares** (Simtex/MicroProse, 1996), the DOS space strategy
game, and later an open-source remake that runs on current systems.

Goals:

1. A complete, documented understanding of the original: file formats, game rules and formulas, code.
2. A faithful remake that plays like the official 1.31 release, with the fixes of the community patches available as
   options.

**This repository contains no game data.** The game is still sold. To use the tools or a future remake you need
your own copy; its data is read from your installation at run time. The import is planned to support the English
and German retail CDs, the current GOG and Steam versions and installs updated with the community 1.50 patch
([ADR 0001](docs/decisions/0001-reference-edition-and-import-sources.md)). Documentation here describes formats and
rules in our own words: no extracted assets, texts or code listings.

## Status

Reverse-engineering phase with the remake's skeleton in place (milestone M0: build system, layers, logging and crash
handling, window with an indexed canvas, CI). The planning research and decisions are in
[`docs/design/remake-planning.md`](docs/design/remake-planning.md) and [`docs/decisions/`](docs/decisions/).

| Where | What |
|---|---|
| [`original/README.md`](original/README.md) | what is known about the original: editions and hashes, executable layout, formats, rules |
| [`docs/decisions/`](docs/decisions/) | decisions (ADRs) |
| [`docs/design/`](docs/design/) | remake planning and design proposals (nothing decided until an ADR is accepted) |
| [`docs/re/`](docs/re/) | reverse-engineering notes and specs (`formats/`: file format specs, start with [`lbx.md`](docs/re/formats/lbx.md)) |
| [`docs/tooling.md`](docs/tooling.md) | tools used for the reverse engineering |

## Building

C++20 with CMake presets and vcpkg; one command per platform (details, prerequisites and presets in
[`docs/building.md`](docs/building.md)):

```powershell
.\build.ps1            # Windows (MSVC): configure, build, test
```

```sh
./build.sh             # Linux / WSL (GCC): configure, build, test
```

`openmoo2 --load SAVE1.GAM` shows the galaxy map of your own 1.31 save, read-only (the first game screen; it needs the
data imported from your own copy with `openmoo2-tool import run`, or `--data <folder>`); `--classic` shows it at
exactly 640x480, the default Modern mode scales it to the window. Without `--load` the program shows a test picture.
`openmoo2-tool --help` lists the fan and modding tool ([`docs/tools/README.md`](docs/tools/README.md)).

Open work is tracked in [GitHub issues](https://github.com/kejoat/open-moo2/issues).

## License

[AGPL-3.0-only](LICENSE) for this project's own code and documentation. A commercial license under other terms
is available on request, see [COMMERCIAL.md](COMMERCIAL.md). Contributions: [CONTRIBUTING.md](CONTRIBUTING.md).

*Master of Orion* is a trademark of its respective owner. This project is not affiliated with or endorsed by the
rights holders.
