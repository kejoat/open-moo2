# Bugs of the 1.31 original and how Classic treats them (issues #166, #167)

Status 2026-12-19. Owner rule (2026-12-15, ADR 0006): **Classic with the bug-fix menu on "None" behaves exactly like the
original 1.31, bugs included** (endless loops, undefined values, out-of-range reads); every unintended bug gets a
`fix.<area>.<name>` option in Classic's bug-fix menu and in Remake.

**This file is the research** (what the original does, evidence, addresses). **The decision** about each fault (what is
right and why, what our repair does, defaults, history, also of switches that are gone) stands only in the register
[`website/src/data/fixes.json`](../../website/src/data/fixes.json), whose field `ref` is the ID used here; rules:
[`fix-register.md`](../design/fix-register.md). A new row here needs an entry there.

Sources: the RE documents of this folder (each row names its source), `fixes-140b23.md` (what 1.40b23 changes),
`community-patches.md` section 4 (community catalogue; only entries verified or re-read here are listed, in own words),
the ports' fault counters and loop guards (`src/sim`). **Marks:** *verified* = seen in the running original (headless
DOSBox) or by the routine oracle; *static* = read in the code only (Ghidra); *hypothesis* = guess. No game texts, no
original names (own labels from `labels.csv`).

## 1. Endless-loop policy (issue #166)

The original has loops it never leaves in some states. A remake must not freeze its window, so:

1. **Only loops the original itself cannot leave get a guard**; a guard never changes the result of a state the original
   finishes (the limit is far above any real pass count).
2. **One tool:** `core::LoopGuard` (`src/core/include/openmoo2/core/loop_guard.hpp`): `step()` counts a pass, returns
   false once the limit is passed and logs **one** warning (`core.loop`, site name, limit). The caller leaves through
   its existing failure path (error value, `nullopt`, failed turn step); the game state after that is unspecified.
3. **Classic "None" therefore differs from the original only by "reports an error instead of hanging"** at these
   sites. The hang itself is not reproduced (a frozen window is not a behaviour worth keeping, and the tests could not
   observe it). Modern and every Classic with the `fix.*` option on do the sensible thing instead (see the rows).
4. **Undefined or out-of-range reads** are not loops: they use a fault counter (`Combat::faults()`,
   `RecordTable::faults()`, `ShipDesign::faults_`) and a **deterministic stand-in** (0, or the neighbouring record where
   the original reads a record just outside a table, `record_table.hpp`), documented per row. A valid game state never
   raises a counter.
5. The generator loops (galaxy) end as an error value (`GenError`) for odd rule values; same policy.

Guards in the code (all log through `LoopGuard` since this change; limit = passes):

