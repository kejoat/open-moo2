# 0003: Language and build tooling: C++20, CMake + vcpkg, a4 code copied

- Date: 2026-12-13
- Status: proposed (issue #12; research: [`../design/remake-planning.md`](../design/remake-planning.md) section 2)

## Context

The remake must reproduce the 1.31 rules bit-exactly, run on the player's own data, and is written mostly by AI
agents. The same owner finished the a4 remake (OpenA4, AGPL-3.0, 1.0 on 2026-12-09) with C++20 + SDL3 + CMake +
vcpkg and a mandatory safety net (a4 ADR 0001). About 25-30k of a4's ~158k source lines are game-independent
infrastructure (logging and crash handler, SDL3 platform layer, indexed-canvas presentation and shaders, CD-image
readers, importer, mod packages, deterministic Lua 5.5 sandbox) plus build, CI, packaging and website setup.

## Options considered

1. **C++20, CMake presets, vcpkg manifest (the a4 stack).** Reuse at once; proven safety net; best Lua binding;
   the language of comparable fidelity remakes (1oom is C, fheroes2, VCMI, OpenXcom, OpenTTD are C++).
2. **Rust.** Memory safety by the compiler, good tooling; no reuse; game libraries still churn; the Lua sandbox
   would be rebuilt.
3. **C# / .NET 10 LTS** (SDL3-CS or FNA, NativeAOT). Fast build/test loop, agents write it well; no reuse; garbage
   collector, larger runtime.
4. **Zig, Go, Kotlin/Java, Python.** Zig is pre-1.0 with breaking releases; Go has a weak game ecosystem and needs
   cgo; JVM and Python are heavy to ship. No reuse in any of them.

Sharing a4 code: (a) copy and adapt; (b) a shared library repository used by both games; (c) one repository for both.

## Proposed decision

- **C++20** (C++23 only where MSVC, GCC and Clang all support it), **CMake** with presets, **vcpkg** manifest with a
  pinned baseline. Compilers: MSVC (Windows), GCC and Clang (Linux), Clang (macOS CI).
- **The a4 safety net unchanged:** no owning raw pointers, fixed-width integers matching the original, wrap-around
  only through helpers, no floating point in simulation and format code (unless the original uses it, then
  reproduced exactly), warnings as errors, clang-tidy and clang-format, every test also under ASan + UBSan.
- **Reuse by copy (a):** the game-independent a4 modules are copied with a note of the a4 commit, renamed into this
  project's namespace and adapted freely. A shared library (b) is considered later only for modules that stay
  unchanged in both projects for some months. Third-party code inside copied modules keeps its notices.
- Python 3 (stdlib) stays the language of the RE tools in `original/tools/`.

## Reasons

- Reuse is the largest single saving; the a4 workflow (agents, sanitizer builds, CI batches) carries over unchanged.
- The comparison tests against the original are the real safety net for "plausible but wrong" code and work in any
  language, so the language choice is decided by reuse and fidelity control.
- Copying instead of sharing keeps a4 1.0 stable and avoids cross-repository coordination while MOO2's needs are
  still unknown.

## Consequences

- Milestone M0 starts by importing the a4 infrastructure; `THIRD_PARTY_NOTICES.md` is set up in the same step.
- Fixes found in copied modules are reported to the other project as an issue (manual back-port).
- If the owner prefers a fresh start, Rust is the recommended alternative; this ADR is then rewritten.

## Open questions for the owner

1. Accept C++20 with copied a4 code, or start fresh (Rust)?
2. Later shared core: wanted at all, or keep the two projects independent for good?
