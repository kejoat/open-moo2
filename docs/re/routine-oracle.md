# Routine oracle (#46)

`original/tools/oracle/` runs single routines of the 1.31 `ORION2.EXE` in the Unicorn emulator and compares them with
our ports. Usage and API: [`original/tools/oracle/README.md`](../../original/tools/oracle/README.md).

## How it maps the program (verified 2026-12-13, 1.31 EN)

- LE objects from the EXE's own object table: object 1 (code) at 0x10000, size 0x158695; object 2 (data + bss) at
  0x170000, size 0x5DCD0. Linear addresses equal the Ghidra addresses, so `labels.csv` addresses are used unchanged.
- All 51,363 fixup records are applied (none skipped). The routines run at the same addresses as in Ghidra, so
  absolute data references (`[0x1B1E34]`) hit the right place without any rebasing.
- Flat model: no segment registers, no DOS/4G, no interrupts. A stack check at routine entry works with the fresh stack.

## Checks done

| Routine | Against | Result |
|---|---|---|
| `rng_rnd` 0x1247A0 | `moo2rng.py` (20,162 (state, n) pairs: 8 edge states x all edge n incl. 0, 1, every power of two and 0xFFFFFFFF, plus 20,000 seeded random) and the C++ vectors `tests/sim/rng_vectors.hpp` (119 sequences, 1,428 draws) | all results and all new states equal |
| colony pass 0xe2b31 and its steps (per-colony step 0xe1d59, food shipping 0xdf8f0, growth 0xe1839, specialty 0xe1e1f) | `economy.py` via `check_economy.py`: saves loaded like the original's load routine (`save_state.py`) plus random variations of every input (#68) | stage colony 15,003 cases, growth 9,003, whole pass 8,005: every byte of the colony and player tables equal (2026-12-14); whole pass again with the model's own officer upkeep (2026-12-15) |
| officer hire cost 0x97a2d, upkeep 0x94a9d, famous-hero bonus 0x9488f | `economy.py` (`--stage officer`): random leader tables (owner, state, experience, skills, hire value) and picks, every (player, leader) pair | 903 random tables, 0 mismatches; changing a constant fails 98 of 101 (2026-12-15, #78) |
| turn application of one colony 0xe3f6e (pop growth 0xe2dca, integration 0xe3456, ground forces 0xe3616, empty colony 0xe3e9a, production 0xe36df) | `economy.py` (`--stage apply`, `--stage production`): fixed generator state per case, whole colony and player tables and the generator state compared; effect routines stubbed (messages, building changes, queue editing, autobuilder, spy), the model lists them as effects | apply 1,800+ cases, production 2,500+ cases, all equal; negative controls fail 16 / 34 cases (2026-12-15, #78) |


**Finding:** the original divides `0xFFFFFFFF` by `n` before it tests `n`, so `rnd(0)` raises a divide error (#DE) and
never returns 1; the "n = 0 returns 1" rule in `moo2rng.py` and `rng.hpp` is our own safe choice, not the original's
behaviour (no known caller passes 0). The state is untouched by the fault.

## Adding a check

See the README section "Adding a routine check". Keep each check as a script next to `check_rnd.py`, make it print
the counts and exit non-zero on a mismatch, and add a row to the table above.
