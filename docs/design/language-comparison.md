# C++ or Rust for the remake: a fact-checked comparison (issue #12, ADR 0003)

Status: **input for the owner's decision on [ADR 0003](../decisions/0003-language-and-build.md)**, 2026-12-13. The owner
has decided since: ADR 0003 is accepted (C++20). Facts were checked against current sources on 2026-12-13; the numbers
in square brackets point to the source list in section 8.

How facts are marked:

- **[confirmed]**: read in a primary source (official documentation, release notes, RFCs, standards papers, the
  project's own files) or measured in a4.
- **[uncertain]**: secondary coverage only, sources disagree, small samples, or our own estimate.

The owner's priorities, in this order: (1) longevity: it must still build and run in 10, 20, 30 years; (2) no
prerequisites for players, and a simple build machine; (3) speed of the program and of compiling; (4) how well AI
coding agents implement, debug and maintain a large code base in it; (5) reuse of a4's C++20/SDL3 code, only a small
bonus.

## 1. Summary

| # | Priority | C++20 + CMake + vcpkg | Rust + Cargo | Verdict |
|---|---|---|---|---|
| 1 | **Longevity** | ISO standard since 1998, three independent compilers; old language modes stay available for decades (GCC 16 still accepts C++98) [C1]. Weak spots: the tools around the language change (GCC 13 stopped including `<cstdint>` implicitly, CMake 4.0 refuses projects that declare a minimum below 3.5), and vcpkg needs GitHub plus every library's original download address [C2, C4, C5, C6]. | Editions keep old code compiling; one file pins the exact compiler; `Cargo.lock` and `cargo vendor` give offline builds out of the box; every stable release stays downloadable [R1, R7, R8, R9]. Weak spots: only one complete compiler; small deliberate breakages are allowed and happen (1.80 broke old `time` crates in 2024, 1.100 changed a type rule in all old editions in Nov 2026); only 11 years of track record [R2, R3, R4, R13]. | **Even.** Different weak spots, same cure: both reach 30 years only with the build plan in section 5. |
| 2 | **No player prerequisites; build machine** | Windows default (`/MD`) needs the VC++ runtime DLLs, like Rust; `/MT` or app-local DLLs remove the need (a4 ships them app-local). The Universal CRT is part of Windows 10/11. Linux: glibc floor = the build system's glibc [C7, C8]. Build machine: VS Build Tools (free for open source) or llvm-mingw, CMake, Ninja, git, vcpkg [C10]. | Same Windows default: the MSVC target links `vcruntime140.dll` dynamically unless `+crt-static` is set [R20]. Linux: Rust's std is linked in; Rust's own floor is glibc 2.17, the real floor is the build system's glibc [R5, R23]. Build machine: rustup plus the same VS Build Tools (or llvm-mingw), plus CMake and a C compiler, because SDL3 and Lua are C [R21, E1]. | **Even.** Both can ship one folder with nothing to install. Rust needs one installer less on the build machine, not zero. |
| 3 | **Speed** of the program and of compiling | Native code. a4 measured: clean build of ~158k lines 3-4 min, one changed `.cpp` 12 s, a changed core header 92 s (8 jobs) [a4]. | Native code from the same LLVM backend as Clang [uncertain: general knowledge]. Slow incremental rebuilds are the top complaint in Rust's own 2025 survey (55 % wait over 10 s) [R18]. | **Even.** A turn-based 640x480 game uses a tiny fraction of a current CPU in either language; build loops are similar in kind. |
| 4 | **AI agents** implement, debug, maintain | Agents write C++ well, but memory errors and undefined behaviour show up only at run time, if a test hits them; a4's safety net (warnings as errors, clang-tidy, ASan + UBSan builds) is needed, and its sanitizer jobs take 2-4 times as long as normal ones [a4]. | In safe code the compiler rejects memory, lifetime and data-race errors before any test runs; test runner, formatter and linter are built in. Two public multi-language agent benchmarks put Rust at or above C++ (58 % vs 29 %; 15.9 % vs 14.7 %) [A1, A2]. Friction: the borrow checker fights pointer-heavy designs; the planned index-based state (ADR 0005) is the pattern that avoids it [E8]. | **Rust, moderate edge.** The evidence points the same way but is thin (section 4.4). |
| 5 | **Reuse of a4** (small bonus) | About 25-30k lines plus CMake presets, vcpkg ports, CI and packaging usable at once. | Code must be ported (agents can do it); CI layout, merge scripts, Inno Setup and AppImage scripts, headless DOSBox tooling are language-neutral; a4's patched Lua sources are C and can probably be linked (hypothesis). | **C++**, as the small bonus the owner expects. |
| + | Bit-exact 1996 Watcom C integer rules | The integer promotion rules are those of the original's C; but signed overflow is undefined behaviour, so every wrap needs a helper; MSVC has no documented `-fwrapv` [C11, C12]. | Every wrap is explicit (`wrapping_*`, `Wrapping<T>`); an unintended overflow panics in checked builds instead of drifting silently; no implicit widening, so the port must widen where C did [R19]. | **Even**, different risks (section 4.6). |
| + | Safety with untrusted saves and mods | Parser bugs can corrupt memory; sanitizers and fuzzing find many of them. | Parsers in safe Rust cannot corrupt memory; a bad file ends in an error or a panic. The Lua VM is C code in both. | **Rust** (section 4.7). |

**Recommendation: Rust**, by a moderate margin, with the conditions in section 2. The three highest priorities come
out even once the 30-year build plan is in place; the fourth (agents) and the safety row favour Rust; the a4 bonus
favours C++ but was meant to be small. C++20 remains a sound choice; nothing found here makes it unfit.

Facts that contradict common assumptions:

- **Rust programs are not automatically free of runtime DLLs on Windows**: the default MSVC target needs
  `vcruntime140.dll`, exactly like C++ with `/MD` [R20].
- **Rust's edition system does not rule out breakage**: Rust allows small breaking changes in normal releases
  (inference, soundness fixes) and used that in 1.80 (2024) and 1.100 (Nov 2026) [R2, R3, R4].
- **Rust does not remove the C toolchain from the build machine**: SDL3 and Lua are C and are compiled by a C compiler
  and CMake during the Rust build [E1, E3].
- **Agents did not score worse in Rust than in C++** in the two public multi-language benchmarks, despite less Rust
  training code [A1, A2].
- **C++ breaks too**: compiler and build-tool upgrades have broken many C++ projects (GCC 13 headers, GCC 15 C23
  default for C code, GCC 16 C++20 default, CMake 4.0) [C2, C3, C1, C4].

## 2. Recommendation and reasons

**Choose Rust (stable channel only) for the remake**, weighted by the owner's priorities:

1. **Longevity (even):** both languages can be built in 30 years only if the release is archived together with its
   toolchain and dependencies (section 5). Rust makes the "pin and archive" part easier (one file pins the compiler,
   one command vendors all libraries, every release stays on its server); C++ is stronger in "compile old source with a
   new compiler from another vendor" (ISO standard, three compilers, 28 years of kept language modes). With the plan in
   place neither difference decides.
2. **No player prerequisites (even):** the same three choices exist in both (static runtime, app-local runtime DLLs,
   or the system's runtime), Windows 10/11 already contain the Universal CRT, and Linux packaging is the same AppImage
   approach. Both build machines need Microsoft's build tools or llvm-mingw on Windows.
3. **Speed (even):** native code in both; MOO2's needs are tiny. Compile times are a known weak spot in both.
4. **Agents (Rust):** the compiler turns whole classes of silent agent mistakes (dangling references into tables,
   use after free, data races, out-of-range writes) into compile errors or immediate panics with a location. Agents
   fix compile errors cheaply; they fix silent memory corruption expensively. The available benchmarks agree in
   direction. The main Rust pain (borrow-checker fights in pointer-rich game code) is avoided by the architecture
   already proposed: state as plain records in tables addressed by index, changed only through commands.
5. **Reuse (C++, small):** the biggest single loss of choosing Rust. Much of a4's value (CI tiers, merge batches,
   packaging, headless DOSBox and oracle method, docs) is language-neutral and carries over anyway.
6. **Safety (Rust):** saves and mods are untrusted input; a memory-safe language removes the most dangerous bug class
   in exactly that code, which matches current government and industry guidance [G1, A5].

**Conditions** (part of the recommendation):

- **Stable Rust only**, an exact version in `rust-toolchain.toml`, raised deliberately; no nightly features (Veloren,
  a Rust game started in 2018, still needs a dated nightly compiler in 2026 [R12]).
- **`unsafe` only in two small crates** (`platform` for SDL3, `scripting` for Lua); every other crate has
  `#![forbid(unsafe_code)]`, so agents cannot escape the borrow checker with `unsafe`.
- **Raw SDL3 bindings (`sdl3-sys`) behind our own platform layer**, not the high-level `sdl3` crate, which still says
  "expect some bugs" [E1]; a4 also kept SDL inside one module.
- **Few, long-lived dependencies**; all vendored (section 5).
- **A short spike first** (the first step of milestone M0 after the decision), with exit criteria: SDL3 window and
  640x480 indexed canvas on Windows and Linux; mlua with Lua 5.5 built from a4's patched sources, instruction budget
  and fixed hash seed working; the RNG and an LBX reader ported with overflow checks on; a Windows build that runs on a
  clean Windows Sandbox without installing anything; an AppImage on an old glibc base; a macOS CI build; an offline
  rebuild from vendored sources with the network disabled; measured clean and incremental build times per worktree;
  and a count of compile-fix rounds the agents needed. If a criterion fails without a reasonable fix, switch to C++
  (ADR 0003 option 1) before real code exists.

## 3. What would change the recommendation

- **The spike fails** one of its exit criteria (above) without a reasonable fix.
- **The owner gives more weight to a4**: a shared core library for both games, or one stack for the owner and agents
  to keep in mind, makes C++ the better choice.
- **Agents struggle measurably in Rust** in the spike or the first milestone (many compile-fix rounds per module,
  attempts to use `unsafe` or `Rc<RefCell<...>>` everywhere, slow worktree builds that block the agent workflow).
- **The owner values "any vendor's compiler can build it" highest** within longevity: then the ISO standard with three
  independent C++ compilers outweighs Rust's better pinning tools.
- **Rust infrastructure trouble** before M0 (for example changed access rules for the release archive or crates.io).
- **C++ gets an enforced memory-safe subset** that MSVC, GCC and Clang all support (C++26 adds a hardened standard
  library and defined behaviour for uninitialised reads, but the "profiles" safety subset is not in C++26 [C13]).
- **A required library exists only for C++** without a C interface (none found: SDL3, Lua, libsmacker and libADLMIDI
  all have C interfaces).

## 4. Details

### 4.1 Longevity: Rust

- **Editions** [confirmed, R1]: incompatible language changes only come with a new edition (2015, 2018, 2021, 2024),
  chosen per crate. Every compiler supports every earlier edition, and crates of different editions link together.
- **What may still break** [confirmed, R2]: Rust's stability rules allow breaking changes in normal releases for
  soundness fixes, compiler bug fixes and some type-inference changes; the team measures the impact with "crater"
  runs over the public crates before deciding.
- **Real breakages:**
  - Rust 1.80 (July 2024) added new trait implementations for `Box<str>`; that made type inference fail inside older
    versions of the popular `time` crate, so projects whose `Cargo.lock` pinned an old `time` stopped building with
    new compilers. The fix was updating `time`; the compiler later got a targeted hint for this error. The decision was
    criticised as badly handled [confirmed, R3; the exact fixed `time` version differs between sources: uncertain].
  - Rust 1.100 (12 Nov 2026) changed the "never type fallback" in editions 2015, 2018 and 2021, a deliberate breaking
    change the release post calls "largely unnoticeable"; the same release changed Cargo's build-directory layout,
    which "may break build processes" with workarounds [confirmed, R4].
  - Platform floors rise: 1.64 (2022) raised the Linux minimum to glibc 2.17 and kernel 3.2; 1.78 (2024) raised the
    Windows minimum to Windows 10 [confirmed, R5, R6].
- **Old toolchains** [confirmed, R7, R8]: a `rust-toolchain.toml` file in the repository names the exact version;
  rustup installs it automatically. Standalone offline installers (`.tar.xz`, `.msi`) exist for every stable release
  and are listed in an archive (the visible part of the list reaches back at least to 1.20 from 2017). rustup itself
  needs the internet; mirror tools exist for offline networks.
- **Locked and offline builds** [confirmed, R9]: `Cargo.lock` records exact versions and checksums; `--locked` fails
  instead of changing it, `--offline` forbids the network; `cargo vendor` copies all dependency sources into the
  repository and prints the configuration that makes Cargo use only them.
- **crates.io** [confirmed, R10]: a published version can never be replaced. "Yanking" hides a version from new
  resolutions, but existing lock files keep downloading it. Owners may delete a crate only within 72 hours of
  publishing or if it is small, has one owner and no dependents (in force since January 2025). Two RFCs from October
  2026 (still proposals) would allow deleting single versions under the same rules and let crates.io quarantine
  malicious versions; a quarantined version pinned in `Cargo.lock` would then fail to download unless vendored.
- **Minimum Rust version of dependencies** [confirmed, R11]: libraries often raise the Rust version they need in minor
  releases. Since 1.84 Cargo can prefer dependency versions compatible with the project's declared `rust-version`
  (default with the 2024 edition's resolver). 1.100 added a "cooldown" that ignores versions younger than a set age
  (supply-chain protection) [R4].
- **Single implementation** [confirmed, R13, R14, R15]: rustc is the only complete compiler. gccrs (a GCC front end)
  spent 2026 on compiling the Linux kernel and is not ready for general code; the Rust project adopted the Ferrocene
  Language Specification in 2025; mrustc, a Rust compiler written in C++, can bootstrap rustc up to about 1.90
  [uncertain: distribution packaging files, R15].

### 4.2 Longevity: C++

- **Standards and old modes** [confirmed, C1]: GCC 16 (2026) accepts `-std=c++98` through `c++23`; its default
  became `gnu++20` in GCC 16, which broke projects that relied on the default. Writing the standard explicitly
  (`-std=c++20`, `/std:c++20`) avoids that.
- **Real breakages** [confirmed]:
  - GCC 13 (2023): libstdc++ headers stopped including `<cstdint>` and others internally; many projects (Firefox,
    RocksDB, Tor Browser) needed one-line include fixes [C2].
  - GCC 15 (2025): the default for **C** became C23 (`bool`, `true`, `false` are keywords); the Linux kernel and
    PostgreSQL failed to build until they pinned the C standard [C3]. Relevant here because SDL3 and Lua are C.
  - CMake 4.0 (March 2025) removed compatibility with projects declaring `cmake_minimum_required` below 3.5
    (deprecated since 3.27); an environment variable works around it [C4].
- **MSVC** [confirmed, C9]: every MSVC since Visual Studio 2015, including VS 2026 (MSVC 14.50), is binary-compatible
  and shares the runtime major version 14; each MSVC version now has its own support end date (14.50: November 2028).
- **vcpkg** [confirmed, C5, C6]: the baseline is a commit of Microsoft's vcpkg repository on GitHub; each port
  downloads its source from the library's own address (often a GitHub archive). In January 2023 GitHub changed how it
  compresses source archives, their checksums changed, and builds that relied on stable hashes (for example many Bazel
  projects) broke until GitHub reverted it. vcpkg's asset caching can mirror every download and block upstream access,
  but is marked experimental; `vcpkg export` writes a standalone zip of all built libraries.
- **Vendoring** [confirmed in practice by many projects; uncertain as a general rule]: possible (sources in
  `third_party/`, or local tarballs behind vcpkg overlay ports), but there is no single built-in command like
  `cargo vendor`.

### 4.3 Track record of comparable projects

| Project | Language | Since | State in 2026 |
|---|---|---|---|
| OpenTTD | C++20 today | 2004 | 15.0 on 1 Jan 2026, 15.3 in April [confirmed, C14] |
| OpenXcom / OXCE | C++ | about 2010 [uncertain]; 1.0 in 2014 | OXCE became the recommended version in Jan 2026 [confirmed, C15] |
| fheroes2 | C++ | 2000s [uncertain] | 1.1.18 in Nov 2026 [confirmed, C16] |
| VCMI, DevilutionX, OpenMW | C++ | 2007-2018 | active [uncertain: not rechecked today] |
| 1oom (MOO1) | C | 2016 | forks active [uncertain] |
| OpenRA | C# | 2007 | active; not comparable (managed runtime) |
| doukutsu-rs (Cave Story engine) | Rust | about 2020 [uncertain] | active, ~1,200 commits [confirmed, E6] |
| Veloren | Rust | 2018 | active, still pinned to a nightly compiler (`nightly-2026-06-13`) [confirmed, R12] |
| Younger Rust reimplementations (Deus Ex on Bevy, Wolfenstein 3D, Another World) | Rust | 2020s | experimental [confirmed by search] |

No Rust fidelity remake with a ten-year record exists yet [uncertain: absence is hard to prove]; C and C++ remakes
have kept building for 20 years, with occasional compiler fixes.

### 4.4 AI coding agents

- **Benchmarks** [confirmed numbers; uncertain transfer to this project]:
  - SWE-bench Multilingual (300 real bug-fix tasks in 9 languages, Claude 3.7 Sonnet with SWE-agent): Rust had the
    highest resolution rate, 58 % (25 of 43), C/C++ the lowest, 29 % (12 of 42). Small samples, one model [A1].
  - Multi-SWE-bench (1,632 issues, 7 languages; best combination Claude 3.7 Sonnet + MopenHands): Rust 15.9 %,
    C++ 14.7 %, C 8.6 %, Java 21.9 % [A2]. The authors note that Rust and C++ fixes often need large edits.
  - Both measure fixing bugs in other people's projects with 2025 models, not writing a new game; they agree in
    direction only.
- **Large agent-written Rust exists** [confirmed, A3]: Anthropic had 16 parallel Claude agents write a ~100,000-line
  C compiler in Rust in about two weeks (early 2026); its author calls the code reasonable but not expert quality and
  credits strict tests, CI and an oracle (GCC) for keeping the agents on track. That oracle pattern is exactly this
  project's parity method (ADR 0012).
- **Where agents fail in Rust** [uncertain: secondary summaries of 2025-2026 papers, A4]: ownership and lifetime
  errors are a sizeable share of compile errors in LLM-written Rust (one 2026 study: 16.7 %); in C-to-Rust translation,
  compile errors dominate the failures, and models sometimes escape into `unsafe`. Rule above: `forbid(unsafe_code)`.
- **Where agents fail in C++** [hypothesis from a4 experience and general knowledge]: references into a `std::vector`
  that dangle after it grows, signed overflow, uninitialised fields, lifetime bugs in callbacks. Sanitizers only find
  them on paths a test executes.
- **Industry data on change quality** [confirmed, vendor's own data, A5]: in Android, medium and large Rust changes are
  rolled back about four times less often than C++ changes and spend about 25 % less time in review (human
  developers).
- **Borrow-checker friction in games** [confirmed, E7, E8]: the indie studio LogLog Games left Rust in 2024 after three
  years of full-time game development, citing forced refactors and an immature game ecosystem; the RustConf 2018 keynote by Catherine West
  recommends plain vectors with indices (and generational indices) instead of references, which "is way easier than
  self borrowing or `Rc<RefCell>`". This project's state is already planned as fixed tables addressed by index with
  commands (ADR 0005), and it needs no game engine; that is the friendly case. UI code must follow the same pattern
  (widgets and screens refer to state by ID) [hypothesis, to be checked in the spike].
- **Iteration cost**: `cargo check` runs the full type and borrow check without generating code and is the natural
  inner loop for agents; C++ has no equivalent for a whole project. Full builds are slow in both (section 4.5).
- **Tooling for agents** [confirmed, general]: Rust ships one build tool, test runner, formatter and linter (`cargo
  test`, `rustfmt`, `clippy`); a4's C++ equivalent (CMake presets, Catch2, clang-format, clang-tidy, sanitizer presets)
  exists already and works.

### 4.5 Speed

- **Program speed** [uncertain: general knowledge, no own measurement]: both compile to native code with mature
  optimisers (rustc uses LLVM, like Clang); typical results are on par. Rust adds bounds checks on indexing (small
  cost, avoidable in hot loops). The original ran on a 1996 PC; the remake's per-frame work (a 640x480 8-bit canvas,
  307,200 bytes) and integer turn processing are trivial for any current CPU [estimate]. Not a differentiator.
- **Compile times** [confirmed]: a4 (C++, 8 jobs on the owner's PC): clean build 182-242 s, one `.cpp` 12 s, a core
  header 92 s, a new worktree with a warm ccache 29 s [a4]. Rust's 2025 compiler survey (over 3,700 answers): average
  build satisfaction 6/10, incremental rebuilds the top complaint (55 % wait over 10 s), linking and CI builds next;
  the project is working on faster linkers, a parallel front end and Cranelift [R18]. Splitting the code into crates
  per layer helps (and lets Cargo enforce ADR 0005's layer rule). With many agent worktrees, each new worktree needs
  a shared compiler cache or target directory to avoid full rebuilds [uncertain, measure in the spike].
- **Binary size** [uncertain]: a few MB in both including SDL3; not decisive.

### 4.6 Determinism and bit-exact integer rules

The original is 32-bit Watcom C: `int` is 32 bits, arithmetic wraps like the CPU. The RNG step is verified:
`S = S * 0x41C64E6D + 0x3039 (mod 2^32)` ([`../re/rng.md`](../re/rng.md)).

- **C++** [confirmed, C11, C12]: since C++20 signed integers are two's complement and conversions to a smaller signed
  type are defined (modulo), but signed overflow is still undefined behaviour, so the optimiser may assume it never
  happens. GCC and Clang have `-fwrapv`; MSVC has only an undocumented switch. Hence a4's rule: wrap only through
  helpers that compute in unsigned types; UBSan checks it in tests. Advantage: C++ applies the same integer promotions
  as the original's C (16-bit values are widened to 32-bit `int` before arithmetic), so a formula written like the
  original's computes like it. Trap: `uint16_t * uint16_t` is computed as signed `int` and can overflow (undefined).
- **Rust** [confirmed, R19]: no implicit widening; every width change is written out (`as i32`). Overflow panics when
  overflow checks are on (default in debug builds, can be switched on in release) and wraps silently otherwise;
  `wrapping_*`, `checked_*`, `saturating_*` and `Wrapping<T>` behave the same in every build. Division of the
  smallest value by -1 always panics. Advantage: every place where the original relies on wrapping becomes visible and
  documented, and a forgotten widening shows up as a panic with a location in the parity tests instead of a silent
  difference. Cost: more casts in formula code. The RNG step is `s.wrapping_mul(0x41C64E6D).wrapping_add(0x3039)`.
- **Both**: no floating point in the simulation; fixed-width types only (C++ `long` differs between Windows and
  Linux, Rust has no such type); never iterate unordered hash maps in rules (Rust's default `HashMap` order changes
  every run, which at least makes such a bug visible at once; C++ `unordered_map` order differs between standard
  libraries) [confirmed, general knowledge].

### 4.7 Safety with untrusted saves and mods

- Saves (`SAVEn.GAM`, sidecars), mod packages (zip, JSON) and Lua scripts come from untrusted sources (ADR 0007,
  0009). In safe Rust a malformed file can cause an error or a panic, not memory corruption [confirmed, language
  guarantee]. In C++ the same bug can corrupt memory; ASan/UBSan and fuzzing (libFuzzer) find many such bugs on the
  paths they exercise. Rust's sanitizers are still partly unstable (stabilisation is a 2026 goal) and `cargo-fuzz` needs
  a nightly compiler for the fuzz targets only [uncertain, R24].
- The Lua VM is C in both languages; mlua says it "contains a huge amount of unsafe code" and is not absolutely safe
  [confirmed, E3]. a4's sandbox (instruction budget, no `io`/`os`/`debug`/`load`, memory cap) is needed either way.
- Guidance [confirmed, G1, G2]: CISA and NSA (June 2025) recommend memory-safe languages (Rust, Go, C#, Java, Swift,
  ...) for new code and roadmaps for existing C/C++. Google reports a roughly 1000x lower memory-safety vulnerability
  density in Android's Rust code than in its C/C++ code [A5]. C++26 adds a hardened standard library (bounds-checked
  containers) and makes uninitialised reads "erroneous" instead of undefined; the profiles safety subset is not in
  C++26 [C13].

### 4.8 Ecosystem for this project

| Need | C++ | Rust |
|---|---|---|
| SDL3 (platform, graphics, audio, input) | SDL3 directly (C API), a4's platform module | `sdl3-sys` 0.6.x: raw bindings for SDL 3.2.0-3.4.10, builds SDL from source with CMake or links a system SDL; `sdl3` 0.23.0 (28 Nov 2026): safe wrapper, still "expect some bugs" [confirmed, E1] |
| Lua 5.5 | sol2 3.5.0 with vcpkg's 5.5 patch, a4's deterministic port (a4 ADR 0019) | mlua: Lua 5.5 since 0.11.6 (Jan 2026), can link a custom Lua library (`LUA_LIB`, `LUA_LINK=static`) [confirmed, E3]; reusing a4's patched Lua (a4 compiles it as C++) needs a check [hypothesis] |
| Music (if XMIDI/OPL is needed; the planning hypothesis is that the soundtrack is WAV) | libADLMIDI (OPL3 synthesis, XMI support built in, C API; parts LGPL/GPL) [uncertain licence details, E4] | `opl3-rs` (binding to Nuked-OPL3, LGPL), `oplon` 1.0 (pure Rust, MIT, integer-only, checked against Nuked) [confirmed, E4]; or libADLMIDI through its C API |
| Smacker videos | libsmacker (C, LGPL-2.1) | `smk` 0.1.0 (pure Rust port of libsmacker, LGPL) or `libsmacker` bindings [confirmed, E5] |
| Packaging | Inno Setup, AppImage (a4) | the same tools (language-neutral) |
| Windows runtime | `/MT`, or `/MD` + app-local DLLs (a4: vcpkg triplet `x64-windows-static-md`, runtime DLLs next to the exe) | `+crt-static`, or app-local `vcruntime140.dll`, or the `static_vcruntime` crate (static vcruntime, system UCRT) [confirmed, R20] |
| Linux binaries | build on an old distribution, `-static-libstdc++` | build on an old distribution or `cargo zigbuild --target x86_64-unknown-linux-gnu.2.17` [confirmed, R23]; a fully static musl build cannot load the system's GPU drivers [uncertain, not tested] |

Licences: all listed libraries are compatible with AGPL-3.0 when linked as the licences require (LGPL parts as
replaceable libraries or with object files) [uncertain: to check per library when adopted, as a4 did in
`THIRD_PARTY_NOTICES.md`].

### 4.9 Player prerequisites and the build machine in detail

- **Windows runtime** [confirmed, C7, C8, R20]: MSVC `/MD` links the runtime DLLs (`vcruntime140.dll`, for C++ also
  `msvcp140.dll`, plus the Universal CRT); `/MT` links everything statically. The Universal CRT (`ucrtbase.dll`) is a
  part of Windows 10 and 11, and Windows always uses its own copy. Rust's MSVC target links the C runtime dynamically
  by default; `-C target-feature=+crt-static` links it statically. The VS 2026 redistributable supports Windows 10/11
  only; Rust's Windows targets also need Windows 10 since 1.78; ADR 0010 targets Windows 10/11 anyway.
- **Linux** [confirmed, R5, R23]: Rust's std is linked into the program; Rust promises glibc 2.17 as the minimum,
  but a program built on a new distribution needs that distribution's glibc versions of some functions. The same
  holds for C++ (a4's AppImage needs glibc 2.39 because it is built on Ubuntu 24.04). Both: build on an old base;
  Rust can also target an exact glibc with `cargo-zigbuild`.
- **Build machine** [confirmed, R21, R22, C10]: on Windows both use Microsoft's linker and libraries from VS Build
  Tools (VS Community is free for individuals and open source; Build Tools may build open-source code), or the
  llvm-mingw toolchain (Rust target `x86_64-pc-windows-gnullvm`, Tier 2 with host tools, uses the UCRT). Rust:
  rustup + Build Tools + CMake + C compiler (for SDL3, Lua). C++: Build Tools + CMake + Ninja + git + vcpkg (a4 has a
  setup script).

### 4.10 Governance and long-term risks

| Risk | C++ | Rust |
|---|---|---|
| Governance | ISO committee; GCC (FSF), Clang (LLVM), MSVC (Microsoft) independent | Rust project (Leadership Council) + Rust Foundation (2021); AWS is a founding platinum member [confirmed, R16] |
| Single vendor | none for the language; vcpkg = Microsoft + GitHub; MSVC = Microsoft (llvm-mingw as open fallback) | one compiler (rustc, built on LLVM); release and crate servers on AWS with CloudFront and a donated Fastly CDN; an off-AWS backup of all releases and crates since 2025 [confirmed, R16] |
| Adoption trend | very large installed base; government pressure towards memory-safe languages [G1] | growing: Linux kernel Rust "no longer experimental" (Dec 2025) [R17]; Android [A5]; a Microsoft research goal to translate C/C++ to Rust by 2030, later called research, not a Windows rewrite [G3]; most admired language in the 2025 Stack Overflow survey (72 %) [G4] |
| Typical rot | compiler header cleanups, new default standards, build-tool policy removals, vanished download URLs | inference and soundness breaks, dependency MSRV bumps, nightly dependence (avoidable), yanked or quarantined crates (vendoring protects) |

Mitigation for both: section 5.

## 5. The 30-year build plan (valid for either language)

Principles: no build may need a service to be online; everything needed to rebuild a release is archived with it in
three places; drills prove it works; few dependencies with long histories; the shipped program depends on nothing but
the operating system.

**In the repository, on every commit:**

1. **Exact toolchain pins.** Rust: `rust-toolchain.toml` with an exact version (for example `1.100.1`), components
   and targets; `edition` and `rust-version` in `Cargo.toml`. C++: compiler versions in CMake presets and CI images,
   the language standard always explicit (`-std=c++20`, `/std:c++20`, C code `-std=c17`), `cmake_minimum_required`
   with a range (`3.25...4.x`), vcpkg baseline and vcpkg tool version pinned.
2. **Locked dependencies.** `Cargo.lock` committed and builds with `--locked`; or `vcpkg.json` +
   `vcpkg-configuration.json` with the baseline; SHA-256 for every source archive.
3. **Dependency policy.** Each dependency justified in `THIRD_PARTY_NOTICES.md`; prefer C libraries with decades of
   history (SDL, Lua, zlib); Rust: stable only, MSRV-aware resolver, dependency cooldown; C++: no library that chases
   the newest standard.
4. **Canary job** (weekly, non-blocking): build `main` with the newest compilers (newest stable Rust; newest GCC,
   Clang, MSVC) to see rot years before it matters; raise the pins deliberately.

**With every release, a "build kit" archived:**

5. **Sources with vendored dependencies**: `cargo vendor` output, or the vcpkg asset cache / local source tarballs
   for every library (SDL3, Lua and all others), with hashes.
6. **Toolchain installers**: Rust standalone installers (`.tar.xz` for Linux, `.msi` for Windows) of the pinned
   version; or GCC/Clang inside the build image; for Windows the llvm-mingw toolchain archive (open source, may be
   kept and shared); CMake, Ninja and vcpkg binaries. MSVC Build Tools can be kept as an offline layout for own use
   only [uncertain: redistribution terms not checked].
7. **A build environment image**: a container image (`docker save` as a tar file) of an old long-term-support Linux
   with every tool installed, for the Linux release (low glibc floor) **and** a cross-compiled Windows release
   (llvm-mingw for C++, `x86_64-pc-windows-gnullvm` for Rust). Then one archived Linux image can rebuild both
   platforms without a Windows licence or Microsoft's download servers; the MSVC build stays a CI check.
8. **Release binaries**, debug symbols, SHA-256 sums and `BUILDING-OFFLINE.md` with the exact commands.
9. **Storage**: GitHub release assets, the owner's NAS (with its backups), and one offline copy (3-2-1 rule).

**Drills:**

10. **Rebuild drill** (quarterly CI job, plus once a year on a fresh machine from the offline copy): rebuild the last
    release from its kit with the network switched off, run all tests, compare the result (goal: bit-identical,
    reproducible builds; at least identical test results).

**For running in 30 years:**

11. No installer prerequisites: static runtime or app-local DLLs; per-user install and portable mode (ADR 0010).
12. Ship SDL3 so it can be replaced: SDL's "dynamic API" lets a player point the environment variable
    `SDL3_DYNAMIC_API` at a newer SDL3 library, even if SDL is linked statically, to fix future display or audio
    problems without rebuilding the game [confirmed, E2].
13. AppImage built on the oldest supported Linux base; its glibc floor documented.
14. Own file formats (sidecar, settings, mod manifests) versioned and documented in `docs/`; the source stays public
    (AGPL), so others can port it; x86-64 binaries will stay runnable in emulators or VMs, as DOSBox runs the 1996
    original today [hypothesis].

## 6. If C++ is chosen instead

ADR 0003 option 1 as written: C++20, CMake presets, vcpkg baseline, the a4 safety net (no owning raw pointers,
fixed-width types, wrap helpers, warnings as errors, clang-tidy, ASan + UBSan on every test), a4 modules copied.
Add from this comparison: explicit `-std` flags for C and C++, the CMake version range, a vcpkg asset cache with
`x-block-origin` for vendored sources, the llvm-mingw cross build in the archived image, and the build kit and drills
of section 5.

## 7. How this was researched

Web sources were read on 2026-12-13 (official docs, release notes, RFCs, standards papers, benchmark pages; secondary
news only where marked). a4 facts come from its repository (read only): `docs/ci-timings.md` (build times),
`cmake/OpenA4Install.cmake` (app-local runtime), ADR 0001 (C++ safety net), ADR 0018 (AppImage glibc floor), ADR 0019
(Lua 5.5 and sol2). Nothing was built or benchmarked for this comparison; build times for Rust are to be measured in
the spike.

## 8. Sources

Rust:

- R1 Edition guide, "What are editions?": <https://doc.rust-lang.org/edition-guide/editions/index.html>
- R2 RFC 1122 language semver: <https://rust-lang.github.io/rfcs/1122-language-semver.html>; RFC 1105 API evolution:
  <https://rust-lang.github.io/rfcs/1105-api-evolution.html>
- R3 Rust 1.80 `time` breakage: <https://internals.rust-lang.org/t/type-inference-breakage-in-1-80-has-not-been-handled-well/21374>,
  compiler hint: <https://github.com/rust-lang/rust/pull/129343>, coverage: <https://devclass.com/?p=6887>
- R4 Rust 1.100.0 release post: <https://blog.rust-lang.org/2026/11/12/Rust-1.100.0/>
- R5 glibc/kernel floor: <https://blog.rust-lang.org/2022/08/01/Increasing-glibc-kernel-requirements/>; platform
  support: <https://doc.rust-lang.org/rustc/platform-support.html>
- R6 Windows 10 minimum: <https://blog.rust-lang.org/2024/02/26/Windows-7/>, <https://blog.rust-lang.org/2024/05/02/Rust-1.78.0/>
- R7 Standalone installers and archive: <https://forge.rust-lang.org/infra/other-installation-methods.html>,
  <https://forge.rust-lang.org/infra/archive-stable-version-installers.html>
- R8 Toolchain pinning: <https://rust-lang.github.io/rustup/overrides.html>
- R9 `cargo vendor`: <https://doc.rust-lang.org/cargo/commands/cargo-vendor.html>; source replacement:
  <https://doc.rust-lang.org/cargo/reference/source-replacement.html>
- R10 Crate deletion RFC 3660: <https://rust-lang.github.io/rfcs/3660-crates-io-crate-deletions.html>; version
  deletion RFC 4015: <https://rust-lang.github.io/rfcs/4015-crates-io-version-deletions.html>; unavailability RFC 4016:
  <https://rust-lang.github.io/rfcs/4016-registry-crate-unavailability.html>; `cargo yank`:
  <https://doc.rust-lang.org/cargo/commands/cargo-yank.html>
- R11 MSRV-aware resolver: <https://blog.rust-lang.org/2025/01/09/Rust-1.84.0/>,
  <https://doc.rust-lang.org/cargo/reference/rust-version.html>
- R12 Veloren toolchain pin: <https://gitlab.com/veloren/veloren/-/raw/master/rust-toolchain>
- R13 gccrs status: <https://rust-gcc.github.io/2026/04/13/2026-03-monthly-report.html>
- R14 Adopting the FLS: <https://blog.rust-lang.org/2025/03/26/adopting-the-fls/>
- R15 mrustc: <https://github.com/thepowersgang/mrustc>; Gentoo package pairing mrustc 0.12.0 with Rust 1.90 (secondary):
  <https://mirrors.edge.kernel.org/gentoo-portage/dev-lang/rust/rust-1.90.0-r1.ebuild>
- R16 Rust infrastructure: <https://blog.rust-lang.org/inside-rust/2026/01/13/infrastructure-team-q4-2025-recap-and-q1-2026-plan>,
  <https://blog.rust-lang.org/inside-rust/2025/10/16/infrastructure-team-q3-recap-and-q4-plan>,
  <https://aws.amazon.com/blogs/opensource/aws-sponsorship-of-the-rust-project/>
- R17 Linux kernel: <https://lwn.net/Articles/1049831/>
- R18 Compiler performance survey 2025: <https://blog.rust-lang.org/2025/09/10/rust-compiler-performance-survey-2025-results>
- R19 Integer overflow: <https://rust-lang.github.io/rfcs/0560-integer-overflow.html>,
  <https://doc.rust-lang.org/reference/expressions/operator-expr.html#overflow>
- R20 C runtime linkage: <https://doc.rust-lang.org/reference/linkage.html#static-and-dynamic-c-runtimes>;
  `static_vcruntime`: <https://docs.rs/static_vcruntime>
- R21 rustup on Windows (MSVC prerequisites): <https://rust-lang.github.io/rustup/installation/windows-msvc.html>
- R22 `windows-gnullvm` target: <https://doc.rust-lang.org/rustc/platform-support/windows-gnullvm.html>
- R23 cargo-zigbuild: <https://github.com/rust-cross/cargo-zigbuild>
- R24 Sanitizer stabilisation goal: <https://rust-lang.github.io/rust-project-goals/2026/stabilization-of-sanitizer-support.html>;
  cargo-fuzz: <https://github.com/rust-fuzz/cargo-fuzz>

C++ and Microsoft:

- C1 GCC language standards: <https://gcc.gnu.org/onlinedocs/gcc-16.2.0/gcc/Standards.html>; GCC 16 porting:
  <https://gcc.gnu.org/gcc-16/porting_to.html>
- C2 GCC 13 porting (header dependency changes): <https://gcc.gnu.org/gcc-13/porting_to.html>
- C3 GCC 15 porting (C23 default): <https://gcc.gnu.org/gcc-15/porting_to.html>
- C4 CMake 4.0 release notes: <https://cmake.org/cmake/help/v4.0/release/4.0.html>
- C5 vcpkg versioning: <https://learn.microsoft.com/vcpkg/users/versioning.concepts>; asset caching:
  <https://learn.microsoft.com/vcpkg/concepts/asset-caching>; export: <https://learn.microsoft.com/en-us/vcpkg/commands/export>
- C6 GitHub archive checksums: <https://github.blog/changelog/2023-01-30-git-archive-checksums-may-change/>, Bazel:
  <https://blog.bazel.build/2023/02/15/github-archive-checksum.html>
- C7 `/MD`, `/MT`: <https://learn.microsoft.com/en-us/cpp/build/reference/md-mt-ld-use-run-time-library>
- C8 Universal CRT deployment: <https://learn.microsoft.com/en-us/cpp/windows/universal-crt-deployment>
- C9 Redistributable and binary compatibility: <https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist>,
  <https://devblogs.microsoft.com/cppblog/new-release-cadence-and-support-lifecycle-for-msvc-build-tools>
- C10 Build Tools licence for open source: <https://devblogs.microsoft.com/cppblog/updates-to-visual-studio-build-tools-license-for-c-and-cpp-open-source-projects/>
- C11 Two's complement (P0907): <https://wg21.link/p0907>
- C12 MSVC has no documented `-fwrapv`: <https://bugzilla.mozilla.org/show_bug.cgi?id=1377550>
- C13 Library hardening P3471: <https://www.open-std.org/JTC1/sc22/wg21/docs/papers/2025/p3471r4.html>; erroneous
  behaviour: <https://isocpp.org/blog/2025/04/cpp26-erroneous-behaviour-sandor-dargo>
- C14 OpenTTD 15.0: <https://www.openttd.org/news/2026/01/01/openttd-15-0>, C++20 requirement:
  <https://github.com/OpenTTD/OpenTTD/blob/master/COMPILING.md>
- C15 OXCE recommended: <https://www.gamingonlinux.com/2026/01/openxcom-extended-takes-over-from-openxcom-for-the-classic-x-com-ufo-enemy-unknown/>
- C16 fheroes2 1.1.18: <https://www.gamingonlinux.com/2026/11/heroes-of-might-and-magic-2-project-fheroes2-version-1-1-18-is-out-now/>

Ecosystem:

- E1 `sdl3`: <https://docs.rs/crate/sdl3/latest>; `sdl3-sys`: <https://docs.rs/crate/sdl3-sys/latest>
- E2 SDL dynamic API: <https://github.com/libsdl-org/SDL/blob/main/docs/README-dynapi.md>
- E3 mlua: <https://github.com/mlua-rs/mlua>, changelog 0.11.6: <https://docs.rs/crate/mlua/0.11.6/source/CHANGELOG.md>
- E4 libADLMIDI: <https://github.com/Wohlstand/libADLMIDI>; opl3-rs: <https://github.com/dbalsom/opl3-rs>; oplon:
  <https://docs.rs/crate/oplon/1.0.0>
- E5 libsmacker: <https://libsmacker.sourceforge.net/>; `smk`: <https://docs.rs/crate/smk/0.1.0>; `libsmacker` crate:
  <https://docs.rs/crate/libsmacker/latest>
- E6 doukutsu-rs: <https://github.com/doukutsu-rs/doukutsu-rs>
- E7 LogLog Games, "Leaving Rust gamedev after 3 years" (2024): <https://loglog.games/blog/leaving-rust-gamedev/>
- E8 C. West, RustConf 2018 keynote write-up: <https://kyren.github.io/2018/09/14/rustconf-talk.html>

AI agents, safety, trends:

- A1 SWE-bench Multilingual: <https://swebench.com/multilingual>
- A2 Multi-SWE-bench: <https://arxiv.org/abs/2504.02605>
- A3 Building a C compiler with a team of parallel Claudes: <https://www.anthropic.com/engineering/building-c-compiler>
- A4 Errors in LLM-generated code (2026): <https://arxiv.org/abs/2608.00661>; RustRepoTrans:
  <https://arxiv.org/abs/2411.13990>; SafeTrans: <https://arxiv.org/abs/2505.10708>
- A5 Rust in Android (Nov 2025): <https://blog.google/security/rust-in-android-move-fast-fix-things/>
- G1 CISA/NSA, Memory Safe Languages (June 2025): <https://www.cisa.gov/resources-tools/resources/memory-safe-languages-reducing-vulnerabilities-modern-software-development>
- G2 The Case for Memory Safe Roadmaps: <https://www.cisa.gov/case-memory-safe-roadmaps>
- G3 Microsoft 2030 research goal and clarification: <https://www.theregister.com/2025/12/24/microsoft_rust_codebase_migration>
- G4 Stack Overflow Developer Survey 2025: <https://survey.stackoverflow.co/2025/technology/>

a4 (local, read only): `C:\Repository\game-a4networks` `docs/ci-timings.md`, `cmake/OpenA4Install.cmake`,
`docs/decisions/0001-language-cpp.md`, `0018-installers.md`, `0019-lua-version-for-1.0.md`.
