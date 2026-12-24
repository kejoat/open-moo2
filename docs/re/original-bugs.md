# Bugs of the 1.31 original and how Classic treats them (issues #166, #167)

Status 2026-12-19. Owner rule (2026-12-15, ADR 0006): **Classic with the bug-fix menu on "None" behaves exactly like the
original 1.31, bugs included** (endless loops, undefined values, out-of-range reads); every unintended bug gets a
`fix.<area>.<name>` option in Classic's bug-fix menu and in Remake. A fix is **recommended** (part of Classic's
"Recommended" preset) when it changes nothing in a game played without hitting the bug (owner's rule: "every fix
without gameplay change"); in Remake all fixes are in "Recommended" unless the owner removes one. The flags below are
**proposals** for the option registry; the owner decides (open-decisions 0.1 already fixes the 1.40b23 items).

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
| `combat_missile.cpp` stack hit loop (fault counter instead, same effect) | - | fault, loop ends |

## 2. Inventory

Columns: **Where** (own label or area), **Original does**, **Mark**, **Classic None** (how the remake reproduces it),
**Fix option**, **Rec.** (proposed "Recommended" in Classic: y = no gameplay change).

### 2.1 Endless loops (hang)

| ID | Where | Original does | Mark | Classic None | Fix option | Rec. |
|---|---|---|---|---|---|---|
| L1 | research chain walk (`research.md` 3.2) | A chain through field 0x4A (a self-loop nothing reaches) or field 0 loops for ever; no real chain does. Field 0 is reached when the random event that completes a research field (slot 18) hits an **empire without a research target**, which only a human who never chose one can be: the turn never ends | static; the event case in the oracle (7 of 35 long games, 2026-12-23) | guard `research.field_chain`: error instead of hang | `fix.research.chain_self_loop` (stop the walk) | y |
| L2 | AI research target pick (`research.md` 4) | With no finishable tech at any limit the limit widens for ever | static | guard `research.ai_pick_limit`: error | `fix.research.ai_pick_nothing_finishable` (AI picks nothing) | y |
| L3 | movement trip planner and ship ETA loop (`fleet-movement.md`, #139) | The step loop never reaches the destination if a step cannot get closer (nebula / lane rules with odd data); never seen in play | static (model) | guards `movement.trip` / `movement.ship_trip`: error | none needed: no state of a game reaches it (2.4) | - |
| L4 | ship design miniaturization chain (#148) | The chain follows field links; field 0x4A points to itself, so a design that asks for it never returns | static | guard `ship_design.mini_chain`: loop ends, fault + 1 | `fix.design.miniaturization_loop` | y |
| L5 | AI colony job loops (#140: hungry colony; `ai-colonies.md`) | Five loops that move pops between farm / work / science until the colony is balanced; no iteration limit | hypothesis (a state that needs a cap was never met) | guard `ai.colonies` (1e6 passes), the loop ends | none needed: no state of a game reaches it (2.4) | - |
| L6 | galaxy generator lane test and home-reach loop (`galaxy-generator.md`) | Two stars at the same spot (lane test) or a star that cannot move closer to the home star never end | hypothesis | `GenError` | none needed: no state of a game reaches it (2.4) | - |
| L7 | combat, missile / beam hit loop on a stack (`combat.md` 4, 7d, 13) | A stack whose unit has 0 hit points never leaves the damage loop (not reachable with armour; a divide fault in the draw routine) | static + oracle | `fault()`, loop ends | none needed: no state of a game reaches it (2.4) | - |
| L8 | combat, stack following itself (`combat.md` 7e) | A stack whose target is itself never returns from the move routine | static | not guarded | none needed: no state of a game reaches it (2.4) | - |
| L9 | tactical combat, the computer player's fire loop (`tactical-ai.md` 4) | a fire target that is dead but not removed (only an invented state, a ship dead from the start, has one) is chosen again and again and the slot loop never ends | static (model on invented states) | guard: the battle stops (`unsupported`) after 10000 passes | none needed | - |
| L10 | tactical combat, end of a battle (0x4B9E1, `tactical-ai.md` 13) | the drive of every ship that goes back into its campaign record gets one point after the other until the ship has a combat speed; there is no limit. A ship without any speed hangs the game: (a) combat speed 0 in the ship record (+0x60): every ship built with Tactical Combat **off** has it, so only a save whose option was switched afterwards gets here; (b) a ship that a holding beam of a **later** record still holds: only a battle that ends by the round limit (after round 50) with both ships alive leaves that state, so it is possible but very rare in play. Not causes: a destroyed drive (its points rise), a ship in a black hole (cleared just before), a captured ship (the capture lets the beams go) | (a) static + oracle (2026-12-18: the original's routine runs for ever there on a battle of such a save); (b) static | guard `combat.unload_drive` (65536 passes = every value of the word): the ship keeps its drive as it was, a turn note names it | `fix.combat.immobile_ship_end` (the beams let go, a ship without speed keeps its drive, no warning) | y |

### 2.2 Undefined values, stack leftovers, out-of-range reads

| ID | Where | Original does | Mark | Classic None | Fix option | Rec. |
|---|---|---|---|---|---|---|
| U1 | star popup, fleet tooltip, **plural colony ship line** (#138, #167, section 3) | passes no count to the formatter; prints the first four bytes of the line buffer as a number | **verified** (2026-12-15 captures, exact values 2026-12-16) | **exact**: `ui::stack_leftover_count(previous line)` | `fix.popup.colony_ship_count` (real count) | y |
| U2 | combat ship fire loop (`combat.md` 13) | Returns an unset local when no weapon slot held a weapon (whatever the stack held) | static | port returns its fixed result (0 = nothing fired); the stack value is unknowable | none needed: no state of a game reaches it (2.4) | - |
| U3 | combat player-record reads with owner -1 / 255 (fighter speed and attack, auto-resolve loader, colony defence damaging record -1; `combat.md` 13) | read the record just before the player or ship table. The one case play can reach: in a quick battle the colony's big battery (building 0x2A) looks for the enemy with the most hit points left; when **every** attacker came with at least as much damage as this battle gives it hit points (worn out in an earlier battle), there is none (-1) and its four hits go to the 12 bytes before the table, the header of the memory block | static + oracle (2026-12-19) | the four hits are lost without a draw and the battle goes on (until 2026-12-19 the port ended the battle there, which was wrong); the other reads: `fault()`, `RecordTable` returns the neighbouring record bytes | `fix.combat.out_of_range_reads` (the hits strike the next living attacker) | y |
| U4 | combat crew level above 4, defensive-fire divide by 9 - (range + 2) / 3 (zero for range bytes 25..27), raid divide by internal space 0, picture pointer for kinds above 4 (`combat.md` 7d, 13) | read past a table / divide fault; all unreachable with valid data | static | fault counter, result 0 | none needed: no state of a game reaches it (2.4) | - |
| U5 | random events, victim picker (`events.md` 4) | With no empire in the population range it removes a stale entry (uninitialised stack value) | static (oracle checked the avoided case) | the port's check avoids it; deterministic "no event" | none needed: no state of a game reaches it (2.4) | - |
| U6 | council vote, candidate bytes (`council.md` 3) | keep the previous value when nobody qualifies as second candidate; uninitialised at the first meeting | static | stand-in 0 (first meeting) | none needed: no state of a game reaches it (2.4) | - |
| U7 | galaxy generator, nebula kind repeat check (`galaxy-generator.md` step 2) | reads an uninitialised array, in practice never rejects | static | never rejects (kinds may repeat) | `fix.galaxy.nebula_kind_repeat` (a kind that is taken is drawn again) | n (changes maps) |
| U8 | espionage counters (`espionage.md`) | a treaty value above 6 would overflow the seven counters | static | not reachable | none needed | - |
| U9 | economy text paths (`economy.md` quirks, `colony-screen.md` "Boxes", #264) | the research box of the colony screen counts special bonus 10/11 once more, in twentieths per scientist (text, and colony +0xEB until the next recalculation; the turn is right). The boxes print a fraction without the zeros after the point: .05 reads .5. The food box is right: it works its total out again before it adds the replicated food | verified (captures 2026-12-19; the written field static) | shown as in the original; the box never writes the game | `fix.popup.colony_numbers` | y |
| U10 | per-race production caches (`economy.md` quirks) | keyed by colony and empire only; stale values if the same colony is recomputed right after a change (the pass never does) | static | not modelled, not reachable | none needed | - |
| U11 | popup layout (`star-system-popup.md`) | mixes up sprite width and height for the sun position (same result for every class) | verified | kept (identical result) | none | - |
| U12 | AI fleet planner (`ai-fleet-planner.md` 6, 7; #192) | fraction compare 0xFEB70 divides by zero when a star's threat is 0 in one branch (idle fleets; 2 of 4,700 oracle variations); transports read the star mark one byte before a star's marks (the planner's stack); the monster target reads an unset value for a colony of a dead empire | verified (oracle) / static | fault counter `AiFleets::misc_faults()`: the star counts as not better, the byte as 0, the colony is skipped | `fix.ai.fleet_zero_threat` (no effect on valid data) | y |
| U13 | AI defence planner (`0xD9A7E`, step 14; #172) | the "first cover" of a star is a local table that is only set on some paths; left unset, it holds what an earlier pass left on the stack and decides which drive speed a ship gets on record | verified (oracle, 2026-12-19, 1 ship in 1 of 182 changed saves; 2026-12-23: 2 of the first 150 turns of two games played by a human went another way for this reason, the oracle gives the recorded turn exactly with small positive bytes on the stack and the port's turn with 0 or 0xFF; the same for 5 more turns of two later games, #235: a lone ship that blocks a star leaves it, and the save loaded fresh into the original gives the port's turn; and for six turns in a row (96 to 101) of one of them, where a battleship stayed that the port and the fresh load send away; turns 95, 102 and 103 of the same game equal in every compared byte with this one byte set, #410) | a fixed stand-in (255) | none | - |
| U14 | freighter box of the map (`galaxy-map.md`, #243) | with every freighter in use the click prints the text of another box (H string 230 instead of 236); in the box the key `+` takes a freighter away and `-` adds one | **verified** (2026-12-19 captures and slider values) | kept with the option off | `fix.popup.freighter_box` (right text, keys as labelled) | y |
| U15 | fleets screen, RELOCATE to a guarded star (`fleets-screen.md` "Orders", #248) | the question has three places for names but gets two, the third prints whatever is on the stack | static | the third place stays empty | none needed | - |

### 2.3 Logic bugs and exploits (reachable in play)

Fixed by 1.40b23 (`fixes-140b23.md`; numbers are that file's; the owner's decision per item is open-decisions 0.1):

| ID | 1.40b23 item | Original does | Mark | Classic None | Fix option | Rec. |
|---|---|---|---|---|---|---|
| B1 | 5 (claimed system special) | The turn after a ship claims a system special, the reset wipes the **planet specials** of that system (an AI looting a relic home loses its bonus; a human keeps it) | verified | exact | `fix.specials.claimed_system_keeps_planets` | y |
| B2 | 3 + 6 (consumed colony / outpost ships) | A stale fleet list lets a ship that founded a colony fly on ("cloned") | verified (synthetic state) | exact | `fix.fleets.consumed_ship_revive` | y |
| B3 | 4 (repeat after purchase) | Cancelling the repeat of an item bought this turn keeps the money as stored production | static | exact | `fix.colony.repeat_cancel_after_purchase` | y |
| B4 | 12 (end-of-turn order) | The player economy step runs after the colony step ("free cash" exploits; breakthrough after combat) | verified | exact (1.31 order) | `fix.turn.economy_step_first` | n |
| B5 | 13 (home system planets) | The generator makes `3 - count` attempts, each may re-roll an occupied orbit: 3 is a target, not a guarantee | verified | exact | `fix.galaxy.home_planet_minimum` | n |
| B6 | 7 (cloaks on the map) | stealth value read from the damaged-specials field instead of installed specials: cloaking does nothing on the galaxy map | verified | exact | `fix.map.cloak_hides_ships` | n |
| B7 | 1 (cloak update owner filter) | with ship initiative only player 0's cloak states advance (tech #209 never wears off for others); their fired state and point-defence range stay too | verified (oracle, `tactical-ai.md` 19) | exact | `opt.tech.cloak_expires_for_all_players` (Remake) | n |
| B8 | 14 (tech #113 with ship initiative) | with initiative on the destroying special only holds a ship | verified (oracle, `tactical-ai.md` 19) | exact | `opt.combat.special_destroys_with_initiative` (Remake) | y |
| B10 | fleet panel after a move (`fleet-panel.md` "After an order", #248) | looks up the ships that stay by the wrong number (a place of the grid used as a rank of the ship table), so after a split it often shows the ships that were just sent | **verified** (seven captures, 2026-12-19) | exact | `fix.ui.panel_after_order` (shows the ships that stay) | y |
| B11 | fleet panel, transport button with no transport marked (#248) | prints the text of another box (H 0x20 instead of 0xE3) | **verified** (2026-12-19) | exact | `fix.ui.no_transport_text` | y |
| B13 | fleet panel on the right side of the map (`fleet-panel.md` "Opening and closing", #285) | places the box with the width of the panel shown before (200 before the first), so the second small panel stands 2 pixels further right than the first | **verified** (captures of a second and a fourth panel in a row, 2026-12-19) | exact | `fix.ui.panel_place` (always the first place) | y |
| B14 | icon rows of the score screen (`hall-of-fame.md` "Icon rows", #235) | an empire with fewer than 16 people shows the first inhabitant of the first colony of the game in the rest of its row (wrong variable tested); fewer than 16 captured colonists show race 0 first (unused places are sorted too) | **verified** (people: captures and memory image, 2026-12-22), static (colonists) | exact | `fix.ui.score_icons` (only the right races) | y |
| B15 | colonies list (`colonies-list.md` "Moving colonists", #235) | colonists still in hand when the list is left are employed again without a calculation: the colony's and the empire's stored sums lack their work until the next one | **verified** (saves, 2026-12-23) | exact | `fix.ui.list_put_back` (calculates at once) | y |
| B16 | moving in the build queue, building 11 in the ship list (`build-screen.md` "Editing", 0xB230D, #235) | the item and its repeat marker are removed twice: the item behind the pair is lost; an item moved onto a repeated one from before gets between it and its marker; building 11 stays in the list after the last free planet is taken, a click on it then adds the entry below | **verified** (routine run for all queues; two saves, 2026-12-23) | exact | `fix.ui.queue_moves` (item and marker move as one, the list follows the queue) | y |
| B12 | report of an automatic battle in other languages (`turn-reports.md`; #262, #272) | names monsters and invaders with English words of the program | **verified** (German data, 2026-12-19) | exact (the words of the data's English table) | `fix.ui.battle_report_names` (display only) | y |
| B9 | 2, 10, 11, 15 (crash guards, custom race picture, VESA, multiplayer buttons) | fleet icon chain walks past a garbage head; button / picture slips | static | walks use bounds checks always; UI details as the original | `fix.ui.race_selection_custom_button`, `fix.fleets.chain_bounds` (no effect on valid data) | y |

More logic quirks found by the ports (kept in Classic; none proposed as "recommended", all change results of play):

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

### 2.4 Places no state of a game reaches (no switch)

A switch without any effect is not offered (#239, 2026-12-19). These entries were in the rule option list as "not
implemented yet" and were taken out after the code was read again (*static*, 1.31; tests in
`tests/sim/rule_fixes_2_test.cpp` where a check is cheap). The guards and fault counters of section 1 stay.

| ID | Former option | Why nothing can get there |
|---|---|---|
| L3 | `fix.movement.endless_trip` | a step moves at least 30 units along the line and never past the target on either axis; nebulae and net zones stop a step only after its first 30 units. So every step brings the ship nearer and the trip ends (test over the extent of the largest 1.31 map) |
| L5 | `fix.ai.colony_job_loop` | four of the five loops use up a pop or buy an item in each pass. The loop of the hungry colony adds farmers up to the farm limit (+0xE0), which is 255 whenever a farmer makes food (+0xDD) and 0 otherwise; both are written together by the colony pass of the turn, which runs before the AI step and after every loss or event |
| L6 | `fix.galaxy.endless_loops` | two stars at one place give the lane test a 0 that leaves the routine before its loop (test); the star that is moved towards its home gets 10 units nearer on the longer axis in each pass until it is inside the limit |
| L7 | `fix.combat.zero_hp_stack` | a unit has at least 1 hit point with every armour, missile kind and fighter kind of the tables |
| L8 | `fix.combat.self_following_stack` | a stack gets a target in three places only: the launch (its own record is still free, so it is no target), the destruction of its target (every follower gets a ship) and the retarget routine (always a ship) |
| U2 | `fix.combat.no_weapon_result` | the result is set by every slot that holds a weapon, and only the computer player reads it, after it has found a target for a ship with a working weapon |
| U4 | `fix.combat.unreachable_faults` | crew levels end at 4, the range byte at 24, and a ship with a part to raid has internal space |
| U5 | `fix.events.victim_none` | the stale entry is read only when two or more empires stand in the list and none has a population below the search's start value of 32000; empires without population were taken out of the game before |
| U6 | `fix.council.candidate_unset` | needs more than two living empires of which at most one has any population; an empire without a colony has left the game at step 25, before the council. The bytes lie in static memory, and the port keeps their old value as the original does |

The community catalogue lists roughly 100 more rule bugs (combat specials, boarding, spies, build queue, AI ...) found
by that team in 1.31; they are listed there with the ids B1-B55, C1-C14 and are **not re-verified here**. When the
remake ports such an area, its row moves into this table with a mark; until then Classic None is 1.31 as RE'd.

### 2.7 Reported faults: screens and controls (#653)

Reports of players (the numbers V... are the lines of the website's comparison), checked 2026-12-24 in the running English 1.31 (headless DOSBox, edited copies of one save) and
in our program with the same saves. *verified* = seen in the running original; *read* = only in the code. The Remake has the fault too, unless the row says otherwise. All options are
proposals and touch the display only, unless the row says "changes play".

| ID | Where | Original does | Mark | Classic | Fix option (proposal) |
|---|---|---|---|---|---|
| V169 | star box, line and filters of the fleets screen | the number of ships of a foreign fleet comes from all ships of that empire at the place (0xA432F), also those the viewer does not see (the small ships of a fleet on its way, a ship with a damaged stealth device); a filter can leave a fleet with an empty grid | verified | same | `fix.ui.hidden_ship_counts` |
| V171 | planets list with an officer who knows the galaxy (+0xE75) | a guarded star that was not visited is listed without the guard: a monster is only named when its ship is seen (0x7A47A) | verified | same | `fix.ui.unseen_guard` |
| V172 | facts box of a planet | food per farmer is halved and cut: 1.5 reads 1 | verified | same | `fix.popup.half_food` |
| V173 | race selection, sentence of the last custom race | half a food less reads 0, half a BC less reads 1: the first is cut, the second only tests for +1/2 (0x5BFEB); the race statistics are right | verified (played) | **differs**: no button for the last race (Remake too) | `fix.ui.race_sentence_half` |
| V174 | facts box of a planet, tolerant race | says "no extra maintenance" on the three bad climates; the economy step takes the 25 or 50 percent from this race, too (one colony, same turn with and without the trait: the same maintenance) | verified | same | `fix.ui.climate_upkeep` |
| V175 | planets list, heavy gravity race | shows 50 percent on a world with little gravity (0x9AF07); the economy and the facts box take 25 | verified | same | `fix.ui.gravity_penalty` |
| V176 | ship design | beam defence counts the engine upgrade twice, beam attack leaves special 5 out ([`ship-design-screen.md`](ship-design-screen.md) "Numbers") | verified | same | `fix.ui.design_bonuses` |
| V177 | ship window opened on the map | missile evasion takes half of the race's defence trait, the battle all of it (0x54E5B against 0x42DE8) | verified, battle: oracle | same | `fix.ui.missile_evasion` |
| V178 | scan window of a planet in a battle | the blocked damage is the planet's shield plus the owner's best ship shield (0x317D5); that sum protects only standing defences, the colony has the planet's shield alone ([`combat.md`](combat.md) 7a) | verified, damage: oracle | same | `fix.ui.planet_shield` |
| V179 | ship window, Tactical Combat off | the damage of hull and armour is one number and is taken from the structure alone: "-8 of 4", armour whole | verified | same | `fix.ui.strategic_damage` |
| V180 | invasion, computer empire at the two highest levels | lists the bonus of the level (text E 0x7B) and leaves it out of the strength shown (0xB896D); the fight uses it | verified (played invasion) | **differs**: the line is missing (Remake too) | `fix.ui.troop_bonus_sum` |
| V181 | invasion and garrison box, governor with the troop skill | his points count in the fight, but no line names him: 0xEC2AF stores colony byte +4 (always 255) as the officer. The garrison box of the own colony shows the strength without his points | verified (played invasion; own colony) | invasion the same; garrison box **differs**: with his points (Remake too) | `fix.ui.ground_governor` |
| V182 | box after a raid | the line of the attackers' bonus is written over ([`tactical-boarding.md`](tactical-boarding.md)) | verified (oracle) | same | `fix.ui.raid_attack_bonus` |
| V183 | race statistics | a card has room for the government and ten traits, more are cut off | verified | same | `fix.ui.race_traits_all` |
| V184 | race picks chosen again | the price of the owned step is taken with the choice of the trait before it (0x5B229), so steps that fit stay closed | verified | **differs**: opens them; the Remake is right | `fix.newgame.mutation_choices`, changes play |
| V186 | small maps | a brown star always has the grey marker, also with a colony (0x90C4F) | verified | same | `fix.ui.brown_star_owner` |
| V188 | fleets screen and ship officers page | another fleet: the bar is placed with the height of the fleet before (fleets), or goes to the top while the list stays scrolled (officers) | verified (memory and pictures) | **differs**: right; the Remake too | `fix.ui.fleet_scroll_bar` |
| V189 | system list of the colony screen | the smallest pictures of the first three climates are swapped in the file (entries 11, 16, 21 of `COLSYSDI.LBX`: should be 21, 11, 16) | verified | same | `fix.ui.tiny_planet_icons` |
| V190 | scrapping a ship another empire built | an empty computer slot is technology 0 and can be drawn: a message without a name; one weapon in two slots can be named twice (0x72B33) | verified | **differs**: no empty message, and the names are wrong (Remake too) | `fix.ui.scrap_message` |
| V192 | ship window opened on the map | "captured" stays in the shared record (+0xB0) after a captured ship was looked at in a battle; the loader for the map (0x4CB1E) does not clear it | verified (played: capture, scan, another game loaded) | **differs**: never (Remake too) | `fix.ui.captured_label` |
| V197 | races screen, one leader skill | a percent sign behind points that are added to a roll of 1 to 100 | verified | same | `fix.ui.spy_points` |
| V198 | turn summary with "only serious reports" | a ship or building sold for money does not open it; the refund also hides the warning of an empty treasury | verified (played turn) | same | `fix.ui.serious_reports` |
| V199 | fleets screen, F5 | takes an unexplored star as the goal of all relocations and names it; the normal way refuses it | verified | same | `fix.ui.relocate_unexplored`, changes play a little |

**Not reproduced:** an empty box in the research choice after a finished research and a lucky event in one turn (V191): three combinations gave a proper list (the event that completes the
research; a technology gift of the field in work, of the target itself; a gift of another field was not tried). Part of a star box in bright green (V187): never seen, no state known. **Not reachable as far as known:** a
negative final score (V200): 11,401 points x 300 percent read -31333, but the parts of a real game stay far below the 10,923 points that needs (estimate).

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

## 4. Fix ids for the option registry (`feat-rules-window`)

Area groups for the Classic bug-fix menu, with the proposed "Recommended" flag (y = no gameplay change). Ids as in the
rows above; one line each.

y (recommended): `fix.research.chain_self_loop`, `fix.research.ai_pick_nothing_finishable`,
`fix.design.miniaturization_loop`, `fix.combat.immobile_ship_end`, `fix.popup.colony_ship_count`, `fix.popup.freighter_box`,
`fix.popup.colony_numbers`, `fix.combat.out_of_range_reads`, `fix.specials.claimed_system_keeps_planets`,
`fix.fleets.consumed_ship_revive`, `fix.colony.repeat_cancel_after_purchase`, `fix.fleets.chain_bounds`,
`fix.ui.race_selection_custom_button`, `fix.ui.panel_after_order`, `fix.ui.no_transport_text`,
`fix.ui.battle_report_names`, `fix.ui.panel_place`, `fix.ui.score_icons`.

n (only in "All", they change results of play or maps): `fix.galaxy.nebula_kind_repeat`, `fix.turn.economy_step_first`,
`fix.galaxy.home_planet_minimum`, `fix.map.cloak_hides_ships`, `opt.tech.cloak_expires_for_all_players`,
`opt.combat.special_destroys_with_initiative`, `fix.combat.damage_quirks`, `fix.ai.colony_worth_flags`, `fix.research.ai_quirks`,
`fix.design.tech_of_player_zero`, `fix.newgame.advanced_start_lists`, `fix.galaxy.generator_quirks`,
`fix.economy.wide_counters`, `fix.combat.explosion_draws`, `fix.combat.screen_independent_rules`, `fix.economy.job_memory`
(it changes the colony output of the turns where the remembered values are stale), `fix.invaders.tables_in_save` (a loaded
game goes on with the invaders' cut costs, so they are stronger than in 1.31).

The endless-loop ids (L1, L2, L4, L10) have a **trivial effect in Classic** (the guard already ends the loop with an error; the
fix replaces the error by the sensible result); the registry can ship them as one group "Endless loops" if the owner
prefers fewer menu lines. Only the `y` fixes that are reachable in play need to be separate lines (B1-B3, U1, U9).

## 5. What is implemented in this change

- `core::LoopGuard` and its use at the sites of section 1 (tests: `tests/core/loop_guard_test.cpp`).
- `ui::stack_leftover_count`, `PopupOptions` and the plural colony ship line (test in `star_system_popup_test.cpp`).
- Not done: the option registry wiring (another agent), a live re-run of the tooltip (the 2026-12-15 captures already
  hold two exact cases), the unverified community catalogue entries.
