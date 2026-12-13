# 0003: Language and build tooling: Rust

- Date: 2026-12-13
- Status: **accepted (owner, 2026-12-13): Rust**, "committed for now" (issue #12; research:
  [`../design/remake-planning.md`](../design/remake-planning.md) section 2 and the fact-checked comparison
  [`../design/language-comparison.md`](../design/language-comparison.md))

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
     kept language modes; best Lua binding (sol2 with a4's deterministic Lua 5.5); the language of the comparable
     fidelity remakes (OpenTTD, OpenXcom, fheroes2, VCMI; 1oom is C); integer promotions as in the original's C.
   - Cons: memory errors and undefined behaviour surface only at run time (signed overflow is undefined, MSVC has no
     documented `-fwrapv`), so the a4 safety net (sanitizers, clang-tidy, wrap helpers) is mandatory and costs CI time;
     build-tool churn (GCC 13 headers, GCC 16 default standard, CMake 4.0) and vcpkg's dependence on GitHub and
     upstream download addresses need pinning and vendoring.
2. **Rust (stable), Cargo, `sdl3-sys`, mlua.**
   - Pros: memory safety in all code outside two small FFI crates (saves and mods are untrusted input); every
     intentional wrap explicit, unintended overflow panics in checked builds; one file pins the compiler, `Cargo.lock`
     and `cargo vendor` give locked offline builds, all releases archived; agents scored at or above C++ in the two
     public multi-language benchmarks; the planned index-based state avoids the usual borrow-checker friction.
   - Cons: no a4 code reuse (scripts, CI layout and packaging carry over); one compiler implementation and only 11
     years of track record; small deliberate breakages happen (1.80 `time`, 1.100 never-type fallback); `sdl3` and
     other game crates are young; still needs a C compiler and CMake for SDL3 and Lua; Lua sandbox integration redone.
3. **C# / .NET 10 LTS** (SDL3-CS or FNA, NativeAOT). Fast build/test loop, agents write it well; no reuse; garbage
   collector, larger runtime. Not compared in depth (owner's question was C++ vs. Rust).
4. **Zig, Go, Kotlin/Java, Python.** Zig is pre-1.0 with breaking releases; Go has a weak game ecosystem and needs
   cgo; JVM and Python are heavy to ship. No reuse in any of them.

Priorities 1-3 come out even between C++ and Rust (both reach 30 years only with an archived toolchain, vendored
dependencies and a build image, comparison section 5; both can ship without player prerequisites; both are native
and fast enough); priority 4 and safety favour Rust; priority 5 favours C++.

Sharing a4 code (only relevant for option 1): (a) copy and adapt; (b) a shared library repository used by both
games; (c) one repository for both.

## Decision

**Option 2, Rust** (owner, 2026-12-13: "commit to Rust for now"), with these rules:

- Stable Rust only, exact version in `rust-toolchain.toml`, `edition` and `rust-version` declared; no nightly
  features.
- A Cargo workspace with one crate per layer of ADR 0005 (Cargo then enforces the layer rule); `unsafe` only in the
  `platform` (SDL3 through `sdl3-sys`) and `scripting` (mlua, Lua 5.5 built from a4's patched sources) crates, every
  other crate `#![forbid(unsafe_code)]`.
- Integer rules as in a4's safety net, in Rust form: fixed-width types matching the original, wraps only through
  `wrapping_*`/`Wrapping<T>`, overflow checks on in debug and parity builds, no floating point in simulation and
  format code, no iteration over hash maps in rules; `clippy` (warnings as errors) and `rustfmt` in CI.
- Dependencies vendored and a build kit archived with every release (comparison section 5).
- The risky points of comparison section 2 (SDL3 window with the 640x480 indexed canvas on Windows and Linux, Lua 5.5
  through mlua with the sandbox, RNG and LBX reader ported with overflow checks, a Windows build that runs on a clean
  Windows Sandbox, an AppImage on an old glibc base, a macOS CI build, an offline rebuild from vendored sources, build
  times and agent compile-fix rounds) are the **acceptance tests of milestone M0**. If one fails without a reasonable
  fix, the owner decides again (option 1 stays documented below).
- Python 3 (stdlib) stays the language of the RE tools in `original/tools/`.

**Not chosen, kept as the fallback (option 1):** C++20 (C++23 only where MSVC, GCC and Clang all support it),
CMake presets with a version range, vcpkg manifest with a pinned baseline and an asset cache, the a4 safety net
unchanged (no owning raw pointers, fixed-width types, wrap helpers, no floats in simulation and format code,
warnings as errors, clang-tidy and clang-format, every test also under ASan + UBSan), explicit `-std` flags for C
and C++, and a4's game-independent modules copied (a) with a note of the a4 commit, renamed and adapted freely.

## Reasons

- With the owner's weighting, reuse is no longer the deciding factor; the first three priorities do not separate the
  two languages once the 30-year build plan is in place.
- The remaining differences favour Rust: compile-time memory safety turns silent agent mistakes into compile errors
  or located panics, untrusted saves and mods are parsed in memory-safe code, and the pinning and vendoring tools are
  built in.
- The comparison tests against the original (ADR 0012) stay the real safety net for "plausible but wrong" code in
  either language.

## Consequences

- Milestone M0 starts with the acceptance tests above; a4 contributes method, CI layout, packaging scripts, headless
  DOSBox tooling and the patched Lua sources, not C++ modules. The owner's projects use two stacks (a4 C++, OpenMOO2
  Rust).
- The Rust toolchain is installed inside the project folder (`local/tools/`, `RUSTUP_HOME`/`CARGO_HOME` there), not
  system-wide; the self-hosted runner VMs get Rust (pinned version) through a small change of the a4 runner kit once
  the first Rust code is merged; until then CI uses GitHub-hosted runners, which have Rust preinstalled.