| Site (file, site name) | Limit | On trip |
|---|---|---|
| `research.cpp` `research.field_chain` | 76 (fields + 1) | `advance_chain` returns false, turn step fails |
| `research.cpp` `research.ai_pick_limit` | 80 passes of the limit widening | AI pick returns `nullopt`, turn step fails |
| `movement_trip.cpp` `movement.trip`, `movement.ship_trip` | 100000 steps | trip planner `nullopt` / false, turn step fails |
| `ship_design.cpp` `ship_design.mini_chain` | 1000 | loop ends, `faults_` + 1 |
| `ai_colonies.cpp` `ai.colonies` (5 job loops) | 1000000 | the loop ends (the AI step goes on) |
| `galaxy_generator.cpp` `galaxy.lane_test`, `galaxy.home_reach` | 100000 / 10001 | `GenError` |
| `galaxy_generator.cpp` draw limit (`kDrawLimit`, 50 million draws) | - | `GenError` (counts draws, not a loop) |
| `tactical_end.cpp` `combat.unload_drive` | 65536 (every value of the drive word) | the ship keeps the drive it had, a turn note |
| `combat_missile.cpp` stack hit loop (fault counter instead, same effect; `Combat::stack_hits` gives no 0 since #871) | - | fault, loop ends |
| `tactical_play.cpp` fire loop of a slot (L11, no counter: a special weapon that did nothing and kept its shots) | 1 | the shots are used up, one warning, the battle goes on |

## 2. Inventory

Columns: **Where** (own label or area), **Original does**, **Mark**, **Classic None** (how the remake reproduces it),
**Fix option** (its entry in the register).

### 2.1 Endless loops (hang)

| ID | Where | Original does | Mark | Classic None | Fix option |
|---|---|---|---|---|---|
| L1 | research chain walk (`research.md` 3.2) | A chain through field 0x4A (a self-loop nothing reaches) or field 0 loops for ever; no real chain does. Field 0 is reached when the random event that completes a research field (slot 18) hits an **empire without a research target**, which only a human who never chose one can be: the turn never ends | static; the event case in the oracle (7 of 35 long games, 2026-12-23) | guard `research.field_chain`: error instead of hang | `fix.research.chain_self_loop` (stop the walk) |
| L2 | AI research target pick (`research.md` 4) | With no finishable tech at any limit the limit widens for ever | static | guard `research.ai_pick_limit`: error | `fix.research.ai_pick_nothing_finishable` (AI picks nothing) |
| L3 | movement trip planner and ship ETA loop (`fleet-movement.md`, #139) | The step loop never reaches the destination if a step cannot get closer (nebula / lane rules with odd data); never seen in play | static (model) | guards `movement.trip` / `movement.ship_trip`: error | none needed: no state of a game reaches it (2.4) |
| L4 | ship design miniaturization chain (#148) | The chain follows field links; field 0x4A points to itself, so the question for a technology of it never returns **when the field itself is marked as done**. No game marks it: the original's own gain of all eight technologies leaves it at 0, and the level is 0 then | verified (oracle, 2026-12-24) | guard `ship_design.mini_chain`: loop ends, fault + 1 | `fix.design.miniaturization_loop` |
| L5 | AI colony job loops (#140, #654: blockaded colony, 0xD61E7; `ai-colonies.md`) | Five loops that move pops between farm / work / science until the colony is balanced; no iteration limit. **The loop of the blockaded colony is reached in play:** a conquered colony that rises for its old empire (step 38, after the last economy pass) keeps the conqueror's food per farmer (+0xDD) with 0 fields (+0xE0). When that empire is blockaded there and does not know technology 0x1D (the only source of food on a world without natural food), step 13 of the next turn looks for farmers for ever | **verified** (oracle: two whole turns in a row without a change in between, 8 of 600 starts; running original: the second of two ordinary turns never ends; both 2026-12-24); the other four loops: never met | the loop ends at once in **both modes**: with no field left everybody works (#879); the guard `ai.colonies` (1e6 passes) stays for the other four | none: the original has no result there that a switch could bring back |
| L6 | galaxy generator lane test and home-reach loop (`galaxy-generator.md`) | Two stars at the same spot (lane test) or a star that cannot move closer to the home star never end | hypothesis | `GenError` | none needed: no state of a game reaches it (2.4) |
| L7 | combat, missile / beam hit loop on a stack (`combat.md` 4, 7d, 13) and the computer's rating of a stack (0x29f1b) | a stack whose units have 0 hit points never leaves the damage loop; the rating divides by the hit points, so the game crashes. Fighters (weapons 28 to 31) take their hit points from the armour of the side their **launcher belongs to now**; for the monsters' sides 10 to 14 that is -100 %, so 0. A side-11 monster that takes over a ship whose fighters are still flying leads there: a beam at them hangs the game, and a computer or AUTO ship that rates them stops it with a division by zero. It rates the bombers (29, 30) only when player 2 fought an earlier battle of the session (the leftover of Q16); weapon 28 cannot be launched at monsters at all (0x389e8). The monster takes only ships without marines, and every warship starts with some: not reached in 240 battles with normal crews | oracle (2026-12-24, #650: the original's take-over, then the next ship's turn: division at 0x29fd3; one beam: endless at 0x3a11e; without the take-over both return) | repaired in every mode (#871, `Combat::stack_hits`): where the launcher's side gives 0 hit points, the fighters keep the armour of the side that launched them (the plainest armour when a monster's side launched them); the battle goes on | none needed: only where the original crashes or hangs |
| L8 | combat, stack following itself (`combat.md` 7e) | A stack whose target is itself never returns from the move routine | static | not guarded | none needed: no state of a game reaches it (2.4) |
| L9 | tactical combat, the computer player's fire loop (`tactical-ai.md` 4) | a fire target that is dead but not removed (only an invented state, a ship dead from the start, has one) is chosen again and again and the slot loop never ends | static (model on invented states) | guard: the battle stops (`unsupported`) after 10000 passes | none needed |
| L10 | tactical combat, end of a battle (0x4B9E1, `tactical-ai.md` 13) | the drive of every ship that goes back into its campaign record gets one point after the other until the ship has a combat speed; there is no limit. A ship without any speed hangs the game: (a) combat speed 0 in the ship record (+0x60): every ship built with Tactical Combat **off** has it, so only a save whose option was switched afterwards gets here; (b) a ship that a holding beam of a **later** record still holds: only a battle that ends by the round limit (after round 50) with both ships alive leaves that state, so it is possible but very rare in play; (c) a ship without a drive of the **defender's** side that survives (2026-12-24, #650): a race with the fast-ships trait has 2 parsecs a turn without a drive, so with the first fuel cells known its ships are in the build list before the first drive is; an attacker's ship of that kind gets there too (oracle: 2 of 16 battles), by reading when it is captured in the battle. Not causes: a destroyed drive (its points rise), a ship in a black hole (cleared just before), a captured ship (the capture lets the beams go) | (a) static + oracle (2026-12-18: the original's routine runs for ever there on a battle of such a save); (b) static; (c) **verified** (DOSBox and oracle, 2026-12-24: the drive points count up without end, with a drive the battle ends; the build list with and without the trait) | guard `combat.unload_drive` (65536 passes = every value of the word): the ship keeps its drive as it was, a turn note names it | `fix.combat.immobile_ship_end` (the beams let go, a ship without speed keeps its drive, no warning); for (c) also `fix.combat.fast_ships_without_drive` (Q21), with it the ship has a speed |
| L11 | tactical combat, the fire loop with weapon 33 (0x38b5e, 0x3a82f; #650) | the computer picks a stack by the side its launcher belongs to **now**; weapon 33 refuses a stack whose **owner** is its own side and keeps its shots, and the loop asks it again for ever. Reached when the launcher of a missile or fighter was captured while it flies; the buttons, AUTO too, are never looked at again | **verified** (DOSBox and oracle, 2026-12-24: 60 seconds in the loop, shots and missiles unchanged; with the launcher not captured the battle goes on) | guard: the shots are used up, one warning | none needed (the guard in both modes) |
| L12 | tactical combat, a small ship of the attacker retreats from the leftmost column (0x32d94; #650) | the ship is drawn cut off at the middle of the flash. The flash is kept on the screen, so for hull classes 0 (and 1, 2) at column 0 the left limit (37) lies right of the right one (23, 33), and the clipped blitter copies rows of negative length through the memory: the game freezes | **verified** (DOSBox and oracle, 2026-12-24: 40 seconds in the copy loop 0x148612; one column further right the ship leaves) | not reproduced: the drawing keeps to the screen, the ship leaves | none needed |
| L13 | tactical combat, a ship that holds or is held by a holding beam (weapon 0x27) flies over the top edge of the view (0x3ee0f, 0x130098; #650) | with such a beam the flight draws the whole picture anew (`combat_screen_draw`), which leaves the clipping switched off; the flying ship is then drawn unclipped, over the top edge in front of the page, into the list of changed rows (0x1b38c0). The next copy to the display takes a negative length from it and overwrites the memory | oracle with the original's drawing (2026-12-24: hull classes 0 and 3; without a beam, inside the view and over the side edges fine; 10 of 76 battles with such beams played with AUTO from places drawn at random). A person's own flight ends inside the view and does not reach it | not reproduced: the drawing keeps to the screen | none needed |

**Where the remake's own battle can stop** (`TacticalBattle::unsupported`, #871). On the screen the battle then closes and the turn decides it
without the screen; a warning goes into the log and a turn note names the star. Checked 2026-12-24 by reading every place:

| Place | How a battle gets there |
|---|---|
| hit points 0 of a stack (rating, beam, blast) | a monster takes a ship whose fighters fly, or such a ship launches bombers or shuttles; **repaired** in every mode (L7) |
| rating of a stack numbered 210 to 299 | more than 210 stacks fly at once: possible in a very large battle, and only in Classic without `fix.combat.out_of_range_reads`; **repaired** in every mode: nothing is read there |
| stack weapon without hit points or damage | never: all twelve weapons that make stacks have both |
| a role outside 0..2, a facing outside 0..15 | never: both come from routines that give no other value, orders are checked first |
| network battle | never: the set-up always clears the word |
| colony hits without a colony table | never in a game; only in a battle opened from a state file (development) |
| a governor on a ship | never: a governor's place is a star |
| endless fire loop | none known: L9 needs a target that is dead and not removed, L11 is repaired |
| endless ship turn, side turn, turn order, stack flight | none known: each pass uses up move points, list entries or fuel; safety nets |
| the battle does not end | never: the winner check ends it after round 50 |
| set-up without attackers or without a defender | never: the turn asks for a battle only with both |

**Player reports about battles that crash or never end, checked (#650, 2026-12-24).** "oracle*" = with the original's own drawing.

| Report | Result | How |
|---|---|---|
| a small ship retreats at the left edge | confirmed: L12 | DOSBox; the way there played in the oracle |
| fighters strike near the corner of the target | not seen | oracle*, 410 attacks with weapons 28 to 31, most of them round the top left corner |
| a monster captured a ship whose fighters or missiles fly | open: the crash is there for the bombers (L7), but no battle with normal crews reached it | oracle: 160 of 160 battles with ships without marines, 0 of 240 with the marines of their class (no ship was taken) |
| a ship moves while holding beams hold | confirmed: L13, for ships of the computer or on AUTO | oracle*, also in played battles |
| self-destruct without a drive, or of an orbital base | not seen | oracle*, 16 cases |
| ships without a drive of a race with the fast-ships trait | confirmed: Q21, and L10 (c) | DOSBox, oracle |
| damage at a nearly destroyed drive, nothing else left | not seen | oracle, 6000 random hits |
| a ship gets slower while it moves | not seen | oracle*, 48 flights, initiative on and off |
| the vortex weapon destroys a ship, initiative off | not seen | oracle*, 18 cases |
| two exploding ships destroy each other again and again | not so: a ship is removed during its own explosion, before its blast counts | oracle*, 12 cases |
| a ship on AUTO does nothing, AUTO cannot be switched off | no cause of its own found besides L11 | oracle, 1196 turns, 1920 random battles |
| the computer aims at a missile of a captured ship | confirmed: L11 | DOSBox; oracle, 12 of 160 battles played from their first round |
| a beam hits the undefended home of side 8 | not seen | oracle*, 72 shots |

### 2.2 Undefined values, stack leftovers, out-of-range reads

| ID | Where | Original does | Mark | Classic None | Fix option |
|---|---|---|---|---|---|
| U1 | star popup, fleet tooltip, **plural colony ship line** (#138, #167, section 3) | passes no count to the formatter; prints the first four bytes of the line buffer as a number | **verified** (2026-12-15 captures, exact values 2026-12-16) | **exact**: `ui::stack_leftover_count(previous line)` | `fix.popup.colony_ship_count` (real count) |
| U2 | combat ship fire loop (`combat.md` 13) | Returns an unset local when no weapon slot held a weapon (whatever the stack held) | static | port returns its fixed result (0 = nothing fired); the stack value is unknowable | none needed: no state of a game reaches it (2.4) |
| U3 | combat player-record reads with owner -1 / 255 (fighter speed and attack, auto-resolve loader, colony defence damaging record -1; `combat.md` 13) | read the record just before the player or ship table. The one case play can reach: in a quick battle the colony's big battery (building 0x2A) looks for the enemy with the most hit points left; when **every** attacker came with at least as much damage as this battle gives it hit points (worn out in an earlier battle), there is none (-1) and its four hits go to the 12 bytes before the table, the header of the memory block | static + oracle (2026-12-19) | the four hits are lost without a draw and the battle goes on (until 2026-12-19 the port ended the battle there, which was wrong); the other reads: `fault()`, `RecordTable` returns the neighbouring record bytes | `fix.combat.out_of_range_reads` (the hits strike the next living attacker) |
| U4 | combat crew level above 4, defensive-fire divide by 9 - (range + 2) / 3 (zero for range bytes 25..27), raid divide by internal space 0, picture pointer for kinds above 4 (`combat.md` 7d, 13) | read past a table / divide fault; all unreachable with valid data | static | fault counter, result 0 | none needed: no state of a game reaches it (2.4) |
| U5 | random events, victim picker (`events.md` 4) | With no empire in the population range it removes a stale entry (uninitialised stack value) | static (oracle checked the avoided case) | the port's check avoids it; deterministic "no event" | none needed: no state of a game reaches it (2.4) |
| U6 | council vote, candidate bytes (`council.md` 3) | keep the previous value when nobody qualifies as second candidate; uninitialised at the first meeting | static | stand-in 0 (first meeting) | none needed: no state of a game reaches it (2.4) |
| U7 | galaxy generator, nebula kind repeat check (`galaxy-generator.md` step 2) | reads an uninitialised array, in practice never rejects | static | never rejects (kinds may repeat) | `fix.galaxy.nebula_kind_repeat` (a kind that is taken is drawn again) |
| U8 | espionage counters (`espionage.md`) | a treaty value above 6 would overflow the seven counters | static | not reachable | none needed |
| U9 | economy text paths (`economy.md` quirks, `colony-screen.md` "Boxes", #264) | the research box of the colony screen counts special bonus 10/11 once more, in twentieths per scientist (text, and colony +0xEB until the next recalculation; the turn is right). The boxes print a fraction without the zeros after the point: .05 reads .5. The food box is right: it works its total out again before it adds the replicated food | verified (captures 2026-12-19; the written field static) | shown as in the original; the box never writes the game | `fix.popup.colony_numbers` |
| U10 | per-race production caches (`economy.md` quirks) | keyed by colony and empire only; stale values if the same colony is recomputed right after a change (the pass never does) | static; reachable after all, see Q12 | see Q12 | `fix.economy.job_memory` |
| U11 | popup layout (`star-system-popup.md`) | mixes up sprite width and height for the sun position (same result for every class) | verified | kept (identical result) | none |
| U12 | AI fleet planner (`ai-fleet-planner.md` 6, 7; #192) | fraction compare 0xFEB70 divides by zero when a star's threat is 0 in one branch (idle fleets; 2 of 4,700 oracle variations); transports read the star mark one byte before a star's marks (the planner's stack); the monster target reads an unset value for a colony of a dead empire | verified (oracle) / static | fault counter `AiFleets::misc_faults()`: the star counts as not better, the byte as 0, the colony is skipped | `fix.ai.fleet_zero_threat` (no effect on valid data) |
| U13 | AI defence planner (`0xD9A7E`, step 14; #172) | the "first cover" of a star is a local table that is only set on some paths; left unset, it holds what an earlier pass left on the stack and decides which drive speed a ship gets on record | verified (oracle, 2026-12-19, 1 ship in 1 of 182 changed saves; 2026-12-23: 2 of the first 150 turns of two games played by a human went another way for this reason, the oracle gives the recorded turn exactly with small positive bytes on the stack and the port's turn with 0 or 0xFF; the same for 5 more turns of two later games, #235: a lone ship that blocks a star leaves it, and the save loaded fresh into the original gives the port's turn; and for six turns in a row (96 to 101) of one of them, where a battleship stayed that the port and the fresh load send away; turns 95, 102 and 103 of the same game equal in every compared byte with this one byte set, #410) | a fixed stand-in (255) | none |
| U14 | freighter box of the map (`galaxy-map.md`, #243) | with every freighter in use the click prints the text of another box (H string 230 instead of 236); in the box the key `+` takes a freighter away and `-` adds one | **verified** (2026-12-19 captures and slider values) | kept with the option off | `fix.popup.freighter_box` (right text, keys as labelled) |
| U15 | fleets screen, RELOCATE to a guarded star (`fleets-screen.md` "Orders", #248) | the question has three places for names but gets two, the third prints whatever is on the stack | static | the third place stays empty | none needed |

### 2.3 Logic bugs and exploits (reachable in play)

Fixed by 1.40b23 (`fixes-140b23.md`; numbers are that file's; the owner's decision per item is open-decisions 0.1):

| ID | 1.40b23 item | Original does | Mark | Classic None | Fix option |
|---|---|---|---|---|---|
| B1 | 5 (claimed system special) | The turn after a ship claims a system special, the reset wipes the **planet specials** of that system (an AI looting a relic home loses its bonus; a human keeps it) | verified | exact | `fix.specials.claimed_system_keeps_planets` |
| B2 | 3 + 6 (consumed colony / outpost ships) | A stale fleet list lets a ship that founded a colony fly on ("cloned") | verified (synthetic state) | exact | `fix.fleets.consumed_ship_revive` |
| B3 | 4 (repeat after purchase) | Cancelling the repeat of an item bought this turn takes the item out as well, and what was bought stays for the next item | **verified** (DOSBox 2026-12-24: a repeated item bought for 200 BC; a click on it is refused, two clicks on its marker empty the queue, the next item starts with the 50 points) | exact | `fix.colony.repeat_cancel_after_purchase` |
| B4 | 12 (end-of-turn order) | The player economy step runs after the colony step ("free cash" exploits; breakthrough after combat) | verified | exact (1.31 order) | `fix.turn.economy_step_first` |
| B5 | 13 (home system planets) | The generator makes `3 - count` attempts, each may re-roll an occupied orbit: 3 is a target, not a guarantee | verified | exact | `fix.galaxy.home_planet_minimum` |
| B6 | 7 (cloaks on the map) | stealth value read from the damaged-specials field instead of installed specials: cloaking does nothing on the galaxy map | verified | exact | `opt.view.cloaked_ships_stay_hidden` (Remake) |
| B7 | 1 (cloak update owner filter) | with ship initiative only player 0's cloak states advance (tech #209 never wears off for others); their fired state and point-defence range stay too | verified (oracle, `tactical-ai.md` 19) | exact | `opt.tech.cloak_expires_for_all_players` (Remake) |
| B8 | 14 (tech #113 with ship initiative) | with initiative on the destroying special only holds a ship | verified (oracle, `tactical-ai.md` 19) | exact | `opt.combat.special_destroys_with_initiative` (Remake) |
| B10 | fleet panel after a move (`fleet-panel.md` "After an order", #248) | looks up the ships that stay by the wrong number (a place of the grid used as a rank of the ship table), so after a split it often shows the ships that were just sent | **verified** (seven captures, 2026-12-19) | exact | `fix.ui.panel_after_order` (shows the ships that stay) |
| B11 | fleet panel, transport button with no transport marked (#248) | prints the text of another box (H 0x20 instead of 0xE3) | **verified** (2026-12-19) | exact | `fix.ui.no_transport_text` |
| B13 | fleet panel on the right side of the map (`fleet-panel.md` "Opening and closing", #285) | places the box with the width of the panel shown before (200 before the first), so the second small panel stands 2 pixels further right than the first | **verified** (captures of a second and a fourth panel in a row, 2026-12-19) | exact | `fix.ui.panel_place` (always the first place) |
| B14 | icon rows of the score screen (`hall-of-fame.md` "Icon rows", #235) | an empire with fewer than 16 people shows the first inhabitant of the first colony of the game in the rest of its row (wrong variable tested); fewer than 16 captured colonists show race 0 first (unused places are sorted too) | **verified** (people: captures and memory image, 2026-12-22), static (colonists) | exact | `fix.ui.score_icons` (only the right races) |
| B15 | colonies list (`colonies-list.md` "Moving colonists", #235) | colonists still in hand when the list is left are employed again without a calculation: the colony's and the empire's stored sums lack their work until the next one | **verified** (saves, 2026-12-23) | exact | `fix.ui.list_put_back` (calculates at once) |
| B16 | moving in the build queue, building 11 in the ship list (`build-screen.md` "Editing", 0xB230D, #235) | the item and its repeat marker are removed twice: the item behind the pair is lost; an item moved onto a repeated one from before gets between it and its marker; building 11 stays in the list after the last free planet is taken, a click on it then adds the entry below | **verified** (routine run for all queues; two saves, 2026-12-23) | exact | `fix.ui.queue_moves` (item and marker move as one, the list follows the queue) |
| B17 | the list behind LOAD for several players (`hotseat.md`, #586, #604) | the notice for a slot that cannot be opened names its number minus one; the dates have no month | **verified** (2026-12-24) | exact | `fix.ui.load_slot_number`, `fix.ui.load_list_month` |
| B18 | battle, the box of a refused boarding (`tactical-boarding.md` "The weapon list under the warning box", #615) | the box switches to the plain pointer and has the screen drawn once with it: weapon lines light up that bear on the ship under its corner, though nobody aims | **verified** (one ship refused at two places, 2026-12-24) | exact | `fix.ui.refused_boarding_list` (the list stays) |
| B12 | report of an automatic battle in other languages (`turn-reports.md`; #262, #272) | names monsters and invaders with English words of the program | **verified** (German data, 2026-12-19) | exact (the words of the data's English table) | `fix.ui.battle_report_names` (display only) |
| B21 | news of the five roaming monsters (`turn-reports.md` section 2, `events.md`, #998) | the end of the hydra (event 23) is never told: the builder (0x21371) asks for state 3 where it asks for 5 at the others, and state 3 never gets there; its two texts are in the data | **verified** (routine oracle, 2026-12-24: 10 of 10 ends without a story, the others have one) | exact | `fix.events.monster_end_told` |
| B22 | several people at one computer: a finished refit (`build-screen.md` "The refit item", #999) | the cost of the ship is worked out with the technologies of the person at the computer, not of its owner (0x6B577 asks for the current player, nobody sets him) | **verified** (routine oracle, 2026-12-24: 424 refits) | exact | `fix.design.refit_value` |
| B9 | 2, 10, 11, 15 (crash guards, custom race picture, VESA, multiplayer buttons) | fleet icon chain walks past a garbage head; button / picture slips | static | walks use bounds checks always; UI details as the original | `fix.ui.race_selection_custom_button`, `fix.fleets.chain_bounds` (no effect on valid data) |

More logic quirks found by the ports (kept in Classic):

| ID | Where | Original does | Mark | Fix option |
|---|---|---|---|---|
| Q1 | combat (`combat.md` 13) | (a) miss special 8 tested on the ship record with the stack index; (b) weapon flag 0x20 adds the extra structure damage twice; (c) missile defence ignores the speed modifier; (d) auto-resolve passes the first target to all volleys. Without a switch: the dropped base value of the side defence bonus (it is always 0) and the planet barrier hit that counts in the structure total only (by design) | static + oracle | `fix.combat.damage_quirks` (a-d) |
| Q2 | AI colony worth (`ai-colonies.md`) | the no-food / poor-food / water / gravity flags are read from the dominant race record of the colony (for androids and natives from behind the eight empires), not from the asked empire; the cost of a defence building is asked at colony 0; the priority byte is read by list position | verified | `fix.ai.colony_worth_flags` (the asked empire; the colony that builds) |
| Q3 | research (`research.md` 4.2, `ship-design.md`) | the tier WEIGHT is compared with the rival tier; player 0's research total is used for every AI; ship design uses empire 0's technologies whatever player is given | verified (oracle) | `fix.research.ai_quirks` (tier against tier, own research), `fix.design.tech_of_player_zero` (the empire the routine is called with: the rival for the bomb, missile and wish steps, the AI itself for the beam step) |
| Q4 | advanced start (`advanced-start.md`) | stale records (planet -1) take part in the sort and can push listed planets out; the farthest distance is not reset between empires; the order slot of an empire that is done is cleared by its number, not its turn (no consequence: such a round is the last one); the abort path uses the list index as planet number, so the colonies of the unfinished round stay and others can be lost; a map without any pick divides by zero | verified (2026-12-16) | `fix.newgame.advanced_start_lists` (lists per empire, an unfinished round is taken back completely) |
| Q5 | galaxy generator (`galaxy-generator.md`) | the non-food list is shared by all players and never cleared, so the food world of one home can be made near another; the planet limit uses the body index as an orbit slot of its star; the distance of the monsters compares squared units with squared pixels | verified | `fix.galaxy.generator_quirks` (a list per home, the body itself, units) |
| Q6 | 1.40 community list (`community-patches.md` 4 A, B), reproduced as 1.31 behaviour here only where the models run: score and relation overflows, 16-bit research clamp, population caps | the 16-bit wraps are part of Classic (a4 policy: explicit wrap helpers) | static | `fix.economy.wide_counters` (Remake only) |
| Q7 | AI fleet planner (`ai-fleet-planner.md` 6, 7; #192) | idle fleets drop the last star instead of the unreachable one; transports subtract the 24-turn bonus as a byte (wraps below 24 turns); the next-stop search compares the trip's ok byte with the best sum; gathering orders moves whose trip plan failed; a breeder is born without a target and the breeder count is then not redone | verified (oracle) | `fix.ai.fleet_planner_quirks` |
| Q8 | tactical combat, explosion of a ship whose drive is destroyed or that carries the destroying special (`tactical-ai.md` 9) | with the combat effects on, the explosion animation shakes the ships near the blast with `rnd(5)` draws from the game's random stream (2 per ship per frame; the beam effects save and restore the stream, this one does not), and a ship destroyed by losing its structure picks the sound of its small explosion with `rnd(3)` from the same stream; the animation of a teleporting ship draws 18 numbers (8 at the faster flight, `tactical-ai.md` 17); the pictures of a fighter attack leave `rnd(3)` draws behind when the beam of an earlier unit is over before the units behind it have arrived (0 to 12 of them, `tactical-animations.md` "Fighters", #235): the same battle plays differently with effects on and off, and depends on the frame count of the player's explosion pictures | verified (reference executor, original code) | `fix.combat.explosion_draws` (no shake draws, no sound pick of the small explosion, no teleport draws, none of a fighter attack; the exploding ship is gone before its blast hits, as at the end of the animation; C++ `TacticalOptions`) |
| Q9 | tactical combat, rules that depend on the screen (`tactical-ai.md` 10) | weapon arcs are checked only with the combat effects on (off: every slot fires in every direction); the view snap before a beam shot at a ship not fully on screen fills the move grid again, so a destroyed ship's cells become free for the computer player's next move only when the view had to move (the same snap at a target of the weapons 0x20, 0x22, 0x23, 0x25, 0x2D and the energy discharge); weapon 0x22 turns its target only with the effects on, and by four steps less at the faster ship flight (`tactical-ai.md` 17) | verified (per-routine oracle check) | `fix.combat.screen_independent_rules` (the rules of the effects on in any case: arcs, explosions, the retreat flight; the view snap no longer fills the grid, which is filled again after every destroyed ship; C++ `TacticalOptions`) |
| Q10 | tactical combat, missile and fighter stacks (`tactical-ai.md` 14) | the computer player's expected damage of a slot at a stack is quartered by special 7 of the ship whose record number equals the stack's number (numbers past the last ship read the cleared record block: 0); the target value of a fighter stack rates it with the bomb or beam weapon of the firing ship's side, the harm test with that of the launcher's side; a volley after the stack flight takes its aim point from the stack record with the index of the arrival note instead of the stack's (only differs when that record is aimed at a stack) | verified (per-routine check, whole battles, 2026-12-17) | none (kept; AI choices and the aim point of a rare volley) |
| Q11 | the winner and a beaten colony (`combat.md` 7h; #187) | the mind-control test asks twice for the same officer skill (a second skill was probably meant); side 10 writes 20 bomb hits that the bombardment overwrites at once; side 10 turns only a human's colony barren; the colony's own bases bomb their planet in the auto-resolve bombardment; a bomb hit may kill the pop one past the last one when the production took a place of the draw; a biological hit without infantry kills a tank even when none is left (the count goes negative); the governor's ground bonus stores the colony record's byte +4 as the officer; a computer attacker's destroyed colony keeps its place in the star's colony count for the rest of the step; the human's bombing popup draws the explosion positions from the game's random stream while it applies the hits (the same battle ends differently with another frame rate); a popup answer of 0 or above 4 would be asked again forever | verified (oracle, 717 cases) / static (popup) | `fix.combat.colony_attack_quirks` (proposal; the popup draws as in Q8: none in the remake, the answer is a hook) |
| Q12 | colony output (`economy.md` "Job memory"; #192) | the job values per race of the last calculated colony are remembered and dropped only when another colony comes: a colony recalculated right after its values changed (building sold for a deficit, minerals changed by an event) still produces with the old ones | verified (oracle) | `fix.economy.job_memory` |
| Q13 | invaders (`rule-tables.md` 2.1i; #192) | the cost cut and the cleared ship maxima are changes of program data that no save holds: after loading, the invaders pay the full costs and build lost small ships again; after a new game in the same session the cut costs stay (and are cut once more). A purchase for the home defence clears the maximum of the **attack** table | verified (oracle), the session part static | `fix.invaders.tables_in_save` (the home-defence purchase clearing the attack maximum is part of the same table and unchanged) |
| Q14 | tactical combat, the computer's side modes (0x191b4c, `tactical-ai.md` 3 and 16; #187) | the bytes with both sides' fighting modes are not cleared at the set-up: the first mode test of a battle reads the mode the same side number had at the end of the battle before (since the program started; a saved game does not hold them), so the same battle can go differently after another battle; a side with the stronger missiles and long-range beams starts in mode 0 or 1 when the last mode was 0 or 1, else in mode 2 or 3 | verified (routine oracle, 2026-12-18: one battle with and without three battles before it; writing only these bytes back gives the first result again) | none (the C++ keeps the modes between the battles of one turn; every turn starts with zero, as after a program start, so that a save alone decides its next turn) |
| Q15 | tactical combat, the computer's damage estimate for special weapons (0x289c4, `tactical-ai.md` 4 and 16; #187) | the shield level is looked up with the target record's shield type; the planet slot's type is the number of its shield building (23, 24, 28), so the lookup runs past the ship shield table and reads -50, 23 or 1024 instead of a level. Against stacks the target number is the stack's (as Q10), so the first stack of a battle is rated with the planet's shield: a sphere weapon 36 is not fired at it when the colony has building 23 | verified (routine oracle, 2026-12-18) | none (kept; the three words are the rule table `combat.planet_shield_level`) |
| Q16 | tactical combat, fighters against a monster (0x29f1b, `tactical-ai.md` 18; #228) | a monster rates enemy fighters with the fighter weapons of its own side, but the two tables end at side 8: the bombers' weapon of sides 10..14 is the interceptors' weapon of players 1..5 as earlier battles of the session left it (never cleared, in no save), the interceptors' weapon reads 0. The same battle against a monster can go differently after another battle | verified (oracle: a battle of the reference differed only by the leftover entry) | none planned |
| Q17 | tactical combat, beams at a missile or fighter stack (0x38b5e, 0xa8197, `tactical-ai.md` 14) | the fire loop only adds up the units its beams hit; it is the **animation** of the beams that takes them off the stack and removes an empty one. With the combat effects off, and while fast forwarding, point defence and other beams at stacks therefore use up their shots and kill nobody (weapon 0x21 and the sphere weapon are not affected) | verified (a battle of the running original with the effects on, 2026-12-19; effects off: static and oracle) | `fix.combat.screen_independent_rules` (the units leave the stack in any case; C++ `TacticalOptions`) |
| Q18 | question before founding a colony (`colonise-question.md`; #255) | food is counted in halves and the remainder is printed as a decimal digit, so half a unit of food is shown as ".1" instead of ".5"; display only | verified (2026-12-19, the question of two planets) | none (drawn as in the original) |
| Q19 | stranded leaders (`0x92C87`, step 49; #172) | looks for a leader at every marked star and does nothing with the answer, so marks of leaders who are gone stay until a ship explores the star | verified (oracle, 2026-12-19) | none (no visible effect) |
| Q20 | tactical combat, the shown release of stored energy (0x3b077, `tactical-animations.md`; #252) | the marks "the shield took a part" and "it got through to the hull" are handed to the beam's picture the wrong way round: the target's shield lights up when the energy reached the hull and stays dark when the shield took it; the damage is right | verified (original code and pictures, 2026-12-19) | none (only the picture; shown as in the original) |
| Q21 | tactical combat, a ship without a drive (+0x31 = 0) of a race with the fast-ships trait (#886, #914, #915; L10 (c)) | on the map the trait's bonus counts without a drive (2 parsecs), and the ship window adds the trait's 4 to the combat speed without asking for a drive; the battle's speed routine (0x4528f) asks for the drive first, so the speed is 0. The rest of the battle takes a record without a drive for an orbital base: it is placed beside the planet, for the attacker beside the enemy's, all of them on the same square; it turns two facing steps a turn; the computer never lets it retreat; hull classes 3 and 4 give their side the attack bonus of a base; at the end (0x4b184) a lost one, or any one that is not the defender's, costs the colony its orbital base; the armour bar of the panel (0x2cbcc) takes its full value from the colony's base, so a whole ship looks damaged | speed: verified (oracle and DOSBox, 2026-12-24: 0 without, 14 with a drive); the lost base: verified (oracle, 2026-12-24: 16 battles from the set-up to the end, each with and without a drive: in the 3 that were fought with the same result and where the colony kept its base against ships with a drive, it lost it against the same ships without one); the place and the turning: verified routines of the set-up and the turn; the ship window and the bar: static | `fix.combat.fast_ships_without_drive`: a ship that an empire has built is a ship, never a base; with the trait it has combat speed 4, less what holding beams take. A guard monster has no drive in its ship record either, but the battle's loader (0x4954a) gives it one of its kind (2, 4 or 6) while its own side owns it; the switch leaves it alone, also after an empire has taken it |

### Leaders, spies, diplomacy, events: reported faults (#652)

Checked 2026-12-24, English 1.31, all *verified*: the original's routines or whole turns in the routine oracle, line 141 in DOSBox. n = line of the
comparison page. The switches are proposals, none exists yet; Rec. = proposed for Classic "Recommended". The program behaves the same in both modes,
except for 141 and 165 (it has neither the moving map nor the minefield of automatic battles).

| n | Where | Original does | Proposed switch | Rec. |
|---|---|---|---|---|
| 133 | leader hunt 0x1018A3 | The plain spy hunter never catches a spy; only the improved skill does | `fix.leaders.spy_hunter` | n |
| 134 | mind control test 0xC622A | The spy hunter guards a colony against mind control, the mind reader does not | `fix.leaders.mind_reader_guard` | n |
| 135 | spy values 0x100A83 | The mind reader gives the spy defence of one level lower than shown, nothing at the first level | `fix.leaders.mind_reader_level` | n |
| 136 | trip planner 0xFF799, printed value 0x94BB2 | The navigator gives less speed than the screen prints from the third level on | `fix.leaders.navigator_text` | y |
| 137 | order 0xFFD08, assignment 0x98DAD | A ship under way keeps the speed of the moment of the order, with or without its navigator | `fix.leaders.navigator_at_once` | n |
| 138 | loader 0x4954A, capture 0x38312, write-back 0x4B9E1 | The captured ship keeps the leader who is still on the way: they arrive with the enemy and serve them | `fix.leaders.captured_on_the_way` | y |
| 139 | windows after a turn 0xFE63E, rescue 0x97F8D | The hero found at a star is lost when an offer of the same turn fills the fourth place | `fix.leaders.discovery_first` | y |
| 140 | offer roll 0x97A66 | **Refuted:** The order is fixed, but nobody has an advantage: every empire draws its leader at random | - | - |
| 141 | opening of windows 0xC702E, map view 0x8238B | Zoomed in, the map jumps to another place when a window with a star opens, and stays there; only with the growing boxes switched on | `fix.ui.map_stays` | y |
| 142 | kinds 4, 5: contact pick 0x23B7D | The diplomatic incident and the marriage never change a relation: the other empire is always the human | `fix.events.diplomatic_events` | n |
| 143 | relation event 0x4E3B5 | A very big change of a relation wraps round: an attack that sinks many ships of a friendly empire leaves it friendly | `fix.diplomacy.relation_overflow` | n |
| 144 | kind 15: 0x2230A | A pirate raid gives money when the treasury is above about 65,000 BC | `fix.events.pirate_loot` | y |
| 145 | kind 24: 0x2230A, 0x206A2 | A supernova at a star without research ends by itself after one turn, with the news of a rescue | `fix.events.supernova_no_research` | n |
| 146 | kind 2: 0x206A2 | A destroyed comet runs on in 5 % of the cases; a comet that hit can even hit again | `fix.events.finished_stays_finished` | y |
| 147 | 0x2230A | Comets come only during a hyperspace flux, early monsters too: the test is the wrong way round | `fix.events.flux_test` | n |
| 148 | 0x206A2, 0x21371, 0x40148 | Attacks and defeats of wandering monsters are often not in the news, and two stories lack the empire's name | `fix.events.monster_news` | y |
| 149 | retreat pass 0xE6E52 called by 0xED8BF | A wandering monster nearly always vanishes in the turn it arrives, with or without a target; only a human's planet is laid waste for good by kind 19 | `fix.events.monster_leaves_once` and `fix.events.waste_for_all` | n |
| 150 | kind 16: 0x206A2 | In 5 % of the cases the healed plague goes on for a turn, with the news that 0 or fewer points are missing | with 146 | - |
| 151 | kinds 13, 27: 0x2230A | Mutiny is switched off in the original; the warp funnel is made but over at once, without news or effect | - | - |
| 154 | prize 0x980DB | The leader found with the guardian brings a technology that the window does not name; "nothing" was never seen | `fix.ui.guardian_technologies` | y |
| 157 | 0x589D6 | Characters of computer players ignore some race picks; their fighters are not smaller than allowed | `fix.ai.character_picks` | n |
| 158 | 0x616A5, 0x4528F | **Refuted:** Computer ships with the engine upgrade get the bonus once, like human ones | - | - |
| 160 | monster place 0xA1762 | Where wandering monsters and invaders appear, when they arrive and all later luck depend on the zoom of the map | `fix.events.arrival_without_zoom` | n |
| 161 | gift 0x53723, answer 0x5272D | Once you have given something, one accepted proposal in four is answered with thanks for that gift, for the rest of the game | `fix.diplomacy.thanks_once` | y |
| 162 | demand answer 0x539D9 | "Stop spying" protects only the first player, whoever asked | `fix.diplomacy.spy_truce_pair` | y |
| 163 | score 0x58F4A | **Refuted:** The race bonus of the score is the same before and after the advanced government | - | - |
| 165 | 0x40148, 0x3868F | Attackers who lose a ship to the minefield and then destroy every defender still lose the battle | `fix.combat.minefield_winner` | n |
| 166 | 0x56460, called by 0xB4041 | With simple battles the largest ship class gets the design made for tactical battles | `fix.design.largest_class_simple` | n |
| 167 | bombardment 0x42781 | The bombing fires bombs in 5 of 10 rounds and fighters never; the estimate shows just that | `fix.combat.bombing_loads` | n |

### 2.4 Places no state of a game reaches (no switch)

A switch without any effect is not offered (#239, 2026-12-19). These entries were in the rule option list as "not
implemented yet" and were taken out after the code was read again (*static*, 1.31; tests in
`tests/sim/rule_fixes_2_test.cpp` where a check is cheap). The guards and fault counters of section 1 stay.

| ID | Former option | Why nothing can get there |
|---|---|---|
| L3 | `fix.movement.endless_trip` | a step moves at least 30 units along the line and never past the target on either axis; nebulae and net zones stop a step only after its first 30 units. So every step brings the ship nearer and the trip ends (test over the extent of the largest 1.31 map) |
| L5 | `fix.ai.colony_job_loop` | the loop of the blockaded colony is reached after all, see 2.1. The other four use up a pop or buy an item in each pass |
| L6 | `fix.galaxy.endless_loops` | two stars at one place give the lane test a 0 that leaves the routine before its loop (test); the star that is moved towards its home gets 10 units nearer on the longer axis in each pass until it is inside the limit |
| L8 | `fix.combat.self_following_stack` | a stack gets a target in three places only: the launch (its own record is still free, so it is no target), the destruction of its target (every follower gets a ship) and the retarget routine (always a ship) |
| U2 | `fix.combat.no_weapon_result` | the result is set by every slot that holds a weapon, and only the computer player reads it, after it has found a target for a ship with a working weapon |
| U4 | `fix.combat.unreachable_faults` | crew levels end at 4, the range byte at 24, and a ship with a part to raid has internal space |
| U5 | `fix.events.victim_none` | the stale entry is read only when two or more empires stand in the list and none has a population below the search's start value of 32000; empires without population were taken out of the game before |
| U6 | `fix.council.candidate_unset` | needs more than two living empires of which at most one has any population; an empire without a colony has left the game at step 25, before the council. The bytes lie in static memory, and the port keeps their old value as the original does |

The community catalogue lists roughly 100 more rule bugs (combat specials, boarding, spies, build queue, AI ...) found
by that team in 1.31; they are listed there with the ids B1-B55, C1-C14 and are **not re-verified here**. When the
remake ports such an area, its row moves into this table with a mark; until then Classic None is 1.31 as RE'd.

### 2.5 Reported faults of battles: movement, boarding, display (#649)

Reports of players, checked 2026-12-24 with the original's own code in the routine oracle on captured battles (scripted human orders, or single routines called directly); none was
played in DOSBox. Weapons and specials by number. **Classic** has the same behaviour unless the row says otherwise: *replayed* = the same battle in the C++ port, equal before every order;
*code* = read in our source. The switches are built (#720 to #740, `src/sim/src/tactical_fixes.cpp`); what each does: [`../design/rule-options.md`](../design/rule-options.md) "Repairs of
movement, boarding and display". "Display" = no result of play changes.

| ID | Reported | Original does | Mark | Classic | Fix option |
|---|---|---|---|---|---|
| M54 | area weapons hit others than they can aim at | aiming asks for range band 1 (up to 2 free squares), the hit is a circle round the firing ship's middle: weapons 36 and 44 hit a ship with 3 free squares between; weapon 13 may be fired at a hull class 3 ship with 2 free squares between and misses it | verified (oracle) | replayed | `fix.combat.sphere_reach` |
| M55 | a planet is bombed from farther away on some sides | the range is measured to the squares at the planet's upper left corner: with 6 x 6 squares bombs reach it from the left and above with 2 free squares, from the right and below never; with special 0x23 11 against 8 | verified (oracle; other sizes not run) | replayed | `fix.combat.planet_range` |
| M56 | the jump goes farther on fast ships | special 0x21 reaches the larger of 20 and the movement points on each axis | verified (oracle) | replayed | `fix.combat.jump_reach` |
| M57 | a jump does not break a holding beam | the test "farther than band 4" stands only in the flight, not in the jump, for the held ship and for the holder | verified (oracle) | replayed | `fix.combat.jump_breaks_beam` |
| M58 | label "immobile" is wrong | the label shows the stored speed: 0 until the next round after a beam let go, unchanged in a black hole; a boarding works the speed out afresh and decides otherwise | verified (oracle; the label's drawing static) | replayed, label: code | `fix.combat.battle_signs` (display) |
| M59 | an immobilised ship escapes by retreat | a ship of the defender in a black hole leaves when no ship of the catching side has an ordinary beam (no modifier 2 or 4) with shots left at the end of its turn; else the speed worked out there (0x37173) cancels the order. Beams cancel it at once | verified (oracle, played battles) | replayed | `fix.combat.black_hole_retreat` |
| M60 | a leaving ship taken by shuttles still leaves | only when they arrive while it turns towards its edge: the retreat is finished for the new owner; earlier the order is cancelled | verified (oracle) | replayed | `fix.combat.captured_retreat` |
| M61 | a ship cannot move after the battle | **refuted** for a destroyed drive: it is raised until the speed is 1. A ship still held: L10 | verified (oracle) | code (guard) | `fix.combat.immobile_ship_end` (exists) |
| M62 | a special cannot be destroyed any more | a special breaks below 0 points only; damage of exactly its points leaves 0 and it works on | verified (oracle) | code | `fix.combat.system_exact_damage` |
| M63 | raids spare the last system; crews do not count in captures | the weight of a part is 100 - its share of all points, 0 for the only one; the crew's boarding column is added in raids and in the computer's estimate, not in the capture | verified (oracle; the ship with one part left set by hand. The last part of a ship that can fly is always the drive, without it the ship is destroyed) | code | `fix.combat.raid_last_system`, `fix.combat.capture_crew` |
| M64 | destroyed weapons fire | damage lowers the units of a slot, not the shots loaded this turn: a slot with 0 units fires them and does damage | verified (oracle; with real orders too: missiles that met the ship on its own flight, 10 of 12 battles) | code | `fix.combat.broken_weapon_fires` |
| M65 | initiative ignores small differences | attack / 10, truncated (section 3 of `combat.md`) | verified (oracle) | code | none yet (the game's help describes the division) |
| M66 | range hardly matters for strong attackers | the threshold ends at 95: from an attack 94 above the defence every shot hits at every range; the damage does fall with the range | verified (oracle) | code | a rule, none proposed |
| M67 | a ship without shots is skipped | only after its last movement point: then the next ship comes, or the side's turn ends; a click brings it back while other ships wait | verified (oracle) | replayed | `fix.combat.ship_without_shots` |
| M68 | missile alerts stay | **not seen.** In 24 battles (7 with an alert in the enemy's turn) and 3 aimed ones the alert was drawn only while the own ship it belongs to was current. An earlier entry here (2026-12-24) said that it stays when the map scrolls in the enemy's turn; that was wrong: the scrolling picture (0x33543) is only made in the human's own turn (one caller, 0x49a41), the test had set an impossible state by hand. Network games not looked at | verified (oracle, alert word and current ship at every picture) | same | none |
| M69 | no alert when a ship only turns | the impact test (0x3eaa5) stands only in the flight; a turn on the spot (0x3fa61) lets the stacks fly on and hit | verified (oracle) | replayed | `fix.combat.turn_missile_warning` |
| M70 | missiles face away | the facing is worked out when a stack flies, not when its target changes: after the target jumped, and for fighters that turn home | verified (oracle) | replayed (jump) | `fix.combat.battle_signs` (display) |
| M71 | a switched-off empty weapon is yellow | "empty" is asked before "off"; number and name are yellow | verified (oracle, picture) | code | `fix.combat.battle_signs` (display) |
| M72 | point defence fires although switched off | 0x36c9c switches every slot on by itself and puts the switches back | verified (oracle) | replayed | none yet (the game's help can be read as intent) |
| M73 | the cry of a leader without a leader | sound entry 33 comes when a drive explodes and `rnd(10)` gives 1; nobody asks for a leader | verified (oracle) | code | `fix.combat.battle_signs` (sound; the draw stays) |
| M75 | the home defenders do not use fighters | their fixed equipment has none (0x4d10e), the attacking class 2 has three units of weapon 31 | verified (oracle) | code | none proposed |
| M76 | bombs of the invaders only straight ahead | the attack designs of classes 3 and 4 have weapon 24 in arc 1, the smaller ones in every arc | verified (oracle: designs 2026-12-18, effect of the arc) | code | `fix.invaders.bomb_arc` |

### 2.6 Reported faults of battles: damage and special weapons (#648)

Reports of players, checked 2026-12-24. *verified (oracle)* = the original's own code in the routine oracle on captured battles with changed ships; *verified (DOSBox)* = seen in the running 1.31 with real
clicks, ship values written into memory before the battle. **Classic**: *replayed* = the same battle in the C++ port, equal before every order; *code* = only read in our source. The Remake runs the same
battle code; of these rows only D31, D32 and the super-fast part of D33 are repaired there. The ids of the options are proposals unless marked; all change results of play.

*Reached by*: *played* = a battle in the oracle from whole ships with only orders and the computer player; *design* = follows from a normal ship, not played (second look, 2026-12-24).

| ID | Reported | Original does | Mark | Reached by | Classic | Fix option |
|---|---|---|---|---|---|---|
| D29 | the same battle ends differently at another speed | the speed setting changes the steps of ships and stacks (2 or 12 pixels, 3 launch steps or 1), and with them the chances of point defence; super-fast mode leaves out effects that carry rules | confirmed, verified (oracle) | captured battle | fast animations: same rules, replayed (31f, 33f); **key Z: differs** | widen `fix.combat.screen_independent_rules` to the steps of flight, launch and stacks; changes play |
| D31 | the weapon that spins a ship depends on the speed | weapon 0x22: random turn, 4 of 16 steps less with fast animations, none in super-fast mode | confirmed, verified (oracle) | played | same rules, replayed (31f fast, 31z super-fast); **key Z: differs** | exists: `fix.combat.screen_independent_rules` |
| D32 | an exploding ship does no harm in super-fast mode | how 3 and 4: with the super-fast word set 0x39e15 removes the ship without its blast | confirmed, verified (oracle) and verified (DOSBox) | played | same rule, replayed (32n and live-blast normal, 32z and live-blastz super-fast); **key Z: differs** | exists: `fix.combat.screen_independent_rules` |
| D33 | a flying weapon hits at once in super-fast mode | weapon 0x28 does no damage in super-fast mode (its flight points are not set to 10000), and a little less with fast animations; weapon 0x13 is the same at every speed | confirmed in part, verified (oracle) | played | same rules, replayed (33f fast, 33z super-fast); **key Z: differs** | widen `fix.combat.screen_independent_rules` (as 29) |
| D34 | repaired special systems stay without effect | the repair 0x35821 sets the points (+0x124), never clears the damaged bit (+0xb2) | confirmed, verified (oracle) and verified (DOSBox) | played | same, replayed (34, live-repair) | `fix.combat.repaired_parts_work` (with 35, 36) |
| D35 | weapons are not repaired | the repair raises the slot points (+0x104), not the units (+0x54); damage counts them again, so a hit brings them back. The complete repair after the battle (0x4b184) copies the points only | confirmed, verified (oracle) and verified (DOSBox); the part after the battle: verified (oracle) | played | in battle: same, replayed (35, live-repair); after the battle: same, code | `fix.combat.repaired_parts_work` |
| D36 | a repaired shield generator gives no shield | at 0 points the full strength (+0x27) is cleared and never worked out again | confirmed, verified (oracle) and verified (DOSBox) | played | same, replayed (36, live-repair) | `fix.combat.repaired_parts_work` |
| D37 | a ship stays hidden after its device is destroyed | nothing asks for the device after the set-up: the cloak states (+0x40) go on with a broken special 6 or 23 | confirmed, verified (oracle) and verified (DOSBox) | played | same, replayed (37a, 37b, live-repair) | `fix.combat.broken_cloak` |
| D39 | a fully hidden ship can be boarded and takes area damage | the area effect 0xade18 skips only removed and frozen ships; the human boarding 0x459e7 does not ask for state 4, the computer (0x2c129) does | confirmed, boarding: verified (oracle) and verified (DOSBox); area damage: verified (oracle) | played | same, replayed (39a, live-hidden boarding; 39b area weapon) | `fix.combat.hidden_ship_untouchable` |
| D40 | a frozen ship can be boarded | the human boarding 0x459e7 does not ask for the hold (+0x4a), the computer does | confirmed, verified (oracle) and verified (DOSBox) | played | same, replayed (40, live-stasis) | `fix.combat.frozen_ship_out` (with 41) |
| D41 | devices of a frozen ship go on working | specials 0x25 and 0x26 are asked without the hold; holding beams (0x27) of a frozen ship do not count (**refuted** for them) | confirmed in part, verified (oracle) | played for the retreat | jammer: same, replayed (41j); retreat: same, replayed (41); beams: same, code | `fix.combat.frozen_ship_out` |
| D42 | ships stay held after the holding weapon is gone | **refuted**: 0x35251 frees the victims beyond the units left; with weapon 0x20 in two slots the loss of one frees the victims of both | refuted, verified (oracle) | not needed (refuted) | same (frees the ship), replayed (42a, 42b); the slip with two slots: code | none for the report; the slip: part of `fix.combat.frozen_ship_out` |
| D44 | two ships cannot destroy each other with trap weapons | the vortex step counts one side after the other; the first ship lost frees its own victim | confirmed, verified (oracle) | played | same, replayed (44) | none recommended; possible: `fix.combat.traps_same_moment` |
| D45 | several weapons in one slot are used in one shot | the special weapon routine 0x3a82f clears the shots of the slot after weapons 0x25 and 0x26 | confirmed, trap weapon: verified (oracle) and verified (DOSBox); strongest weapon: verified (oracle) | played | same, replayed (45a, live-holes trap weapon; 45b strongest weapon) | `fix.combat.one_shot_each` |
| D46 | the field against missiles stops fewer than stated | the loop over the units ends at the shrinking count: 49 % of one, 37 % of two, 34 % of ten | confirmed, verified (oracle) | design | same, replayed (46: 10 missiles) | `fix.combat.missile_field_share` |
| D47 | the minefield does not do the stated damage | 0x3868f: rnd(401) + 149 points in hits of 20, each less the shield level; help and manual differ from it and from each other | confirmed, verified (oracle) | read in the code | not run; code: the same amounts | no switch: say the real numbers in our help |
| D48 | fighters get no bonus from officers | pilot and weapon skills count (**refuted** for the aim); the ordnance percent is used by neither the fighter beams 0x3ad57 nor the bombs 0x3ac20 | refuted for the aim, confirmed for the damage, verified (oracle) | design | aim: same, replayed (48b); damage: same, replayed (48a) | none; at most an option of the Remake |
| D49 | fighter beams do more than the maximum | minimum + (value - 40) x (range + 1) / 60 without the cut at the maximum | confirmed, verified (oracle) | played | same, replayed (49: fighters strike; not checked that one of the hits was a full one) | `fix.combat.fighter_beam_maximum` |
| D50 | wrong number of fighters after they return | the reload in 0x3d2df gives back units / 4, truncated, and lowers the units of the slot to it; below 4 nothing is loaded | confirmed, verified (oracle) | played | in battle: same, replayed (50); after the battle: same, code | `fix.combat.fighters_reload` |
| D51 | fighters follow friendly ships | the new target (0x3ddd8) is chosen by the present owner of the launcher, not by the owner of the stack | confirmed for one case, verified (oracle) | played | same, replayed (51) | `fix.combat.captured_carrier_fighters` |
| D52 | fighters started close by wait a turn on one side | the aim point is moved right by half the hit radius (0x3ceb7): strike at the launch from the right with 0 or 1 free squares, from the left not even adjacent for hull class 3 | confirmed, verified (oracle) and verified (DOSBox) | played | same, replayed (52a, live-left left; 52b, live-right right) | `fix.combat.fighter_aim_point` |
| D53 | defensive fire misjudges the distance to a moving ship | 0x36ed1 decides with the position in flight, the shot reads the cell of the record, which is written at the end of the move | confirmed, verified (oracle) | design | same, replayed (53: a move of 9 squares under fire) | `fix.combat.defence_range_at_moment` |

### 2.7 Reported faults: screens and controls (#653)

Reports of players (the numbers V... are the lines of the website's comparison), checked 2026-12-24 in the running English 1.31 (headless DOSBox, edited copies of one save) and
in our program with the same saves. *verified* = seen in the running original; *read* = only in the code. The Remake has the fault too, unless the row says otherwise. All options are
proposals and touch the display only, unless the row says "changes play".

| ID | Where | Original does | Mark | Classic | Fix option (proposal) |
|---|---|---|---|---|---|
| V169 | star box, line and filters of the fleets screen | the number of ships of a foreign fleet comes from all ships of that empire at the place (0xA432F), also those the viewer does not see (the small ships of a fleet on its way, a ship with a damaged stealth device); a filter can leave a fleet with an empty grid | verified | same | `fix.ui.hidden_ship_counts` |
| V171 | planets list with an officer who knows the galaxy (+0xE75) | a guarded star that was not visited is listed without the guard: a monster is only named when its ship is seen (0x7A47A) | verified | same | `fix.ui.unseen_guard` |
| V172 | facts box of a planet | food per farmer is halved and cut: 1.5 reads 1 | verified | same | `fix.popup.half_food` |
| V173 | race selection, sentence of the last custom race | half a food less reads 0, half a BC less reads 1: the first is cut, the second only tests for +1/2 (0x5BFEB); the race statistics are right | verified (played) | same (#844) | `fix.ui.last_race_text` (#848) |
| V174 | facts box of a planet, tolerant race | says "no extra maintenance" on the three bad climates; the economy step takes the 25 or 50 percent from this race, too (one colony, same turn with and without the trait: the same maintenance) | verified | same | `fix.ui.climate_upkeep` |
| V175 | planets list, heavy gravity race | shows 50 percent on a world with little gravity (0x9AF07); the economy and the facts box take 25 | verified | same | `fix.ui.gravity_penalty` |
| V176 | ship design | beam defence counts the engine upgrade twice, beam attack leaves special 5 out ([`ship-design-screen.md`](ship-design-screen.md) "Numbers") | verified | same | `fix.ui.design_bonuses` |
| V177 | ship window opened on the map | missile evasion takes half of the race's defence trait, the battle all of it (0x54E5B against 0x42DE8) | verified, battle: oracle | same | `fix.ui.missile_evasion` |
| V178 | scan window of a planet in a battle | the blocked damage is the planet's shield plus the owner's best ship shield (0x317D5); that sum protects only standing defences, the colony has the planet's shield alone ([`combat.md`](combat.md) 7a) | verified, damage: oracle | same | `fix.ui.planet_shield` |
| V179 | ship window, Tactical Combat off | the damage of hull and armour is one number and is taken from the structure alone: "-8 of 4", armour whole | verified | same | `fix.ui.strategic_damage` |
| V180 | invasion, computer empire at the two highest levels | lists the bonus of the level (text E 0x7B) and leaves it out of the strength shown (0xB896D); the fight uses it | verified (played invasion) | same (#805) | `fix.ui.troop_numbers` (#855) |
| V181 | invasion and garrison box, governor with the troop skill | his points count in the fight, but no line names him: 0xEC2AF stores colony byte +4 (always 255) as the officer. The garrison box of the own colony shows the strength without his points: 0xED713 adds them first, then 0xEC15C clears and writes that part of the block | verified (played invasion; own colony) | same (#843) | `fix.ui.troop_numbers` (#856) |
| V182 | box after a raid | the line of the attackers' bonus is written over ([`tactical-boarding.md`](tactical-boarding.md)) | verified (oracle) | same | `fix.ui.raid_attack_bonus` |
| V183 | race statistics | a card has room for the government and ten traits, more are cut off | verified | same | `fix.ui.race_traits_all` |
| V184 | race picks chosen again | the price of the owned step is taken with the choice of the trait before it (0x5B229, one flat table of 27 prices; the first trait takes the government byte, 0 = the byte before the table, a 0), so steps that fit stay closed | verified | same (#802) | `fix.newgame.mutation_choices` (#859), changes play |
| V186 | small maps | a brown star always has the grey marker, also with a colony (0x90C4F) | verified | same | `fix.ui.brown_star_owner` |
| V188 | fleets screen and ship officers page | another fleet: the bar is placed with the height of the fleet before (fleets), or goes to the top while the list stays scrolled (officers); a click on a fleet of the officers' small map empties the bar's record, then the list cannot be scrolled | verified (memory and pictures) | same (#803) | `fix.ui.fleet_scroll_bar` (#861) |
| V189 | system list of the colony screen | the smallest pictures of the first three climates are swapped in the file (entries 11, 16, 21 of `COLSYSDI.LBX`: should be 21, 11, 16) | verified | same | `fix.ui.tiny_planet_icons` |
| V190 | scrapping a ship another empire built | an empty computer slot is technology 0 and can be drawn: a message without a name; one weapon in two slots can be named twice (0x72B33) | verified | same (#842; names #841) | `fix.ui.scrap_message` (#863) |
| V192 | ship window opened on the map | "captured" stays in the shared record (+0xB0) after a captured ship was looked at in a battle; the loader for the map (0x4CB1E) does not clear it | verified (played: capture, scan, another game loaded) | same (#804) | `fix.ui.captured_label` (#864) |
| V197 | races screen, one leader skill | a percent sign behind points that are added to a roll of 1 to 100 | verified | same | `fix.ui.spy_points` |
| V198 | turn summary with "only serious reports" | a ship or building sold for money does not open it; the refund also hides the warning of an empty treasury | verified (played turn) | same | `fix.ui.serious_reports` |
| V199 | fleets screen, F5 | takes an unexplored star as the goal of all relocations and names it; the normal way refuses it | verified | same | `fix.ui.relocate_unexplored`, changes play a little |

**Not reproduced:** an empty box in the research choice after a finished research and a lucky event in one turn (V191): three combinations gave a proper list (the event that completes the
research; a technology gift of the field in work, of the target itself; a gift of another field was not tried). Part of a star box in bright green (V187): never seen, no state known. **Not reachable as far as known:** a
negative final score (V200): 11,401 points x 300 percent read -31333, but the parts of a real game stay far below the 10,923 points that needs (estimate).

### 2.8 Reported faults: crashes, freezes and the making of a galaxy (#654, 2026-12-24)

Reports from fan patch lists, each checked in the original 1.31. "Played" = the running game (DOSBox, own instance) or whole turns of its own code in the routine oracle.

| Report | Original does | Mark | Repair |
|---|---|---|---|
| a turn never ends (blockaded world without food) | see L5 | verified, played | repaired in both modes, no switch (#879) |
| freeze after a change of the build queue | REPEAT BUILD, a special colonist (-4 .. -6), answer NO to the question about room: the repeat marker (-10) is added alone. With OK and NO to the next question it is committed as the first item, and the colony screen (0xBDD2F) takes it for an unknown product and waits for a key at every picture | verified, played | `fix.ui.lone_repeat` |
| long raid report | the text is built in 500 bytes on the stack (0x37308); once it is longer, a part is copied onto itself and the copy never ends. Needs about 16 different parts hit (8 weapon kinds, 8 devices): a late design of a player that the computer raids; its own ships have at most 11 parts, monsters and the guardian cannot be boarded | verified (oracle, raid routine with the real texts, ship made by hand); not played | none: our text has no limit (`none.combat.long_raid_report`) |
| German: end an alliance with a third empire | the heading of the list (JIMTEXT 73) has 40 letters, the buffer takes 38 (0x19042); the text loader 0x249F9 ends the program | verified, played (German 1.31; English control) | none: our text has no limit (`none.diplomacy.long_list_heading`) |
| French: scrapping a ship | the texts H 0x80 / 0x81 have one place more than values; the number of ships is read as an address in low memory: a gap or an odd character, no crash (Spanish: the same texts, not run) | crash refuted, played (French 1.31) | `fix.text.scrap_question` |
| Italian: crash when texts are loaded | the program accepts only its own version of the string table (`setup.md`); no fixed text load found is too long | open | - |
| system window freezes, leaders without ships, scrolling many ships, council ruling refused, random crash with sounds | not seen in the tries of `local/ops/tasks/654/result.md` | open | - |
| wormhole to the guarded star | a wormhole without a partner gets partner 0 = that star, one way (0x8D896) | verified (a save of the original; 1 of 55 galaxies) | `fix.galaxy.lone_wormhole` (built, #880) |
| star beside a nebula counts as inside, or the reverse | the picture is read 4 bytes too early (0xEB9C8), so the test looks 12 units left of the star | verified (45 galaxies of the original: 14 marked stars on dark pixels, 16 unmarked on bright ones) | `fix.galaxy.nebula_mark` (built, #881) |
| no planet near the home world | the promise is made before the guarded star changes places and before the steps of later homes | verified (one new game: only the guarded star is near); none at all: model only | `fix.galaxy.neighbour_promise` (built, #882) |
| home worlds moved on very full maps | with 250 bodies the table is packed (0x8BC39) and the home colony keeps its old planet number | static; refuted for 1.31, no map gets there (at most 173 in 814 model galaxies) | - |

### 2.9 Reported faults: several players (#655)

Reports of players and fan patches (the numbers P... are the lines of the website's comparison), checked 2026-12-24. *verified (oracle)* = the original's own code in the routine oracle; *verified (DOSBox)* = seen in the
running game; *read* = only in the code. **No network game was run**, that needs two linked instances. OpenMOO2 has no network play yet and will let one computer decide, so the network rows need no switch; they are
notes for its design.

| ID | Where | Original does | Mark | Classic | Fix option (proposal) |
|---|---|---|---|---|---|
| P80 | network battle, both computers calculate it | before a battle the host sends star, ships, leaders, colony and the 212 technology states of both sides (0xF88D8, 0xF8F98), not the race's picks: after a mutation in the same turn the opponent calculates with the old ones | read | - | - |
| P81 | network, several battles at once (0xEAAA1) | one state entry per owner number, a kind of monster is one owner: two battles against the same kind share it | read | - | - |
| P83 | network battle, mine field (0x3868F) | the damage is rolled at the set-up, the state of the random numbers comes only with the first order | read | - | - |
| P84 | a dismissed leader | 0x933F2 raises him to the next level, 0xF83B7 (the host, for a leader who is missing in a player's orders) does not | verified (oracle), the way through the network read | - | - |
| P86, P91 | network battle, boarding by hand (0x459E7) and on AUTO (0x2BF73) | when no marine arrives (slider at 0; special 0x23 against special 7, which lets a third through) the order is not sent, but the routine waits for the other computer (0x3FBFE): both wait for ever | verified (oracle, 84 calls), the waiting of the other side read | - | - |
| P88 | network, B1 | the mark of a found system special is not part of what a player sends, so the host always runs into B1 | read | - | `fix.specials.claimed_system_keeps_planets` (exists) |
| P90 | several humans at one computer, automatic save | loaded with everybody done, the turn runs before any map has opened; the right button still means "cancel" (word 0x17C4B0 = 0), so a ship in a battle cannot be turned | verified (DOSBox) | same (#868) | `fix.ui.right_button_after_load` |
| P93 | surrender to another human | **refuted**: colonies, ships and money are handed over at the end of the turn (0xE4DC9) | verified (DOSBox, oracle) | same | none |
| P94 | exchange of two humans (0x27094) | a technology the value routine rates 0 for the receiver is missing: an older one of seven kinds when he knows a better one | verified (oracle, recorded late turns: 1 of 28) | same | `fix.diplomacy.human_exchange_list` (n) |
| P95 | leaders screen, several humans | opens on the page the human before has left ([`hotseat.md`](hotseat.md)) | verified (DOSBox) | same | none needed (the Remake keeps it per human) |
| P205 | ground fight with nobody on one side | **refuted**: a side without troops is beaten before the first round, no count goes below zero | verified (oracle, 400 fights) | same | none |
| P206 | colonies list, stars of the small map | **refuted**: they take no click. The routine behind them (0xC47C1) would never end with fewer than ten colonies | verified (DOSBox) | same | none |
| P207 | build queue, androids with repeat (0xE36DF, 0xBAA3B) | **refuted** for a player: when the android replaces a colonist on a full planet, item and marker are emptied, but the queue closes up by one place only: [-4, -10, 1, 2] becomes [-1, 1, 2]. Window 13 of the turn opens that colony by itself and RETURN closes the gap, so no turn is lost. Without the window (the oracle's turns) nothing is built any more | verified (DOSBox, oracle) | same | none |

### 2.10 Reported faults, checked: colonies, production, research (#651, 2026-12-24)

Reports of players and fan patches (the numbers R... are the lines of the website's comparison), each measured with the original's own 1.31
routines in the routine oracle on one save; *live* = also seen in the running game. The switch that repairs a fault stands behind it (built #766; what
it does: [`rule-options.md`](../design/rule-options.md)); Classic "None" does the same as the original. Corrected 2026-12-24 after a second look: a state set by hand counts only when a played turn can reach
it. *Played* = the state stands in a save of a whole game recorded in the original (DOSBox, one save a turn), or follows from one by ordinary orders
(R111 to R113: item 11 built; R115: colonists sent). R116 and R131 have no such way yet and are hypotheses.

| ID | Where | Original does | Mark |
|---|---|---|---|
| R103 | research box (U9) | **refuted** as a gain: the box writes 1 or 2 too much into the colony, the whole turn gives the same points with and without looks | verified; `fix.popup.colony_numbers` |
| R10 | build screen, NO to a special colonist with REPEAT BUILD on (0xB1715) | the repeat marker is added alone, also as the first line; with items behind it the colony screen then waits for a key at every picture and the game stands still | verified, live; `fix.ui.lone_repeat` |
| R105 | build screen, key B (0xB2542) | a line picked before the purchase stays picked, so a click in the lists puts the new item before the bought one, which gives it the bought production | verified, live; `fix.colony.bought_item_locked` |
| R107 | last item of a list (B4) | the surplus is kept as progress and the whole production of the turn is paid as trade goods too; `fix.turn.economy_step_first` | verified |
| R109 | who may settle (0xE6170) | only the kind of the first ship met (highest record) is noted: a colony ship hides an outpost ship when only bodies for outposts are free, an outpost ship hides a colony ship when only an own outpost is left | verified, live, played; `fix.fleets.settlers_together` |
| R110 | building 11 in the ship list (B16) | the entry stays one click too long, does not come back, and items in other colonies of the star are not counted; `fix.ui.queue_moves` for the first two | verified; the third by `fix.colony.base_needs_place` |
| R111 | building 11 | the list counts foreign outposts as free (0xAFE6E), the claim step only own ones (0xE60C8): the finished base is paid back at once, with a message | verified, played; `fix.colony.base_needs_place` |
| R112, R113 | founding question (0xFDB01) | when the star is full after a founding the other bases are paid back without a message; one YES to the give-up question, which names 100, gives back all | verified, played; `fix.colony.base_needs_place` |
| R133 | planet choice of a base or colony ship (0xC8981) | the planet of an outpost is accepted whoever owns it: the usual box with the colony's values, no word about the outpost; the record gets the new owner and becomes a colony, at peace and at war, and it holds after the next turn. Only humans found outposts (0xE607F is called by 0xFDB01 and 0x8A97A; 1373 outposts in 3147 saves, all a human's), so it needs a game of several humans, or a star handed over | verified live 2026-12-24 (recorded game G1, turn 13, star 51; by hand: the owner of the outpost, a bought item 11, the mark of an earlier NO); `fix.colony.base_needs_place` |
| R114 | selling a building (Q12) | when this colony was the last one calculated (its build screen was open, it got an order) the job memory keeps the old output of the people until another colony is calculated; right after loading the sale counts at once | verified, live; `fix.economy.job_memory` |
| R115 | colonists to another colony (0xBA5DA) | the farm test reads the fields of the colony they leave | verified (whole routine), played; `fix.colony.settler_job_check` |
| R116 | settlers (0xFED77) | only people whose own limit is not above the settler's are counted, so the routine lets a race with a lower limit into a full colony; built people (kind 8) are right | routine verified, **hypothesis** for play: no recorded game has such a colony; no switch: `none.colony.settlers_over_limit` |
| R117 | garrison (0xE3616) | with more people than the planet's size value a unit is trained every five turns and one is disbanded in the next | verified, played; `fix.colony.garrison_limit` |
| R118 | founding | the sums are made before the ship is removed (an outpost makes none): the used command points stay too high until the next calculation | verified, played; `fix.ui.points_after_landing` |
| R119 | building 16 (0xDF66F) | when the production does not cover the missing food the steps go on spending, one race is enough: -24 in a colony of 22 people with 2 workers | verified; `fix.economy.food_from_production` |
| R120 | refit windows | they show the stored cost of a new ship; the refit price stands only in the list afterwards; its lowest value (a quarter of the hull) has no government discount | verified; `opt.ui.refit_price_shown` |
| R121 | discount as a profit | not reproduced (**open**) | - |
| R122 | spy without room | 101 BC for 100 production, all spies leave the list, the item behind is lost | verified; `fix.colony.spy_without_room` |
| R123 | research without a target | the points of the turn are lost | verified, live, played; `fix.research.first_turn_points` |
| R124 | repeatable fields | cost 15000 + 10000 per finished level; the box shows 10000 more | verified; `fix.ui.repeat_cost_shown` |
| R125 | turn estimate (0xE1F24) | one turn too many while the points are not above the cost: 100 % beside 2 turns | verified, live, played; `fix.ui.research_turns` |
| R126 | technology rule (0x5E481) | race pick +0x8B0 excludes nothing; app 4 only gives the repair after a battle which the pick has already | verified (rule, battle end), played; no other reader: static; `fix.research.repair_tech_offer` |
| R127 | REFIT | needs the fields 22 and 23; after an early start warships can be built with 22 alone, REFIT waits for 23 | verified, played; `fix.design.refit_condition` |
| R128 | surrender (0xE4B5F) | hands over the apps 1 to 82 only (the number of fields as the limit). It happens in a long war between computer empires from turn 150 on (0x2670A; the heir can be the human on the levels 0 to 2, *static*), when the human refuses the council's ruling, or when he gives up | verified; `fix.diplomacy.surrender_technologies` |
| R130 | deficit scrapping (0xEDDF7) | the sums are made while the scrapped ship still counts: one ship more than needed when the money for the ships does not cover the debt (1 of 14 debts in recorded games) | verified, played; `fix.economy.scrap_count` |
| R131 | scrapping on the fleets screen (0x74AFE) | the sum is cut to 16 bits: 37500 gives nothing, without a question; 67500 gives 1964 | routine verified, **hypothesis** for play: the richest fleet at one star in 2412 saves would bring 3604; no switch: `none.fleets.scrap_refund_cut` |
| R132 | the capital, building 9 | **refuted**: after the home world is lost every other own colony can build it at once; only a home world without people whose building 9 still stands blocks it | verified |

## 3. The plural colony ship line (issue #167)

**Mechanism (verified).** The tooltip routine formats every line into one 200-byte buffer that sits at the lowest
address of its stack frame. Colony ships use two format strings; the singular call pushes the count as third argument,
the plural call pushes only buffer and format (the code of the plural branch has no count push, *static*). The
formatter's `%2d` therefore reads the next stack slot, which is **the first four bytes of the same buffer**. The
format starts with `%2d`, so the value is read before the formatter writes anything.

**What the buffer holds at that moment:** the text of the previous line formatted in this call: the last class line
(`"%2d %s"` of the highest hull class that has ships) if there was one, otherwise the **title** (owner race name + the
fleet word). The value is the little-endian 32-bit integer of the first four bytes of that text.

**Verification (2026-12-16, from the 2026-12-15 captures of the owner's PC, headless DOSBox, English 1.31, edited saves
at a star with several fleets):** with a class line `" 2 C..."` before it the line printed 1126183456
(= `20 32 20 43` little endian: space, digit, space, first letter of the class name); a fleet with only colony ships
printed 1818849876 (= `54 72 69 6C`, the first four letters of its owner's race name, the title being the last text). Both equal the prediction exactly. Two lines with
tens (`"12 C"`) would give `31 32 20 43`.

**Deterministic Classic behaviour:** yes, exactly reproducible, given the player's own texts (the value depends on the
language data: the first letters of a class name or of the race name). `ui::stack_leftover_count(previous_text)`
returns it; `load_star_system_popup_art(..., PopupOptions{.colony_ship_stack_leftover = true})` uses it for the plural
colony ship line (count 2 or more) with `previous` = the last class line else the title. Texts shorter than four bytes
(never seen) take 0 for the missing bytes (stand-in; the original would show stale stack bytes). Outpost and transport
lines get their count in the original and are unchanged. The default (`false`) prints the real count: the app sets the
flag from the option registry as soon as it exists: Classic with `fix.popup.colony_ship_count` off = true, everything
else = false.
