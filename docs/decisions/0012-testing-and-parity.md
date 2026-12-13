# 0012: Fidelity, clean room and how parity with 1.31 is proven

- Date: 2026-12-13
- Status: accepted (owner, 2026-12-13)
- Research: [`../design/remake-planning.md`](../design/remake-planning.md) section 7.3

## Context

ADR 0001 makes official 1.31 the reference. a4 proved "identical" with a ladder of evidence (format round trips,
Unicorn routine oracle, lock-step runs, save comparisons, pixel audit; a4 ADR 0009 and its parity list). MOO2 is a
32-bit DOS/4G program (LE image, flat memory) and turn-based, which changes the tooling but not the method.

## Options considered

1. **a4's ladder adapted to MOO2** (below).
2. Behavioural testing only (play both and compare outcomes statistically): cheaper, but cannot find small rule
   differences.

## Decision

- **Fidelity:** in Classic (no options, no mods) the simulation is bit-exact with 1.31 and the screens are pixel-exact
  by palette index at 640x480 for the same inputs. Deviations exist only behind options or are listed in a
  deviations document with the owner's acceptance.
- **Evidence levels:** (1) byte-identical round trips of LBX files, saves, images and texts; (2) a 32-bit routine
  oracle: the original's LE code in an emulator (Unicorn, flat 32-bit) with DOS/4G and DOS calls stubbed, thousands of
  random inputs per routine; (3) turn comparison: original (headless DOSBox, REST API) and remake start from the same
  save, seed and orders, the complete state is compared after every turn, first with an idle human player, then with
  recorded orders; (4) new-game comparison: same seed gives the same galaxy; (5) staged battles; (6) pixel audit of
  the screens; (7) an independent test agent per remake feature, headless and silent.
- **Seed control in the original:** a memory write after start or a small test patch; any patched EXE keeps
  `<name>.orig` and its patch state is checked before every run.
- **Clean room (as a4 ADR 0009):** decompiler output, listings, memory dumps, test vectors and captures stay in
  git-ignored `local/`; public are addresses, own names (`docs/re/labels.csv`), layouts, formulas in own words, short
  hex excerpts and hashes. Work order: RE → spec in own words → code from the spec → comparison test.
- **CI:** only tests that need no game data, plus a guard that rejects game files. **Tests that need the original
  game data run on the owner's PC** (headless DOSBox in the background, or Windows Sandbox), **never on the
  self-hosted runner VMs**, which stay dedicated to CI (owner, 2026-12-13); one command starts them locally.

## Reasons

- Only routine- and turn-level comparison finds the small rule differences that players of a 30-year-old game notice.
- MOO2's turn structure makes whole-state comparison after each turn natural.

## Consequences

- Milestone M1 builds the 32-bit oracle, the turn comparison and the seed control before rule code is written.
- A parity list (blocker / should / accepted) is kept from the first comparison on and closed for 1.0.

## Open questions for the owner

None: decided 2026-12-13, game-data suites run on the owner's PC only.
