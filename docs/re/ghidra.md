# Ghidra setup for the DOS EXE (LE behind the DOS/4G stub)

Status 2026-12-13 (issue #3). Everything here is *static* analysis of the 1.31 `ORION2.EXE` (SHA-256 f9006a4e...e744f4,
2612010 B); by project rule that is **hypothesis** until seen in the running game, except where "verified (how)" says
otherwise (reproducible tool results).

## Reproduce

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup-re-tools.ps1 -Verbose        # JDK 21, Ghidra 12.1.4, GhidraMCP, Python
powershell -File original\tools\ghidra\build-lx-loader.ps1                           # third-party LX loader, built from pinned source
copy local\editions\v1.31-fr\ORION2.EXE local\tmp\ghidra\ORION2.EXE                  # work copy (never use original\install)
powershell -File original\tools\ghidra\import.ps1 -Verbose                           # import, fixup repair, analysis, seeding (~5 min)
powershell -File original\tools\ghidra\run.ps1 -Script Survey.java                   # any helper script, console output
```

- Ghidra settings and cache live in `local\ghidra\settings|cache` (set by `setup-re-tools.ps1` in `launch.properties`);
  the project is `local\ghidra\projects\moo2_v131` (game code: git-ignored, never commit).
- Ghidra headless needs **no display** (no GUI window opens). Python is not involved (Java GhidraScripts).
- Run the `.ps1` files from a git worktree with `$env:MOO2_REPO_ROOT='C:\Repository\game-moo2'` (the folder that holds `local\`).
- `build-lx-loader.ps1` also downloads Gradle 8.14.3 (SHA-256 pinned) into `local\tools\`; Gradle cache in `local\cache\gradle`.
- Helper scripts (own code, `original/tools/ghidra/`): `import.ps1`, `run.ps1` (`-ProjectDir` for a private project
  copy), `build-lx-loader.ps1`; GhidraScripts `ReapplyFixups`, `ClearNoReturn`, `SeedFunctions` (part of the import
  pipeline), `ApplyWatcomSymbols` (names from the appended Watcom debug information, see
  [`watcom-debug-info.md`](watcom-debug-info.md)) and the inspection helpers `Survey`, `Identify`, `Coverage`, `Gaps`,
  `Disasm`, `Bytes`, `Callers`, `RefsTo`, `DataAt`, `NoReturn`, `FixupCheck`, `ListLoaders`, `ListOptions`. Their output goes to the console / `local\tmp\ghidra\`; do not paste whole listings into the repo.

## The loader (third party, approved by the owner for issue #3)

| | |
|---|---|
| Name | **ghidra-lx-loader** ("LXFLoader", Ghidra extension "LX") by Mariusz Zaborski (oshogbo) |
| URL | https://github.com/oshogbo/ghidra-lx-loader |
| Version used | master commit `4bfa9ccbf0ab5789053265f77209053a1773f0f8` (2026-09-01, only CI bumps after release 1.7 of 2026-04-20) |
| Licence | Apache 2.0 (README and every Java file header; the repo has no LICENSE file) |
| Maintenance | active: releases 1.0 (2019) to 1.7 (2026-04-20, for Ghidra 12.0.4), CI builds against Ghidra 12.1.2 |
| Why not the release zip | it is built for Ghidra 12.0.4 and an extension must match the Ghidra version exactly; we build the pinned commit against 12.1.4 |
| Alternatives seen | `le_disasm`, `lxedit` (not Ghidra loaders); Ghidra 12.1.4 itself has no LE/LX loader (it imports the file as plain MZ, 16-bit real mode: wrong) |

**Security check (2026-12-13), verdict: no findings, safe to install.**

- Read all loader code (`LXLoader`, `LX`, `LXHeader`, `LXObjectTable`, `LXObjectPageTable`, `LXFixupPageTable`,
  `LXFixupRecordTable`; about 60 KB of Java): it only parses the input file through Ghidra's `BinaryReader`, creates
  memory blocks, labels and the entry point. No network, process, file-write, reflection, class-loading or
  `System.getenv/property` use (grep over `src/` finds only `System.arraycopy`). No native code, no jars in `lib/`.
- Build: `build.gradle` is the standard Ghidra extension template (applies `<ghidra>/support/buildExtension.gradle`);
  `data/` holds an unused, commented-out "skel" sleigh skeleton; `release/` (Docker), `tests/` and `.github/` are not
  part of the extension logic and are never run by us (the build zip contains them as inert files).
- No prompt-injection: README, docs and sources contain no instructions aimed at AI agents, and the repo has no
  CLAUDE.md, AGENTS.md or skill files. The `docs/` folder holds format specifications (PDF, text) only.
- Pinned download: source tarball `https://github.com/oshogbo/ghidra-lx-loader/archive/4bfa9ccb...tar.gz`, SHA-256
  `6ae42094a112e0df09e59777bb5209a47271e786e46f0e3f88152a3aa55245c5`; the unpacked tree was byte-identical to the
  audited checkout. Sources are built unmodified; all fixes are in own scripts.
