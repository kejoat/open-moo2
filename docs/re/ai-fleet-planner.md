# AI fleet planner (#192)

What the classic AI does with its ships every turn: turn step 14 (`ai_fleet_pass`, after the empire building planner of
step 13 and before the settling pass of step 15) gives every computer empire's fleets their missions (attack and
invasion, colony ships with escorts, defence of threatened stars, transports, idle fleets, gathering) as movement
orders, then moves the monsters. The tables it reads come from the AI data pass of step 5 ([`ai-colonies.md`](ai-colonies.md)
6a; the parts only the fleet planner reads are in section 2 here). Status marks: *verified (oracle)* = the original routine
and the model compared on random variations of real saves in the routine oracle, *static* = read in the disassembly only.

Models: [`original/tools/ai_fleets.py`](../../original/tools/ai_fleets.py) (pass, planner order, shared state) and its parts
`ai_fleet_data.py`, `ai_fleet_attack.py`, `ai_fleet_colony.py`, `ai_fleet_defence.py`, `ai_fleet_misc.py`. Checks:
`original/tools/oracle/check_ai_fleet*.py` on the shared set-up `oracle/fleet_harness.py` (the original's whole data pass
runs for real in the emulator, then one planner routine on both sides; every game table, the planner tables and the
generator state are compared). C++: `src/sim/include/openmoo2/sim/ai_fleets.hpp`, `src/sim/src/ai_fleet*.cpp`.

## 1. The pass and the planner order

The pass visits every empire, **highest index first**, whose personality byte (+0x28) is not 100 (human) and whose
drive counter (+0x5A0) is not 0; an empire without the pick byte +0x8BC is skipped while the event of slot 9 runs. Per
empire (`ai_fleet_planner`) in this order:

| # | What | Section |
|---|---|---|
| 1 | the colonisable planets inside the extended range (free, kind 3) with their neighbourhood worth, sorted by worth | 4 |
| 2 | star marks: every star colonised by an empire the planner treats as an enemy (player +0x80E + k) gets all ten turn marks | 6 |
| 3 | monster marks: per star the owner of a monster in orbit | 6 |
| 4 | planets already claimed (colony ships on the way, outpost bases queued) leave the list | 4 |
| 5 | invasion plan (target planet player +0x7C7, owner +0x7CA): the fleet at the staging star goes; war is declared when due | 6 |
| 6 | attack missions, kind 6 (with the bonus argument 2) | 3 |
| 7 | defence of threatened stars | 5 |
| 8 | attack missions, kind 1 (2) | 3 |
| 9 | colony ships | 4 |
| 10 | attack missions, kind 2 (2), then kinds 6, 1, 2 (0) | 3 |
| 11 | transports | 6 |
| 12 | idle fleets | 6 |
| 13 | gathering, when the empire info word +0x18 equals +0x0A or the difficulty is 0 | 6 |

After all empires the monsters move (section 7).

## 2. Data pass tables the planner reads

## 3. Attack missions

## 4. Colony ships

## 5. Defence

## 6. Invasion plan, transports, idle fleets, gathering

## 7. Monsters

## 8. C++ port and checks
