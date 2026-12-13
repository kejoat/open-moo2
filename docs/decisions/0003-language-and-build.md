# 0003: Language and build tooling: C++20 with the a4 stack

- Date: 2026-12-13
- Status: **accepted (owner, 2026-12-13): C++20**, "for now" (issue #12; research:
  [`../design/remake-planning.md`](../design/remake-planning.md) section 2 and the fact-checked comparison
  [`../design/language-comparison.md`](../design/language-comparison.md)). Supersedes the same-day acceptance of Rust.

## Context

The remake must reproduce the 1.31 rules bit-exactly, run on the player's own data, and is written mostly by AI
agents. The same owner finished the a4 remake (OpenA4, AGPL-3.0, 1.0 on 2026-12-09) with C++20 + SDL3 + CMake +
vcpkg and a mandatory safety net (a4 ADR 0001). About 25-30k of a4's ~158k source lines are game-independent
infrastructure (logging and crash handler, SDL3 platform layer, indexed-canvas presentation and shaders, CD-image
readers, importer, mod packages, deterministic Lua 5.5 sandbox) plus build, CI, packaging and website setup.

The owner's priorities for this decision (2026-12-13), in order: (1) longevity: it must build and run in 10, 20, 30
years; (2) no prerequisites for players, and a simple build machine; (3) speed of the program and of compiling;
(4) how well AI agents implement, debug and maintain a large code base in it; (5) reuse of a4 code, only a small
bonus.

## Options considered

Pros and cons with sources: [`language-comparison.md`](../design/language-comparison.md) (summary table in section 1).

1. **C++20, CMake presets, vcpkg manifest (the a4 stack).**
   - Pros: a4 code, CI and packaging reusable at once; ISO standard with three independent compilers and decades of
     kept language modes; best Lua binding (sol2 with a4's deterministic Lua 5.5); the language of the long-lived
     fidelity remakes (OpenTTD, OpenXcom/OXCE, fheroes2, VCMI, DevilutionX, OpenMW; 1oom is C); integer promotions as
     in the original's C.
   - Cons: memory errors and undefined behaviour surface only at run time (signed overflow is undefined, MSVC has no
     documented `-fwrapv`), so the a4 safety net (sanitizers, clang-tidy, wrap helpers) is mandatory and costs CI time;
     build-tool churn (GCC 13 headers, GCC 16 default standard, CMake 4.0) and vcpkg's dependence on GitHub and
     upstream download addresses need pinning and vendoring.
2. **Rust (stable), Cargo, `sdl3-sys`, mlua.**
   - Pros: memory safety outside two small FFI crates; explicit wrapping arithmetic; built-in pinning and vendoring;
     agents scored at or above C++ in the two public multi-language benchmarks.
   - Cons: no a4 code reuse; one compiler implementation and 11 years of track record; small deliberate breakages
     happen; the game crates are young (`sdl3` still warns "expect some bugs"); **no mature, long-lived remake of a
     classic game exists in Rust** (only experimental ones: a Deus Ex reimplementation on Bevy, Wolfenstein 3D,
     Another World; Veloren is an original game and pins a nightly compiler).
3. **C# / .NET 10 LTS**, 4. **Zig, Go, Kotlin/Java, Python**: not compared in depth (see the comparison).

## Decision

**Option 1, C++20 with the a4 stack** (owner, 2026-12-13, "switch to C++ for now", after reading about Rust game
development and seeing that the proven classic-game remakes are written in C++). Rules:

- C++20 (C++23 only where MSVC, GCC and Clang all support it); explicit `-std` flags for C and C++; CMake presets
  with a version range; vcpkg manifest with a pinned baseline and an asset cache.
- **The a4 safety net unchanged:** no owning raw pointers, fixed-width integer types matching the original, wraps only
  through explicit helpers (signed overflow is undefined behaviour), no floating point in simulation and format code,
  warnings as errors, clang-tidy and clang-format, every test also under ASan + UBSan, fuzzing of the parsers for
  untrusted input (saves, mods, the player's data files).
- a4's game-independent modules are **copied and adapted** (option (a) of the a4-sharing question: a note of the a4
  commit, renamed and adapted freely; no shared library for now). `THIRD_PARTY_NOTICES.md` is set up in the same step;
  fixes found in copied modules are reported to the other project as an issue (manual back-port).
- **The 30-year build plan** of the comparison (section 5) applies: pinned compilers and CMake, all dependency
  sources vendored or kept in the vcpkg asset cache, a build kit (container/VM image) archived with every release, an
  offline rebuild drill.
- Python 3 (stdlib) stays the language of the RE tools in `original/tools/`.

## Reasons

- Proven track record for exactly this kind of project: every long-lived open-source remake of a classic game is
  C++ (or C); the Rust game ecosystem has no comparable finished remake yet.
- a4's infrastructure, CI layout, runner image (C++ toolchain, sccache) and packaging work today and carry over.
- The comparison found the first three priorities even between the languages once the 30-year build plan is in place;
  the safety disadvantage of C++ is handled by the a4 safety net, which a4 already proved in practice.

## Consequences

- Milestone M0 starts by importing the a4 infrastructure (build, CI, platform layer, logging/crash, Lua sandbox).
- The self-hosted runners need no change for C++ (the shared image already has the a4 toolchain).
- Open for the owner: whether to move the copied modules into a shared core library with a4 later (not now).
- A switch to Rust later would mean rewriting; the comparison document stays as the record of the trade-offs.
