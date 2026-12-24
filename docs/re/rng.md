# The random number generator of MOO2 1.31 (issue #24)

Found 2026-12-13 in the 1.31 `ORION2.EXE` (addresses = Ghidra addresses of the project `moo2_v131`; same code in the
English install, hash `4e11be14...`, and the French copy used for Ghidra, `f9006a4e...`: the constant sits at the same
address in both). Code is described in own words; no listings. Names and addresses: [`labels.csv`](labels.csv) (`rng_*`).

## Algorithm (verified)

- **One generator, one state:** a 32-bit unsigned integer `S` in the global `rng_state` (data 0x1b1e34). The multiplier
  constant appears once in the whole EXE (and no other LCG constants), so the whole game (map, combat, AI, events) draws
  from this one stream.
- **Step:** `S = S * 0x41C64E6D + 0x3039 (mod 2^32)` (the classic ANSI-C/glibc-style constants 1103515245 and 12345).
  The full 32-bit state is used (no `>> 16`).
- **`rnd(n)`** (`rng_rnd` 0x1247a0, Watcom register convention: `n` in EAX, result in EAX): returns an integer in
  **1..n**.
  1. `n` is an unsigned 32-bit number. **`n == 0` is not handled the way earlier notes said:** the routine divides
     `0xFFFFFFFF` by `n` first and only then tests `n`, so `rnd(0)` raises a divide error (*verified in the routine
     oracle 2026-12-13, #46*, state untouched). Our ports return 1 without stepping as a safe choice.
  2. `q = 0xFFFFFFFF div n`, `limit = q * n`.
  3. Step the generator; if the new state is `>= limit` (the biased tail), step again (rejection sampling).
  4. Result `= S div q + 1`.
  - `n == 1` always gives 1 but still consumes one step (a state of 0xFFFFFFFF is rejected and steps again).
  - For `n` below 2^16 rejections are very rare; for `n > 0x80000000` about half of the draws are rejected.
  - It is a **division**, not a modulo and not a shift: the high bits decide the result, so the weak low bits of the LCG
    do not show.
- **Other helpers:** `rng_srand` (0x124820, `S = EAX`), `rng_get_seed` (0x12484c, returns `S`). Nested uses save the
  state with `get_seed` and restore it with `srand` (pairs inside the same function, e.g. 0x9d816, 0xbc30b, 0xb4041),
  which makes sub-sequences reproducible without disturbing the main stream. No separate "dice" or "0..n-1" helper was
  found: callers adjust the 1..n result themselves (`rnd(n) - 1`), the 528 call sites in 191 functions all call 0x1247a0.
- The step is **not** the Watcom C `rand()`; it is own code.

## Seeding

- **Program start:** `rng_seed_startup` (0x107ca, reached from the init code) calls `rng_srand` with a fixed-seed
  option value (`[0x18b27c]`, normally 0) or else `rng_srand_time` = `srand(time(NULL))` (Unix time stamp: the state
  seen at the main menu was a time stamp of the start day, verified). `[0x18b27c]` is also read at every new-game
  start: **writing a value there at the main menu makes the next new game use exactly that galaxy seed** (verified
  2026-12-13 in 1.31 and 1.40b23 with three seeds, #26): a cheap way to reproduce galaxies in tests. The value
  comes from the command line: the program looks for the word `/seed=` in every argument and takes the number behind it (0x107E6, *read* 2026-12-24). Without it the seed is a time stamp, so two runs
  started in the same second get the same galaxy.
- **New game:** after the ruler name is chosen the game stores the **current state** in the galaxy seed variable
  (`[0x191cb6]`), which is again a time stamp, and reseeds with it (at the start of `galaxy_advanced_start_colonies`
  0x62c70, after the galaxy generation buffers are allocated) so the galaxy can be rebuilt from this one number. Verified: three re-seeds in the
  first 2000 draws of a new game all produced the state `step(0x191cb6)`.
- The galaxy is built between the second and the last of these reseeds; the order of all its draws and a model that
  reproduces them: [`galaxy-generator.md`](galaxy-generator.md) (#70, verified 2026-12-15).
- **Load game:** the state saved in the header (file 0x257) is the generator's state again (*verified* 2026-12-24, #920: two saves with the states 0xCF85DEFC and
  0x825D0608 loaded through the load window; both states stood there afterwards. Every run of the turn harness waits for this).

## Where it lives (DOSBox Staging 0.83.1, this install, 2026-12-13)

| | Ghidra | DOSBox linear (flat, REST `memory/`) |
|---|---|---|
| code `rng_rnd` | 0x1247a0 | 0x3487a0 (code delta +0x224000) |
| `rng_state` | 0x1b1e34 | **0x3cfe34** (data delta +0x21e000) |
| `rng_galaxy_seed` | 0x191cb6 | 0x3b2cb6 |

DOS/4G places the objects at a load-dependent base; re-derive it by searching for the bytes `6d 4e c6 41 05 39 30`
(the multiply/add of the step), then the state address is in the 4 bytes before the constant in the `imul` that
precedes it (the instruction is `imul eax,[state],0x41C64E6D`).

## Verification (2026-12-13, headless DOSBox 0.83.1, `MOO2_INSTALL=1.31-en`, test config, no sound, no window)

1. Booted to the main menu; the state was constant at `0x6b1ed3f1` (a Unix time of the start, read three times).
2. Installed a tiny recording hook in guest memory (jump from the end of `rng_rnd` to a stub in free low memory that
   stores `n`, result and new state of every call in a ring; written through the REST memory PUT; hook code is not kept
   in the repo, it only needs ~60 bytes of x86).
3. Started a new game and went through race, ruler name and banner (stops at the galaxy generation). The hook recorded
   the first **2000 calls**: 1997 reproduced exactly (`n`, result and state after) by `moo2rng.py` chained from the
   previous recorded state, starting from `0x6b1ed3f1`; the first call was `rnd(8) = 1` (ruler name pick). The 3
   exceptions are exactly the re-seeds: each time the state after the call was `step(srand-seed)` with
   `0x6b1ed453` = the value in `[0x191cb6]`. Most of the draws were `rnd(829)` (1658 calls, galaxy generation), then
   `rnd(3)`, `rnd(2)`, `rnd(252)`, `rnd(200)`...
4. `n` above 2^31 and n = 0 never come up in a game; the routine oracle ran both (every power of two and 0xFFFFFFFF, [`routine-oracle.md`](routine-oracle.md)).

## C++ port and parity (issue #35, 2026-12-13)

- **Port:** `src/sim/include/openmoo2/sim/rng.hpp` (`openmoo2::sim::Rng`: step with explicit 32-bit wrapping, `rnd(n)`
  with the rejection rule and the n = 0 rule, `seed()` / `set_seed()`, draw counters `calls()` / `steps()` for parity
  runs (ADR 0005), `begin_galaxy()` / `restore_galaxy()` for the galaxy seed). Header only, pure integer.
- **Unit tests:** `tests/sim/rng_test.cpp` against vectors generated from `original/tools/moo2rng.py`
  (`py -3 -I original/tools/gen_rng_vectors.py > tests/sim/rng_vectors.hpp`; 7 seeds x 18 values of n incl. 0, 1, powers
  of two, n > 2^31 with many rejections).
- **Parity (verified 2026-12-13, headless DOSBox 0.83.1, `1.31-en`):** `original/tools/rng_record.py` installs the
  hook (jumps over the end of `rng_rnd` and over the store in `rng_srand`, stubs at 0x60000, ring at 0x61000) and dumps
  every `rnd` call (n, result, state after) and every `srand` call. A new game up to the home star name prompt gave
  12000 events (3 `srand` calls, all with the same seed = the galaxy seed, 11997 `rnd` calls, mostly `rnd(829)` for the
  galaxy). `tests/sim/rng_parity_test.cpp` (data-gated, `OPENMOO2_RNG_RECORDING=<file>`; the recording stays in
  `local/tmp/rng-parity/`, git-ignored) replays them: **11996 of 11997 draws reproduced exactly** (result and state; the
  first call only syncs the start state), `srand` calls applied from the recording. No rejection occurred in this
  recording (steps = calls), so rejection and n = 0 stay covered by the unit tests only.
  A second recording (2026-12-19, 29 turn ends of one game, 11,553 draws, 5 `srand` calls) is kept as a local reference of the
  reference suite (`local/refs/rng/`).

## Findings for README / skill (to be merged by the main thread)

- `original/README.md` and skill `moo2` (memory map / code addresses): RNG = 32-bit LCG `S = S*0x41C64E6D + 0x3039`,
  `rnd(n)` 1..n by rejection (limit `0xFFFFFFFF//n*n`) and `S // (0xFFFFFFFF//n) + 1`, n=0 gives 1 without a step;
  state at data 0x1b1e34 (DOSBox 0x3cfe34 here), galaxy seed 0x191cb6; startup `srand(time)`, new game reseeds from the
  stored galaxy seed; 528 call sites; tool `original/tools/moo2rng.py`. The community hypothesis (multiplier 1103515245
  plus rejection sampling) is **confirmed** (incl. increment 12345 and the use of all 32 bits).
- Skill `dos-game-re`: (1) find the RNG by searching the raw EXE for LCG constants (here the multiplier occurred once);
  (2) a flat-model extender (DOS/4G) shifts code and data by object-specific deltas, derive them from one known
  instruction; (3) **a hook through REST memory PUT works**: write a stub into free conventional memory (checked
  zero, here 0x60000+; the text page 0xB8000 is NOT safe, the game uses it) and a 5-byte `jmp` over two instructions,
  to record call arguments and results of a routine in a ring (no breakpoints needed); (4) verify an LCG by chaining
  recorded (n, result, state-after) tuples: mismatches mark re-seeds.
- Gameplay notes (player view): the galaxy of a new game depends only on the stored galaxy seed (time of the new-game
  start, in seconds), so two games started in the same second with the same choices get the same galaxy (it follows from the two *verified* facts under
  "Seeding"; nobody tried to hit the same second). Combat and events use the same stream, and loading brings its state back: the same orders after loading
  give the same turn, another order that draws first changes the luck (*verified* by the turn harness, which plays a turn twice with equal saves).
