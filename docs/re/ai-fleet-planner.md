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

*Verified (oracle) 2026-12-17*: `ai_defence_moves` 0xD9F85 and its callees against `ai_fleet_defence.py`
(`check_ai_fleet_defence.py`, 800 random variations of 4 saves after the real data pass, every branch reached, 0
mismatches; C++ `ai_fleet_defence.cpp`, data-gated `ai_fleet_defence_parity_test.cpp` equal on 30 cases). Planner step 7,
once per AI empire `p`. Everything works on a ten-turn horizon (turns 0..9).

**Threat records** (one per threatened star, the original's 0x3F-byte record: star, a 16-bit mask, the first turn, ten
u32 threat values, per empire a flag and its first turn). Stars from the last down; only stars colonised by `p` (star
+0x38 bit `p`). Per other empire `e` (last first): skipped unless the en-route table has `e` at the star by turn 9
(`enroute[star][e][9]`) and `e` is either en route there already at turn 0 or visible there (`visible[star][e]`). The
first turn `t` with an en-route entry; mask bit `e`, record first turn = min, flag and `t` for `e`, and for every turn
from `t` on the threat adds `at_star[star][e][p][turn]` (u32, wrapping). After all empires, every turn from the record's
first turn on with threat 0 gets 1.
Monsters: every ship with owner 8 or more and the byte +0x14 set that is in orbit (mode 0) of or flying to (mode 1:
place - 500, mode 2: place - 1000) a star colonised by `p` adds its strength against `p` (0x5EF17, live) to the entry
[star][owner - 8]; a sum of 0 becomes 1. The entry's turn starts at 0 and only a smaller remaining trip time could lower
it, so it stays 0 (quirk: a monster on its way counts as already there). Then per class 6..0 and star (last first) with
an entry: mask bit 8 + class, first turn = min(first, 0), the strength is added from the first turn on.
With at least one record the assignment below runs; the empire is *weak* when its info word +6 (colonised stars) is 3 or
less.

**Defenders** (0xD99D8): the ship list of the data pass from the end; ships of `p` that may be ordered (0xFF6BE) with
mission (+0x7F) 0, 2, 3, 5 or 7, and ships that may not be ordered when their destination star has a record.

**Stars given up** (0xD983F, once, records from the last): a record is hopeless when in every turn the summed threat of
its flagged empires (`at_star[star][e][p][turn]`) is at least the smallest strength `p` can bring there against one of
them (`reach[star][p][e][turn]`; no flagged empire, i.e. monsters only, is never hopeless). A hopeless record is removed
(the later ones move up) and its star gets all ten star marks, except when the empire is weak and it is the only record
left.

**Assignment rounds** (0xD9A7E). Each round: every defender (in list order from the end) looks at every record (from the
last): its strength there (0xD7F34: the smallest of its table strengths against the record's empires, the nebula table at
a nebula star, and of its live strengths against the record's monster classes; 0x7FFF for none) and its travel turns
(at a star: 0xD3576 from that star with the first hop; in flight or with a fresh order: 0xD383F, the per ship cache of
the best intermediate star). Turns of 10 or more do not count. The record with the fewest turns wins; on equal turns the
first turn from there on where either record has a threat decides: the new record wins when the old one has none there,
or when its assigned / threat share is smaller (0xFEB70, an exact fraction comparison). The winner's assigned strength
gets the defender's strength (as a signed 16-bit value) from its arrival turn on.
Then per record (from the last): it is *covered* in a turn with a threat (or when even turn 9 has none) where the
assigned strength is at least the threat; the first such turn is `first_cover`, and `need` is the first covered turn
where assigned > 4 x (threat + 2) (10 when none). A record never covered makes the round fail unless the empire is weak;
a failed round drops the **last** record (not necessarily the uncovered one) and starts again.

**Moves** (after the first round that does not fail): per defender with a chosen star whose first hop is known and that
may be ordered: plan the trip to the first hop; it goes only when its arrival turn (trip +4) is at most `need`. Then
mission 5. A defender that would arrive before `first_cover` stays: one parked at a star (mode 0) gets no order, one with
a fresh order (mode 2) is stopped at the star it stands on (place = that star, mode 0), one in flight (mode 1) is still
redirected. Every other defender gets the move order (0xFFD08) and the fleet index entry of its present star is cleared.

**Quirks and original bugs** (kept in Classic):
- *Undefined value*: for a record that is never covered while the empire is weak, `first_cover` is not written and the
  moves read a stack byte some earlier routine left there. Emulated planner runs show mostly 0, sometimes small positive
  values (a positive value larger than the trip's turns keeps a parked defender home). The model and the C++ port take
  0xFF (the defenders go, as with 0); the oracle check hands the real stack bytes to the model.
- A defender between stars (no star at its position) clears fleet index entry -1 of its empire, which is the previous
  empire's last entry; for empire 0 the original writes two bytes in front of the table (left out in model and port).
- The rounds drop the last record, not the uncovered one; monsters on their way count from turn 0.
- The star index the planner passes to 0xD9A7E is not used there; 0xD99D8 gets it through the unchanged register.

C++: `AiFleets::defence` and its helpers in `src/sim/src/ai_fleet_defence.cpp` (own port of 0xD3576 and 0xD383F on the
fleet tables; live strengths through `Ai::live_strength`, which writes the strategic equipment back like the original).

## 6. Invasion plan, transports, idle fleets, gathering

## 7. Monsters

## 8. C++ port and checks
