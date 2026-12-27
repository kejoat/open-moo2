# Tooling for reverse engineering

Same toolchain as the a4 project (`C:\Repository\game-a4networks\docs\tooling.md` has the full write-up, security
review and measured numbers). [`scripts/setup-re-tools.ps1`](../scripts/setup-re-tools.ps1) installs the JDK, Ghidra,
GhidraMCP and Python **inside the repo** in the git-ignored `local/` (idempotent, SHA-256 pinned, no admin rights, no
PATH/JAVA_HOME changes, nothing in AppData). The LX/LE loader and Gradle come from a second script,
[`original/tools/ghidra/build-lx-loader.ps1`](../original/tools/ghidra/build-lx-loader.ps1) (also into `local/`).
DOSBox Staging is the one tool installed outside the repo:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup-re-tools.ps1 -Verbose
```

Requires `uv` and Windows 10+ (`tar.exe`). Installed 2026-12-13 (issue #3).

| Tool | Version | Location |
|---|---|---|
| Eclipse Temurin JDK | 21.0.13.1+2 | `local/tools/jdk` |
| Ghidra | 12.1.4 | `local/tools/ghidra` (settings/cache in `local/ghidra/`) |
| GhidraMCP (plugin + MCP server) | 2.0 | `local/tools/ghidra/Ghidra/Extensions/GhidraMCP`, `local/tools/ghidramcp` (venv) |
| LX/LE loader (third party, approved) | ghidra-lx-loader 4bfa9ccb (built for 12.1.4) | `local/tools/ghidra/Ghidra/Extensions/LX` via `original/tools/ghidra/build-lx-loader.ps1` |
| Gradle (only to build the loader) | 8.14.3 | `local/tools/gradle-8.14.3` |
| Python | 3.13 | `local/tools/python` (headless GhidraMCP needs <= 3.13) |
| DOSBox Staging | system-wide | `%LOCALAPPDATA%\Programs\DOSBox Staging` (REST API for memory access) |

## Working with the original

- **Executable format** (*verified* 2026-12-13): `ORION2.EXE` is MZ + DOS/4G stub + bound LE (32-bit, Watcom). Ghidra
  12.1.4 has no LE/LX loader and opens the file as 16-bit MZ; the approved third-party LX loader (security-checked,
  built from a pinned source commit) loads it. Setup, loader bugs and workarounds, identification results:
  [`docs/re/ghidra.md`](re/ghidra.md). Own scripts: [`original/tools/ghidra/`](../original/tools/ghidra/).
- **Ghidra without a window:** `original/tools/ghidra/run.ps1` runs one of these scripts on the local project. A GhidraMCP
  server is installed, too; a `.mcp.json` for it is each developer's own file (git-ignored).
- **Parallel work:** a Ghidra project opens only once; parallel runs use a project folder of their own
  (`-ProjectDir`).
- **Clean room:** decompiler output, exports and Ghidra projects contain game code: `local/` only, never committed.
  Public: addresses, own names (`docs/re/labels.csv`), layouts, formulas in own words.
- **DOSBox without a window:** [`original/tools/headless/`](../original/tools/headless/README.md) runs DOSBox Staging
  for Linux in WSL on an invisible screen, muted, several at once (method: skill `dos-game-re`).

## Tests against the original (before every merge)

`py -3 -I original/tools/reference_suite.py --build-dir <build folder>` runs the C++ tests that compare the remake with
the original with all reference cases from `local/refs` and reports ran, passed, failed and skipped (a skip is listed
with its reason, an unexpected skip fails the run). Page: [`tools/reference-suite.md`](tools/reference-suite.md); how the
parity tests work: [`re/parity-testing.md`](re/parity-testing.md).

## Own tools for the original

| Tool | Purpose | Run |
|---|---|---|
| [`original/tools/ghidra/import.ps1`](../original/tools/ghidra/import.ps1) | builds the local Ghidra project `moo2_v131` (LX loader, fixup repair, analysis, function seeding); `run.ps1` runs helper GhidraScripts headless; `build-lx-loader.ps1` installs the loader | `powershell -File original\tools\ghidra\import.ps1` |
| [`original/tools/lbx.py`](../original/tools/lbx.py) | LBX archive reader/writer (Python 3 stdlib): `list`, `survey` (entry-type guess per file), `roundtrip` (parse, rewrite, byte-compare), `extract` (only into a git-ignored `local/` folder), `--verbose`. Video LBX (Smacker) are identified, not parsed. Format: [`docs/re/formats/lbx.md`](re/formats/lbx.md) | `py -3 -I original/tools/lbx.py roundtrip <dir>` |
| [`original/tools/lbxgfx.py`](../original/tools/lbxgfx.py) | reference decoder for the LBX pictures (RLE/raw frames, delta and key frames, palette parts, translucency), the palettes + cursors and the fonts of the font archives (#45): `info`, `png`, `palette`, `font` (PNG output only into a git-ignored `local/` folder), `survey` (decodes every graphics entry, exit 1 on any failure). Formats: [`lbx-images.md`](re/formats/lbx-images.md), [`lbx-palettes.md`](re/formats/lbx-palettes.md), [`lbx-fonts.md`](re/formats/lbx-fonts.md) | `py -3 -I original/tools/lbxgfx.py png <lbx> <entry> local/re/lbx-gfx --palette <FONTS.LBX>:<n>` |
| [`original/tools/colour_sight.py`](../original/tools/colour_sight.py) | pictures as colour-blind eyes see them and the distance between colours (#463, [`design/accessibility.md`](design/accessibility.md)): `picture`, `confused` (colours of a picture that only some eyes tell apart), `distance`, `search` (the colours of a list farthest from given ones); `--json`. Pictures of the game only into `local/` | `py -3 -I original/tools/colour_sight.py picture in.png local/tmp/out.png --eyes normal,deutan` |
| [`original/tools/turncmp/`](../original/tools/turncmp/README.md) | turn comparison harness (#36): headless original loads a save, pins the RNG state, ends one turn, saves before/after; `savecmp.py` = field-level + raw-range diff of two saves (JSON + text). Data-gated, owner's PC only | `py -3 -I original/tools/turncmp/turncmp.py run --save S.GAM --seed 0x1234 --run x --id 3` |
| [`original/tools/economy.py`](../original/tools/economy.py) | own model of the 1.31 colony and empire economy (#68, [`docs/re/economy.md`](re/economy.md)): recomputes the whole colony pass of a save and compares every byte of the colony and player tables with it; checked against the original by `oracle/check_economy.py`; also models the turn application and officer upkeep (#78). Data-gated (needs saves) | `py -3 -I original/tools/economy.py SAVE.GAM [-q] [--officers-from-save]`; turn pairs: `py -3 -I original/tools/economy_turn.py BEFORE.GAM AFTER.GAM [--turns N]` |
| [`original/tools/oracle/`](../original/tools/oracle/README.md) | routine oracle (#46): runs single routines of the 1.31 EXE in the Unicorn emulator (Watcom register convention) and compares them with our ports; first check `check_rnd.py` (`rnd` vs `moo2rng.py` and the C++ vectors). Needs the oracle venv (Unicorn 2.1.4 from PyPI, hash-pinned, installed with uv under `local/tools/oracle-venv`; GPL-2.0, local RE tool, never shipped) and the owner's EXE. Docs: [`docs/re/routine-oracle.md`](re/routine-oracle.md) | `local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_rnd.py` |
| [`original/tools/tests/test_lbx.py`](../original/tools/tests/test_lbx.py), [`test_lbxgfx.py`](../original/tools/tests/test_lbxgfx.py) | unit tests with synthetic archives/entries only (no game data); optional real-data round trip and full graphics decode via env `MOO2_LBX_DIR` | `py -3 -I -m unittest discover original/tools/tests` |

## Desktop shortcuts for playing (owner)

`powershell -ExecutionPolicy Bypass -File scripts\create-desktop-shortcuts.ps1` creates three desktop shortcuts that
run [`scripts/launch.ps1`](../scripts/launch.ps1) without a console window, and a fourth, "OpenMOO2 Decisions", that opens the
local page with the open questions ([`design/decisions-page.md`](design/decisions-page.md)):

| Shortcut | Starts |
|---|---|
| OpenMOO2 (Remake) | the newer `openmoo2.exe` of the builds `local/build/windows-release` and `local/build/windows-debug`, with the data of the installed original (`original/install/1.31-en`) |
| OpenMOO2 Classic | the same build with `--classic` |
| Master of Orion II (Original 1.31) | the exact English 1.31 install in DOSBox Staging (`original/tools/dosbox/play.ps1`) |

They never need updating: every click takes the newer of the two builds. Without a build a message box says so. All three show
the original game's icon, read in place from `ORION95.EXE` of the owner's own copy (never copied into the repo). `launch.ps1 -Mode <remake|classic|original> -DryRun` prints what
would start (no window).
