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
| research routines 0xE1E96..0xE4535 (field cost, chance, turns left, may-get, chain advance, reveal, gain, complete, per-turn check) | `research.py`, `check_research.py` | 6 seeds x 5000 random player records (random field/app states, Creative/Uncreative, options, negative and huge RP, special and repeatable fields): whole 0xEA9 record and RNG state equal (2026-12-15); the recalculation routines are replaced by RET in the emulator only |
| AI research choice 0xfd335 (+ start-of-turn wrapper 0xdc288, value routine 0xfc845, best-tier helpers 0xfc7ac / 0xfd199 / 0xfd219) | `research.py` (`ai_choose_target_app`, `ai_select_target`, `tech_value`, `rival_tiers`), `check_research_ai.py` | 6 seeds x 5000 cases (1..5 random players; random states, races, personality, selectors, race picks, difficulty, stardate, options; about 300 cases per seed with the repeatable-field fallback): value of one app, the 12 globals, the choice (result + RNG state), whole records and the wrapper equal (2026-12-15); cases the model rejects (no weight at any limit, about 6 %) were confirmed to never return in the original; negative control `--control` (two rule values changed) fails as expected |
| 50 combat routines (`check_combat.py`, #71) | `combat.py`: beam fire, ship damage chain, shields, speed, attack/defence, initiative, missiles, turn effects, retreat, auto-resolve volleys; 18 checks x 10,000 random states | 0 mismatches in results and every written byte (2026-12-14); table in [`combat.md`](combat.md) |
| colony pass 0xe2b31 and its steps (per-colony step 0xe1d59, food shipping 0xdf8f0, growth 0xe1839, specialty 0xe1e1f) | `economy.py` via `check_economy.py`: saves loaded like the original's load routine (`save_state.py`) plus random variations of every input (#68) | stage colony 15,003 cases, growth 9,003, whole pass 8,005: every byte of the colony and player tables equal (2026-12-14); whole pass again with the model's own officer upkeep (2026-12-15) |
| officer hire cost 0x97a2d, upkeep 0x94a9d, famous-hero bonus 0x9488f | `economy.py` (`--stage officer`): random leader tables (owner, state, experience, skills, hire value) and picks, every (player, leader) pair | 903 random tables, 0 mismatches; changing a constant fails 98 of 101 (2026-12-15, #78) |
| turn application of one colony 0xe3f6e (pop growth 0xe2dca, integration 0xe3456, ground forces 0xe3616, empty colony 0xe3e9a, production 0xe36df) | `economy.py` (`--stage apply`, `--stage production`): fixed generator state per case, whole colony and player tables and the generator state compared; effect routines stubbed (messages, building changes, queue editing, autobuilder, spy), the model lists them as effects | apply 1,800+ cases, production 2,500+ cases, all equal; negative controls fail 16 / 34 cases (2026-12-15, #78) |
| 11 more combat routines (#82): auto-resolve round loop 0x40410..0x40648 and colony damage 0x423f6, planet slot damage 0x3a3c3 / 0x3a6ca, point defence 0x36c9c / 0x36ed1 / 0x37173, ship turn start 0x42b70, energy discharge 0x3b077, auto-resolve loader 0x416cf / 0x42371 | `combat.py`, `check_combat.py` (checks `auto_rounds`, `planet`, `point_defence`, `turn_start`, `energy`, `load_side`) | 10,000 random states each: results, every byte of the ship / missile / player / auto-resolve blocks, the extra globals the routines write, the random state and the call lists of the replaced callees equal (2026-12-15); model mutations caught |
| diplomacy routines (#90): relation event 0x4e3b5 (+ 0x4ea03), treaty changes 0x51078 / 0x524fb / 0x5138e / 0x519ac / 0x5175b / 0x51c02 / 0x52049 / 0x5232e, refusal cost 0x524c3, pending actions 0x1ffed, answer score 0x53146, turn steps 0x5090c / 0x50dac / 0x4dd6b / 0x4dab2 / 0x277cf, new-game init 0x4d78e, 14 value helpers (0x50028 .. 0x5265e) | `diplomacy.py`, `check_diplomacy.py` | 31 checks x 3,000 random tables (eight 0xEA9-byte records, random bytes biased to the tested values, random counts, stardate, difficulty, mode, random state): whole table, registers and random state equal (2026-12-15); the change notices (0x1fef5), the officer bonus (0xe5e09) and the near-colony search (0xdbcc8) are replaced by stand-ins in emulator and model; negative control `--control` fails; table in [`diplomacy.md`](diplomacy.md) |
| combat part 3 (#89): leader fleet bonuses 0x40034, special weapon dispatch 0x3a82f (effects off), fighter bomb 0x3ac20 and beam 0x3ad57, auto-resolve weapon 38 0x4213b | `combat.py` (`check_combat.py --only leaders`, `special_weapons`, `fighters`) | 10,000 cases each, 0 mismatches, mutations caught; one played battle reproduced byte for byte from captured records (`combat_hook.py`, `combat_spot.py`) |
| fighter branch of the stack resolver 0x3d2df (+ reload of a stack aimed at its launcher, weakest-shield helper 0x3db8f), ship fire loop 0x38b5e, slot / range / legal-target routines 0x4584c, 0x39f1d, 0x389e8, 0x3a7aa (#89 part 3b) | `combat.py`, `check_combat.py` (checks `fighter_volley`, `fire_ship`, `fire_rules`) | 5,000 random states each (results, every byte of the ship / missile / player blocks, the extra globals, the random state, the call lists of the replaced callees incl. capture 0x37da8, launch, beam, special weapon, destruction); model mutations (cloak, reload, shots, tie-break of the weakest shield, range limits, legality) caught (2026-12-15) |
| diplomacy AI initiative (#101): event reaction 0x252d5, scare events 0x25c7c, AI-AI treaties 0x2552d, alliance cascade / clean-up 0x25ad2 / 0x25bc6, war planner 0x25df1, peace ending 0x2670a, message chooser 0x4eb06 with 0x4f0dc / 0x4f59b / 0x4fe25 / 0x2689d / 0x4fd30 | `diplomacy_ai.py`, `check_diplomacy_ai.py` | 3,000 random tables per routine in two passes (real generator, and a biased stand-in generator in emulator and model that reaches rare gates and threshold edges; the draw arguments are compared too): whole table, registers, random state and the calls of the stand-ins (partner choice 0x27a3d, war talk 0x4f694, wishes 0x501ca, offer assembly 0x4f93b, offer queue 0x54cc0, the personality call of the war planner) equal (2026-12-15); negative control fails; mutation of the war planner's constants caught except the score constants of one branch (thin margin); live cases (alliance clean-up, certain war target, peace ending) in [`diplomacy.md`](diplomacy.md) section 6 |

**Finding:** the original divides `0xFFFFFFFF` by `n` before it tests `n`, so `rnd(0)` raises a divide error (#DE) and
never returns 1; the "n = 0 returns 1" rule in `moo2rng.py` and `rng.hpp` is our own safe choice, not the original's
behaviour (no known caller passes 0). The state is untouched by the fault.

**Isolating a routine (#71):** `Oracle.alloc(size)` maps zeroed heap blocks for tables reached through pointers
(the combat ship array, stacks, players, leaders); `Oracle.replace(addr, fn, ret_pop)` runs a Python stand-in instead of
a callee (emulator memory only, the EXE is untouched), so geometry, planet damage, tech lookups and animations do not
need their own setup. The same stand-in is plugged into the model, so the check still compares the routine itself. A stand-in may answer
in several registers (`return {"ecx": v}`), and `Oracle.run(start, until)` runs the middle of a routine (the auto-resolve
round loop of 0x40148) on a fresh frame, so a loop inside a large routine can be checked without its set-up and clean-up.

## Adding a check

See the README section "Adding a routine check". Keep each check as a script next to `check_rnd.py`, make it print
the counts and exit non-zero on a mismatch, and add a row to the table above.