- Residual risk: the loader runs inside Ghidra with the owner's user rights like every extension; we only open our own EXE with it.

### Using it

- Headless: `-loader LXLoader` (the **class** name; the display name "Linear eXecutable Module Format" is rejected
  by `-loader`). Without `-loader`, Ghidra picks the MZ loader and shows the 16-bit stub.
- Language chosen by the loader: `x86:LE:32:default`, compiler spec `gcc`. Wrong calling convention for Watcom
  (register based), so decompiler output is rough until own prototypes are set (open item).
- The extension folder **and** its jar must both be called `LX` (`Extensions\LX\lib\LX.jar`); a jar named `src.jar`
  loads fine as a class but Ghidra's class search never lists the loader (found 2026-12-13 with `ListLoaders.java`).
- The stub is handled: MZ (DOS/4G Rational stub) -> `BW` kernel -> `LE`, found at file offset **168676 = 0x292E4**
  (the task text said 0x29264; the README value 168676 decimal is right). The loader's data-page base is
  `0x26654` (start of the BW kernel part) `+ 0x6f000`; file offset of code address A = `0x95654 + (A - 0x10000)`.

### Loader bugs found, and our workarounds (all verified by reading the file's fixup stream with a separate parser)

1. **19% of the fixups are lost.** In `LXFixupRecordTable` the size field starts at 4 (which already counts the 2-byte
   source offset) and adds the source offset again, so every record counts 2 bytes too many and the page loop stops
   early: 41788 of 51363 records applied, 9575 lost, 5805 absolute data operands left raw (`[0x000219ec]` instead of
   `[0x001919ec]`). Workaround `ReapplyFixups.java` (pre-analysis script, own parser of the fixup tables, rewrites 9573
   sites; afterwards 3 of 12828 operands are below the data base, the 3 are probably real small constants).
   Worth an upstream bug report (not filed: no GitHub contact without the owner).
2. **Wrong non-returning functions.** With the fixups right, Ghidra's analysis flags 63 to 148 ordinary functions as
   non-returning (e.g. a 4-line function ending in RET) and stops disassembly after each call: 51% code coverage.
   Workaround: `ClearNoReturn.java` clears the flags and disassembles the call fall-throughs; with `SeedFunctions.java`
   (Watcom functions start with a `push ebx/ecx/edx/...` run and are often only reached indirectly) two rounds lift the
   coverage to 91%. The unrepaired import (raw fixups) covers 84% but misattributes data references.
3. The loader makes no relocation table and no imports (the file has none), so Ghidra shows no relocation entries.

## Identification results (1.31 `ORION2.EXE`)

