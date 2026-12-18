# Parity testing: how the remake is compared with the original

Every rule the remake ports is checked against the running original, in four ways. All three need the player's own data
and reference cases made from it, so the tests are **data-gated** (tag `[data]`): without the environment variables they
skip themselves, and no CI machine has the data. The owner's PC runs them all with
[`original/tools/reference_suite.py`](../tools/reference-suite.md) before every merge to `main` (issue #230).

| Kind | What the reference is | Examples (variable) |
|---|---|---|
| Model cases | a Python model (`original/tools/*.py`) that was proven equal to the original's routine in the routine oracle ([`routine-oracle.md`](routine-oracle.md)) runs on the player's saves; the case file holds its result | `OPENMOO2_ECONOMY_CASES`, `_AI_CASES`, `_RESEARCH_CASES`, `_DIPLOMACY_CASES`, `_LEADERS_CASES`, `_MOVEMENT_CASES`, `_DESIGN_CASES`, `_GALAXY_CASES`, `_NEWGAME_SIM_CASES`, the fleet planner cases |
| Oracle cases | the original's own code run in the oracle (Unicorn): battles, set-up and end of tactical fights, the turn step by step | `OPENMOO2_BATTLE_CASES`, `_TACTICAL_SETUP_CASES`, `_TACTICAL_ORDERS`, `_TACTICAL_BATTLES`, `_COMBAT_BATTLES`, `_TURN_STEPS`, `_TURN_PAIRS` |
| Captures | pictures of the running original (DOSBox) that the remake's screens must equal pixel by pixel, apart from marked regions | every `*_CASES` of `tests/ui` and `tests/viewer` |
| Orders | the same orders on the same save, the records compared after the original executed them | `OPENMOO2_ORDER_CASES`, `_COLONISE_CASES`, `_DIPLOMACY_ORDER_CASES` |

Plus the formats against the installed game (`MOO2_LBX_DIR`, `MOO2_SAVE_DIR`, digests of pictures and texts, decoded video
frames) and the importer on the installed editions.

## Rules for references

- A reference is made once by a tool in `original/tools` from the original and copied to `local/refs` (git-ignored; the
  README there records tool, command, commit and number of cases per variable). Cases are never edited by hand.
- A failing case is either **outdated** (made by an older tool version: make it again with the current tool) or a **real
  difference** (the remake is wrong). Never change a reference or a test just to make it pass; write the difference down
  with the steps to reproduce it.
- A new data-gated test reads its variables, and `original/tools/tests/test_reference_suite.py` fails until the variable is
  in the table `original/tools/reference_suite.json` (or is excluded there with a reason).
- Skips are never silent: the suite lists every skip with its reason, and a skip that is not allowed fails the run.
