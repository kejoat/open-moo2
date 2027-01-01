# OpenMOO2

<p align="center"><img src="docs/screenshots/readme-galaxy-map.webp" alt="Galaxy map in a wide window: stars with the names of colonies in the colours of their empires, fleets with their routes, two nebulae and the panel with money, food and research" width="100%"></p>
<p align="center">
<img src="docs/screenshots/readme-space-battle.webp" alt="Space battle in a red nebula: orange ships at the left fire a beam and torpedoes at blue ships at the right, below them the panel with weapons and buttons" width="32%">
<img src="docs/screenshots/readme-colony.webp" alt="Colony late in a game: a city at a lake in evening light, above it the output and the colonists at work" width="32%">
<img src="docs/screenshots/readme-council.webp" alt="Galactic council: the two candidates in the hall and the question whom you vote for" width="32%">
</p>
<p align="center"><sub>Screenshots: Master of Orion II: Battle at Antares (c) 1996 Simtex / MicroProse (English 1.31 data, running in OpenMOO2)</sub></p>

<p align="center">
<a href="https://github.com/sponsors/kejoat"><img src="https://img.shields.io/badge/Sponsor-GitHub-EA4AAA?logo=githubsponsors&logoColor=white" alt="Sponsor on GitHub"></a>
<a href="https://ko-fi.com/kejoat"><img src="https://img.shields.io/badge/Support%20on-Ko--fi-FF5E5B?logo=ko-fi&logoColor=white" alt="Support on Ko-fi"></a>
<a href="https://paypal.me/kejoat"><img src="https://img.shields.io/badge/Donate-PayPal-00457C?logo=paypal&logoColor=white" alt="Donate via PayPal"></a>
</p>
<p align="center"><sub>Donations (GitHub Sponsors, Ko-fi, PayPal) are voluntary and support development. The project stays free.</sub></p>

<h3 align="center"><sub>Project website: status, guides and documentation (English and German)</sub><br>
<a href="https://kejoat.github.io/open-moo2/">kejoat.github.io/open-moo2</a></h3>

**OpenMOO2** (`kejoat/open-moo2`) is an open-source C++20/SDL3 remake of **Master of Orion II: Battle at Antares**
(Simtex/MicroProse, 1996) together with a public reverse-engineering study of the original DOS game. It is an
independent project — not related to earlier projects that used similar names — written as new code from our own
documents about how the original behaves. It contains no code and no game data of the original, of the 1.50 patch or of
another remake. **There is no release yet**: full games can be played by building from source while version 1.0 is in
development.

## How OpenMOO2 differs from 1.50 and Orion2 Redone