| Fact | Result | Status |
|---|---|---|
| Format | MZ + DOS/4G stub, `BW` kernel, bound LE (386, 4096-byte pages, 365 pages, 51363 fixup records, none to imports) | verified (own parser, Ghidra load) |
| Objects | 1: code `cseg1` 0x10000-0x168694 (size 0x158695, r-x); 2: data `dseg2` 0x170000-0x1cdccf (size 0x5dcd0, rw-) | verified (Ghidra memory map = LE object table) |
| Entry point | 0x0010ff18 (EIP object 1 offset 0xfff18) = `JMP crt_start` | verified |
| Compiler/runtime | **Watcom C/C++32**: the entry code contains the string "WATCOM C/C++32 Run-time system. (c) Copyright by WATCOM International Corp. 1988-1995"; register calling convention (arguments EAX, EDX, EBX, ECX, result EAX: e.g. `fopen(name=EAX, mode=EDX)`); stack check `push <frame size>; call 0x13f1e0` in ~550 functions; startup with `int 21h/30h`, DOS/4G signature tests, `no87` environment scan | hypothesis (static; string and code idioms agree, so the confidence is high) |
| Extender | DOS/4G (stub), per README | verified earlier (stub text), startup checks both extender signatures (`DX`, `BC`) |
| Functions | 5402 in Ghidra after import + seeding (4237 with the plain loader result); 372k instructions; code object 91% covered | tool result; counts change with analysis settings, not a game fact |
| LBX names | 155 string constants with `.LBX` or `%s...lbx` in the data object; used by many functions | tool result |
| LBX loader | 0x126ceb with mode wrappers 0x126abd (0), 0x126afd (1), 0x126b42 (2, 460 call sites; the first two entries corrected with the debug info of #38); header buffer 0x1b3a6c, magic 0xFEAD checked at +2, error function 0x1273dc | hypothesis (static) |
| `main` | 0x10018, called only from the C start (0x13ef1c) | hypothesis |

Names and addresses: [`labels.csv`](labels.csv).

## Open items

- The appended Watcom debug information ([`watcom-debug-info.md`](watcom-debug-info.md)) shows two pipeline problems in
  the shared projects: about 4,000 calls keep a CALL_RETURN flow override (the stack-check call ends ~550 function
  bodies after the prologue; `ClearNoReturn.java` clears the flags, not the overrides), and `SeedFunctions.java` places
  ~730 false function starts behind the stack-check prologue. `ApplyWatcomSymbols.java ... merge` repairs both in a
  private copy; the import pipeline itself is not changed yet.

- Own prototypes / a Watcom-register calling convention for the decompiler (the `gcc` spec is wrong).
- 1.40b23 loads the same way (same LE offset and EIP; project `moo2_v140b23`, program `Orion2.exe`, see [`exe-diff-131-140b23.md`](exe-diff-131-140b23.md); `import.ps1`/`run.ps1` hard-code `ORION2.EXE`, pass `-Program Orion2.exe`). Still to check: 1.1, 1.30.
- Wire up GhidraMCP headless (`.mcp.json`, see `docs/tooling.md`) now that a project exists; parallel agents use text exports.
- Report the fixup-size bug upstream (owner decision).

## Findings for README / skills (do not edit them from this task; the main thread merges)

- `original/README.md`: LE header offset is 168676 (0x292E4); LE data pages start at file `0x95654` (code address A is at
  `0x95654 + A - 0x10000`); object 1 = code, object 2 = data, both fully fixed up from the fixup tables (51363 records, no imports).
  Compiler: Watcom C/C++32 (banner string in the entry code), register calling convention.
- Skill `moo2`: the code addresses in `labels.csv` (startup chain, LBX loader and its error codes), the LBX header
  layout as seen by the loader (count at +0, 0xFEAD at +2, offsets from +8), the 460-call-site LBX load wrapper.
- Skill `dos-game-re` (`references/ghidra.md`): (1) Ghidra 12.1.4 has no LE/LX loader; use the oshogbo LX extension,
  built from source for the exact Ghidra version, folder and jar named `LX`, `-loader LXLoader`. (2) Check any LE
  loader's fixup count against your own parse of the fixup stream (here 19% were lost). (3) Ghidra's non-returning
  discovery can wreck Watcom code (register convention, error helpers with hundreds of callers): compare coverage,
  clear the flags, seed functions from `push ebx; push ecx; push edx` prologues. (4) Git Bash cannot unpack a `.zip`
  with `tar`; use `%SystemRoot%\System32\tar.exe`. (5) A `.bat`-launched `analyzeHeadless` splits `-loader` names with spaces; use the class name.
