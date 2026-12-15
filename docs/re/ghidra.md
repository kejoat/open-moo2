# Ghidra setup for the DOS EXE (LE behind the DOS/4G stub)

Status 2026-12-13 (issue #3). Everything here is *static* analysis of the 1.31 `ORION2.EXE` (SHA-256 f9006a4e...e744f4,
2612010 B); by project rule that is **hypothesis** until seen in the running game, except where "verified (how)" says
otherwise (reproducible tool results).

## Reproduce

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup-re-tools.ps1 -Verbose        # JDK 21, Ghidra 12.1.4, GhidraMCP, Python
powershell -File original\tools\ghidra\build-lx-loader.ps1                           # third-party LX loader, built from pinned source
copy local\editions\v1.31-fr\ORION2.EXE local\tmp\ghidra\ORION2.EXE                  # work copy (never use original\install)
powershell -File original\tools\ghidra\import.ps1 -Verbose                           # import, fixup repair, analysis, seeding (~3 min)
# optional, with the local Watcom symbol list / type export (git-ignored, see watcom-debug-info.md): better function starts + prototypes
powershell -File original\tools\ghidra\import.ps1 -Symbols local\re\watcom-symbols\1.31-fr.csv -Types local\re\watcom-symbols\1.31-fr-types.txt
powershell -File original\tools\ghidra\run.ps1 -Script Survey.java                   # any helper script, console output
```

- Ghidra settings and cache live in `local\ghidra\settings|cache` (set by `setup-re-tools.ps1` in `launch.properties`);
  the project is `local\ghidra\projects\moo2_v131` (game code: git-ignored, never commit).
- Ghidra headless needs **no display** (no GUI window opens). Python is not involved (Java GhidraScripts).
- Run the `.ps1` files from a git worktree with `$env:MOO2_REPO_ROOT='C:\Repository\game-moo2'` (the folder that holds `local\`).
- `build-lx-loader.ps1` also downloads Gradle 8.14.3 (SHA-256 pinned) into `local\tools\`; Gradle cache in `local\cache\gradle`.
- Helper scripts (own code, `original/tools/ghidra/`): `import.ps1`, `run.ps1` (`-ProjectDir` for a private project
  copy), `build-lx-loader.ps1`; GhidraScripts `ReapplyFixups`, `ClearNoReturn`, `SeedFunctions` (part of the import
  pipeline), `SwitchTables`, `FillFallThroughGaps`, `ApplyGameTypes`, `ApplyGameRoutines` (issue #47, own types and prototypes), `ApplyWatcomSymbols` (names from the appended Watcom debug information, see
  [`watcom-debug-info.md`](watcom-debug-info.md)) and the inspection helpers `Survey`, `Identify`, `Coverage`, `Gaps`,
  `Disasm`, `Bytes`, `Callers`, `CallArgs` (every call site of a function with the instructions before it, to read
  constant register arguments), `RefsTo`, `DataAt`, `FindDisp` (instructions whose text holds a displacement such as a record offset), `NoReturn`, `FixupCheck`, `ListLoaders`, `ListOptions`. Their output goes to the console / `local\tmp\ghidra\`; do not paste whole listings into the repo.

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
   It also sets **CALL_RETURN flow overrides** at about 3,800 calls (the call to the stack check in every checked
   function among them) while those flags are on, which cut the function body right after `call stack_check`; the
   analysis sets about 400 more after every later run. Workaround `ClearNoReturn.java`: clears the flags **and** the
   overrides (where the callee returns), disassembles the fall-throughs and refits the bodies; the pipeline runs it
   after every analysis run, with a last pass at the end (switching off the "Non-Returning Functions - Discovered"
   analyzer, which `DisableNoReturnDiscovery.java` does, did not stop the flags, so it is only a first line of defence).
   `SeedFunctions.java` seeds Watcom functions (a `push ebx/ecx/edx/...` run, often only reached indirectly); it does
   not seed right behind a stack-check prologue. The unrepaired import (raw fixups) covers 84% but misattributes data references.
2b. **False function starts behind the prologue.** Watcom functions begin `push size; call stack_check; push ebx/ecx/...`;
   Ghidra's function-start analysis (and the older seeding) made the tail of that prologue a second function, 2 to 15
   bytes behind the real entry (735 in 1.31). `RemoveSplitStarts.java` removes a function entry less than 32 bytes behind
   another entry that is reached by fall-through and has no call/jump/data reference, then refits the first body.
3. The loader makes no relocation table and no imports (the file has none), so Ghidra shows no relocation entries.

## Identification results (1.31 `ORION2.EXE`)

| Fact | Result | Status |
|---|---|---|
| Format | MZ + DOS/4G stub, `BW` kernel, bound LE (386, 4096-byte pages, 365 pages, 51363 fixup records, none to imports) | verified (own parser, Ghidra load) |
| Objects | 1: code `cseg1` 0x10000-0x168694 (size 0x158695, r-x); 2: data `dseg2` 0x170000-0x1cdccf (size 0x5dcd0, rw-) | verified (Ghidra memory map = LE object table) |
| Entry point | 0x0010ff18 (EIP object 1 offset 0xfff18) = `JMP crt_start` | verified |
| Compiler/runtime | **Watcom C/C++32**: the entry code contains the string "WATCOM C/C++32 Run-time system. (c) Copyright by WATCOM International Corp. 1988-1995"; register calling convention (arguments EAX, EDX, EBX, ECX, result EAX: e.g. `fopen(name=EAX, mode=EDX)`); stack check `push <frame size>; call 0x13f1e0` in ~550 functions; startup with `int 21h/30h`, DOS/4G signature tests, `no87` environment scan | hypothesis (static; string and code idioms agree, so the confidence is high) |
| Extender | DOS/4G (stub), per README | verified earlier (stub text), startup checks both extender signatures (`DX`, `BC`) |
| Functions | with the fixed pipeline (2026-12-13): 4,861 without the symbol list, 5,566 with it (`-Symbols`; 5,635 in 1.40b23); code object 91.1% covered (1,285,667 of 1,410,709 bytes) without, 93.3% (1,316,329) with the symbol list. The old pipeline gave 5,402 functions / 91% but cut and split bodies | tool result; counts change with analysis settings, not a game fact |
| LBX names | 155 string constants with `.LBX` or `%s...lbx` in the data object; used by many functions | tool result |
| LBX loader | 0x126ceb with mode wrappers 0x126abd (0), 0x126afd (1), 0x126b42 (2, 460 call sites; the first two entries corrected with the debug info of #38); header buffer 0x1b3a6c, magic 0xFEAD checked at +2, error function 0x1273dc | hypothesis (static) |
| `main` | 0x10018, called only from the C start (0x13ef1c) | hypothesis |

Names and addresses: [`labels.csv`](labels.csv).

## Import pipeline and its switches (issue #42)

`import.ps1` steps: import with the LX loader + `ReapplyFixups` + `DisableNoReturnDiscovery` (pre-scripts), then two
rounds of `ClearNoReturn` -> (`SeedFromSymbols`) -> `SeedFunctions` -> auto-analysis -> `RemoveSplitStarts` ->
`SwitchTables` -> `FillFallThroughGaps`, a last `ClearNoReturn` + `RemoveSplitStarts` + `SwitchTables` +
`FillFallThroughGaps` pass, then (`ApplyWatcomPrototypes`), our own `ApplyGameTypes` + `ApplyGameRoutines` and a coverage line.

| Switch | Meaning |
|---|---|
| `-Project`, `-Exe` | project name and EXE (1.40b23: `-Project moo2_v140b23 -Exe <copy of Orion2.exe>`; the program name is the file name, use `run.ps1 -Program Orion2.exe`) |
| `-ProjectDir`, `-LogDir` | project and log folder (default `local\ghidra\projects`, `local\tmp\ghidra`); use own folders so parallel runs do not collide (two `analyzeHeadless` runs on one project fail) |
| `-Symbols <csv>` | local symbol CSV of `watcomdbg.py --csv`: seeds function starts at its code symbols. **Names are not stored.** Without it the pipeline works as before |
| `-Names` | with `-Symbols`: also name the functions (private local projects only; original names stay out of public files, #43) |
| `-Types <txt>` | local export of `py -3 -I original/tools/watcomtypes.py <EXE> <txt>`: struct types (category `/Watcom`) and register prototypes (parameters EAX, EDX, EBX, ECX or their 16/8-bit parts, return in EAX/AX/AL; parameters named p1..pn) for the routines of the debug info whose parameters all sit in single registers |
| `-DataShift`, `-NoGameTypes` | `-DataShift 0x8000` for 1.40b23 (data addresses = 1.31 + 0x8000) in `ApplyGameTypes`; `-NoGameTypes` skips our own types and routine prototypes (below) |
| `-KeepNoReturnDiscovery` | leave Ghidra's non-return analyzer on (old behaviour, for comparison) |

`WatcomCheck.java <csv>` prints how many function bodies match the debug sizes (counts only).

Results on the rebuilt shared projects (1.31 `moo2_v131`, 1.40b23 `moo2_v140b23`; old ones kept in
`local\ghidra\projects-old-20261213\`):

| | old pipeline | fixed, no symbol list | fixed, `-Symbols` |
|---|---|---|---|
| Functions (1.31) | 5,402 | 4,861 | 5,566 (1.40b23: 5,635) |
| Code symbols with a function at the entry (of 5,639) | 4,570 | 4,608 | 5,507 |
| Routines with debug size (816): function present | - | 620 | 810 |
| of those: body within 10% of the debug size | 33 | 541 | 730 (698 exact) |
| Code object covered by instructions | 91% | 91.1% | 93.3% |

Issue #47 (2026-12-13) examined the 86 routines still off and fixed two causes in the pipeline (both *tool results*):

- **Switch tables.** Watcom compiles `switch` to `jmp dword ptr cs:[reg*4 + table]` (dense: after `cmp reg, N`; sparse:
  `mov ecx, N`, `repne scasw` over a value table, then the jump table) with the table of code addresses inside the
  function. Ghidra leaves the jump without targets, so every case block behind the first jump stayed undisassembled.
  `SwitchTables.java` reads each table (1,344 in 1.31, 9,906 case targets), makes it a pointer array and adds the jump
  references.
- **Instructions refused by junk.** A data word that looks like a code address made Ghidra disassemble junk in the middle
  of a real instruction ("conflicting instruction" error bookmark) or leave bogus defined data (address tables) on code;
  the real instruction was then refused and its function body ended there (about 2,400 fall-throughs and jump targets, 489
  of the 66-prefix form `mov ax,[addr]` / `mov word [addr],imm`). `FillFallThroughGaps.java` clears the junk (only where it
  belongs to no function) and disassembles the target, repeating until stable; it then refits all bodies.
- The last 5 of the 810 are explained: the debug size counts the inline jump and value tables, which are data in Ghidra.

| 1.31, `-Symbols` | before #47 | after #47 |
|---|---|---|
| body within 10% of the debug size (of 810 with a function) | 730 (698 exact) | **805** (772 exact) |
| code object covered by instructions | 93.3% (1,316,329 B) | **97.5%** (1,375,479 B) |

With `-Types` 73 named struct types (131 struct records, the rest duplicates or anonymous) and 633 routine prototypes are
applied (Watcom debug information). On top of that, **own types and prototypes for the game modules** (no debug types
there) are applied from two small files we own in `original/tools/ghidra/`:

- `game-types.json`: struct layouts `colony_rec` (0x169), `planet_rec` (0x11), `star_rec` (0x71), `player_rec` (0xEA9) and
  `ship_rec` (0x81) in category `/OpenMOO2`, and the five pointer globals (`colonies_ptr`, `planets_ptr`, `stars_ptr`,
  `players_ptr`, `ships_ptr`) typed `<struct> *`. It is **generated** from the verified save layout, so there is one source
  of truth: `py -3 -I original/tools/ghidra/gen_game_types.py` (field definitions of `original/tools/turncmp/savecmp.py`,
  addresses from [`labels.csv`](labels.csv); `--check` fails when the committed file is stale, covered by a unit test).
  The tables themselves are allocated at run time, so the pointer globals are the only static place for the types; the
  decompiler then shows `planets_ptr[i].size` and `colonies_ptr[i].planet`. Unnamed fields stay undefined bytes (the layout
  only names verified fields), so extending the save layout extends the types after a regeneration.
- `game-routines.json`: own names and register prototypes (Watcom order EAX, EDX, EBX, ECX, result EAX) of the 30 most
  called game routines whose register use is clear (all in [`labels.csv`](labels.csv), each with a hypothesis note).
  `TopCalled.java` ranks routines without prototype by call-site count and derives the parameter registers (read before
  written on some path) and whether the result is used; the names come from reading the decompiled code, not from the
  game's symbols.

Rebuild and apply: `import.ps1 ... -Types ...` applies everything (own types and routines unless `-NoGameTypes`); on an
existing project run `ApplyGameTypes.java <json> [0x8000]` and `ApplyGameRoutines.java <json>` with `run.ps1`. The shared
1.40b23 project got the same steps afterwards (`SwitchTables`, `FillFallThroughGaps` twice, `ApplyWatcomPrototypes` with
the 1.31 export, which fits because the debug information is identical, `ApplyGameTypes` with `0x8000`,
`ApplyGameRoutines`): body within 10% 730 -> **802** of 810 (771 exact), 633 prototypes, 5 types, 30 routines; the 8 that
differ from 1.31 are the patched hook ranges of 1.40b23.

## Open items

- The appended Watcom debug information ([`watcom-debug-info.md`](watcom-debug-info.md)) shows two pipeline problems in
  the shared projects: about 4,000 calls keep a CALL_RETURN flow override (the stack-check call ends ~550 function
  bodies after the prologue; `ClearNoReturn.java` clears the flags, not the overrides), and `SeedFunctions.java` places
  ~730 false function starts behind the stack-check prologue. `ApplyWatcomSymbols.java ... merge` repairs both in a
  private copy; the import pipeline itself is not changed yet.

- Prototypes: the support library's register routines get custom storage (`-Types`); only the 30 most called game routines have own prototypes so far (`game-routines.json`: extend the list with `TopCalled.java`), and the decompiler still uses the `gcc` compiler spec. The `ship_rec` layout names the owner at +0x5D; the code reads +0x63 (`save.md`: "also +0x63"), so decompiled ship code shows `field_0x63`.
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