| | OpenMOO2 (`kejoat/open-moo2`) | Fan patch 1.50 ([moo2mod.com](https://moo2mod.com/)) | Orion2 Redone (`orion2re`) |
| --- | --- | --- | --- |
| **What it is** | New program written from our own reverse-engineering notes; no code from the original, 1.50 or another remake | Fan patch for the original DOS game with fixes, config options and Lua scripting | Restoration of the original game's engine for current systems |
| **Release** | No release yet (build from source; 1.0 in development) | Released | Released (2.0.x) |
| **Play like 1.31 vs. changes** | Two modes: *Classic* keeps official 1.31 with every bug fix opt-in; *Remake* (default) adds switchable fixes, rule changes and comforts | 1.50 fixes, rule and balance changes on top of the original | Based on 1.31 with many repairs always on, plus 1.50 changes, settings and mods |
| **Picture** | *Remake* fills wide and tall windows with more map, larger battles and longer lists; *Classic* stays 640x480 | Original 640x480 picture | Original picture, enlarged with a choice of filters |
| **Multiplayer** | Hotseat at one computer, or up to eight computers in a network | Original DOS network and hotseat | Network and hotseat |
| **Extras** | Interactive tutorial, custom campaigns with a built-in guide, mods for numbers of the rules, own names, music and sounds, and accessibility options (colour-blindness, larger boxes, calm display) | Rule and balance mods, Lua scripts | Mods and scripts of its own |
| **Systems & import** | Windows and Linux; auto-finds installed copies or reads folders, discs and disc images (versions 1.1 to 1.31, GOG, Steam, 1.50-patched installs) | Runs wherever DOSBox runs, on a 1.31 install | Windows and macOS (Linux built from source); version 1.31 from GOG, Steam or an updated disc |

Full side-by-side comparison and verified fault list: [OpenMOO2 and orion2re](https://kejoat.github.io/open-moo2/about/orion2re/).

Goals:

1. A complete, documented understanding of the original: file formats, game rules and formulas, code.
2. A faithful remake that plays like the official 1.31 release, with the fixes of the community patches available as
   options.

**This repository contains no game data.** The game is still sold. To use the tools or the remake you need
your own copy; its data is read from your installation at run time. The import supports the English
and German retail CDs, the current GOG and Steam versions and installs updated with the community 1.50 patch
([ADR 0001](docs/decisions/0001-reference-edition-and-import-sources.md)). Documentation here describes formats and
rules in our own words: no extracted assets, texts or code listings.

## Status

In development: whole games can be played with a program you build yourself, but it is not finished and **there is no
download yet**.

- **What works:** a new game or an original save, from the first colony to the end of the game: colonies, research, ship
  design, diplomacy, spies, leaders and events, space battles by hand or computed, ground battles, the galactic council,
  music, sound and films. Several people can take turns at one computer.
- **Two modes:** *Classic* plays like the official 1.31, with a menu of optional bug fixes. *Remake*, the default, fills
  wide and high windows and adds a tutorial, games with up to 13 empires, galaxies shaped for wide screens and many
  comforts that can be switched on and off.
- **First start:** an import screen (English and German) finds an installed copy by itself, or takes a folder, a disc
  image or the disc.
- **Still open for 1.0:** many known faults are being repaired, and the battles by hand still need an independent test.
  Network play does not exist yet. The Windows setup and the Linux AppImage are not published
  ([`docs/installation.md`](docs/installation.md)); macOS has not been tried.

What is in the works, planned and finished lately: [Remake status](https://kejoat.github.io/open-moo2/remake/status/).
Planning and decisions: [`docs/design/remake-planning.md`](docs/design/remake-planning.md) and
[`docs/decisions/`](docs/decisions/).

| Where | What |
|---|---|
| [`original/README.md`](original/README.md) | what is known about the original: editions and hashes, executable layout, formats, rules |
| [`docs/decisions/`](docs/decisions/) | decisions (ADRs) |
| [`docs/design/`](docs/design/) | design of the remake: what is built, plans and proposals (each page says which) |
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

`openmoo2` starts the game (Remake); `openmoo2 --classic` starts Classic, the original's 640x480 picture. The first
start imports your own copy of the game through the import screen ([`docs/installation.md`](docs/installation.md));
`openmoo2 --load SAVE1.GAM` opens your own 1.31 save and plays on from it, `--data <folder>` names the imported
data. The same import runs without a window as `openmoo2-tool import run`.
Settings: `openmoo2.ini` next to the program ([`docs/configuration.md`](docs/configuration.md)); logs for a bug report:
[`docs/logging.md`](docs/logging.md).
`openmoo2-tool --help` lists the fan and modding tool ([`docs/tools/README.md`](docs/tools/README.md)).

Open work is tracked in [GitHub issues](https://github.com/kejoat/open-moo2/issues).

## Thanks

To **Lord Brazen** for the fan patch 1.40 and to the **[MOO2 1.50 Project](https://moo2mod.com/)** for the fan patches 1.50 and 1.51. For
many years they have kept the game alive, and their public change lists pointed us to many faults of the original.
We check every one of them in the original ourselves and write our own repair; no code and no text of the patches
is used here. They have no part in OpenMOO2 and do not answer for it.

## Licence

[AGPL-3.0-only](LICENSE) for this project's own code and documentation. A commercial licence under other terms
is available on request, see [COMMERCIAL.md](COMMERCIAL.md). Contributions: [CONTRIBUTING.md](CONTRIBUTING.md).

*Master of Orion* is a trademark of its respective owner. This project is not affiliated with or endorsed by the
rights holders.
