# Turn sequence of the original 1.31 (issue #134)

The exact order of everything that happens when a turn ends, which random draws each step makes, and in which order the
empires and records are visited. This is the blueprint for the remake's turn loop (the models of the single areas are
listed in the table; this page says where they run and in which order). Addresses are Ghidra addresses of the English
1.31 `ORION2.EXE` (as in [`labels.csv`](labels.csv)); names are our own labels. The random stream: [`rng.md`](rng.md).

**Sources and verification.** Static reading of the end-of-turn routine (`turn_end_sequence`, 0x136B3) and its callees in
a private Ghidra copy, and **recordings of real turns in the running original** (2026-12-15, headless DOSBox Staging
0.83.1, English 1.31 install, instance 3): the RNG hook of [`rng.md`](rng.md) records every `rnd(n)` with the address of
the calling instruction, and a second kind of hook puts a marker (call site and first argument) in the same ring before
every call instruction of the end-of-turn routine and of the routines it calls that draw numbers or have a label. So each
draw is tied to the step that was running and to the routine that drew. **Verified (10 complete recorded turns from
8 different saves (plus two that stop in the battle dialog of step 25), 2 to 5 empires, stardates 3500.1 to 3530.0):** the draws of a whole turn form an unbroken
chain (every recorded state is the previous one stepped by `rnd(n)`, so no draw is missing), every draw was made by a
routine that lies in the static call tree of the step it ran in, and the 54 step runs came in the order of the table.
**Part 3 (#152, 2026-12-15)** added a played battle (twice, identical), fleets of 22 and 82 against 21 and 81 ships and a refused
council ruling on 1.31, and the same turns on 1.40b23 (plus two pinned-state big fights) and on the community 1.50 (sections
3a, 3b). Tools: [`turn_seq_record.py`](../../original/tools/turn_seq_record.py) (hook and recorder),
[`turn_seq_annotate.py`](../../original/tools/turn_seq_annotate.py) (annotation and checks),
[`turn_seq_steps.py`](../../original/tools/turn_seq_steps.py) (the step table as data),
[`turn_seq_tables.py`](../../original/tools/turn_seq_tables.py) and
[`turn-sequence-routines.csv`](turn-sequence-routines.csv) (address ranges of the routines that draw).

## 1. What runs around the turn routine

The TURN button leads to `turn_advance` (0x13870, see [`council.md`](council.md) and `endgame` in `labels.csv`):

1. Game modes 0 and 1: the **auto-save** routine (0x13822): when auto-save is on and the stardate counter is a multiple of
   4 (1 in the network modes 2 and 3) the current game is written to the auto-save slot. *Verified* 2026-12-24 (#920) for one human: the turn of 35004 wrote it with that date, the
   turn of 35005 wrote nothing; the network modes are only read.
2. A check of the tables (0x78E67): do the orbits of every star and the planets name each other? It changes nothing (*read*; it was taken for a
   "processing" display before).
3. **`turn_end_sequence`** (0x136B3): the 51 call sites of the table below, in this order, each run once per turn (the
   per-empire loops are inside the steps, except step 47, which is a loop of the routine itself).
4. After it, in modes 0 and 1 with the end suppression byte 0: the end-of-game checks (no human left, one empire left,
   council winner, Antares: [`council.md`](council.md), `turn_advance` in `labels.csv`, model `endgame.py`), then the
   score screen. Finally the per-empire "message shown" bytes (+0x2D) are cleared.
5. The new turn starts: the research choice dialog, the news and the leader offer dialogs of the next player.

Everything that changes the game state in a turn happens inside item 3. **All steps draw from the one stream; there is no
other random source** (the recordings show no draw before the first step of the routine; the only draws after the last
step are the news text and a screen effect of the next turn's dialogs, section 3).

## 2. The steps

Columns: **#** call number in the routine, **site** the address of the call instruction, **routine** the called routine,
**label** our name, **runs when** the condition of the call (empty = always), **order** how the step visits empires and
records (verified in the recordings where the sections below say so, otherwise read from the code), **draws seen** the
number of `rnd` calls per turn in the recordings (a range when it varies), **draw routines** which routines drew with
which `n`, **static** the number of routines in the step's call tree that contain a draw (a step can draw there in turns
the recordings did not cover), **model** the file under `original/tools/` that models the step. *Hypothesis* in a note
means the role was read from the code only.

| # | site | routine | label | runs when | order | draws seen | draw routines | static | model | note |
|---|---|---|---|---|---|---|---|---|---|---|
| 1 | `0x136c7` | `0x1191ca` | `screen_callback_assign` | game mode <= 1 |  | 0 |  | 0 |  | installs the progress callback |
| 2 | `0x136cc` | `0xeeb3a` | `turn_progress_slices` |  | players ascending | 0 |  | 0 |  | verified (oracle, 2026-12-19, section 3c): divides the 100 places of the message list among the living empires; nothing to do with a progress bar |
| 3 | `0x136e3` | `0x63d92` | `fn_invader_turn` | race 13 option on and their stop byte 0x1911B0 is 0 |  | 0..n | attack roll `rnd(200)`, victim, stars, places | 5 | `invaders.py`, C++ `invaders.cpp` | verified (oracle, #192; section 8) |
| 4 | `0x136e8` | `0xdcbb0` | `player_picks_restore` |  | players descending | 0 |  | 0 | `turn_small.cpp` | verified (oracle, 2026-12-19) and ported: the race picks a human chose again count from the next turn on (section 3c) |
| 5 | `0x136ed` | `0xd3d34` | `ai_compute_data` |  | colonies, stars, empires | 8..100 | `ai_empire_ratings` n=2 | 1 |  | AI data pass; 100 draws rnd(2) through ai_empire_ratings |
| 6 | `0x136f2` | `0x1ffed` | `diplomacy_pending_actions` |  | ordered pairs | 0 |  | 4 | `diplomacy.py` |  |
| 7 | `0x136f7` | `0x1fd80` | `diplomacy_war_memory_update` |  | AI outer, human inner | 0 |  | 1 | `ai_fleets.cpp` | verified (oracle, 2026-12-19) and ported: every AI notes the best colony to attack of each human it has met and can reach, every other pair gets -1 / 0 / 0 (section 3c) |
| 8 | `0x136fc` | `0x5090c` | `diplomacy_turn_begin` |  | ordered pairs | 16..100 | `diplomacy_relax_relations` n=5 | 1 | `diplomacy.py` |  |
| 9 | `0x13701` | `0x252a7` | `diplomacy_ai_planner_pass` |  | AIs and pairs, see diplomacy.md 6 | 1..16 | `diplomacy_ai_ai_treaties` n=170,250, `diplomacy_ai_war_planner` n=100 | 19 | `diplomacy_ai.py` |  |
| 10 | `0x13706` | `0x4dd6b` | `diplomacy_attitude_drift` |  | pairs i < j, then ordered pairs | 11..70 | `diplomacy_attitude_drift` n=2,4,105 | 3 | `diplomacy.py` |  |
| 11 | `0x1370b` | `0xd7439` | `ai_leader_turn` |  | AIs descending (V) | 0 |  | 4 | `leaders.py` |  |
| 12 | `0x13710` | `0xcfcb6` | `ai_empire_needs` |  | empires, then ships descending (V) | 2..9 | `ai_compute_needs` n=2,9,10,100 | 1 | `ai_colonies.py` |  |
| 13 | `0x13715` | `0xd6f67` | `ai_colony_planner_pass` | personality byte not 100 | AIs descending (V) | 5..15 | `ai_extra_farmers` n=10, `ai_empire_building_planner` n=700, `weighted_pick` n=333,933,1533, `weighted_choice_u16` n=1, `weighted_pick_u8` n=55, `ai_freighter_top_up` n=50 | 10 | `ai_colonies.py` |  |
| 14 | `0x1371a` | `0xdbb29` | `ai_fleet_pass` |  | AIs descending (V) | 0 |  | 8 | `ai_fleets.py` | the fleet planner of every AI empire (missions, colony ships, defence, transports, idle fleets) and the monster moves; oracle-verified whole (#192, [`ai-fleet-planner.md`](ai-fleet-planner.md)) |
| 15 | `0x1371f` | `0xe67f6` | `ai_colonise_pass` |  | AIs descending (V) | 0 |  | 4 | `ai_colonise.cpp` | stars an AI controls alone: an id-11 building (building 11) or a colony ship in orbit founds a colony on the best free planet; no free planet: each base refunded half its cost (founding verified 2026-12-16; the refund verified with the oracle 2026-12-19: 320 refunds in 91 changed states, section 8) |
| 16 | `0x13724` | `0xdca69` | `ai_research_pass` |  | AIs descending (V) | 8..100 | `ai_empire_ratings` n=2 | 3 | `research.py` | ai_empire_ratings (100 draws rnd(2)), then ai_tech_select per AI; an AI that knows technology #62 takes its other race picks at once (verified, oracle 2026-12-19) |
| 17 | `0x13729` | `0xedf92` | `ships_remove_dead` |  | ships descending | 0 |  | 0 | `turn_small.cpp` | frees every ship in mode 7 and 8 like the retreat pass removal does (mode 5, star word 0xFFFF, the officer back to the pool); it **does not compact** the table, the owner bytes of free slots are step 35 (verified in the code 2026-12-16, #141 part 4b) |
| 18 | `0x1372e` | `0xfd81c` | `reports_clear` |  |  | 0 |  | 0 |  | clears the report count (0x1A3502), nine bytes at 0x1A3504, three single bytes behind them and the eight per-empire "interesting" flags (data 0x1A3124, save 0x31FC9); verified (oracle, 2026-12-19). The C++ loop clears the eight flags, the rest belongs to the messages |
| 19 | `0x13733` | `0x101e77` | `treaty_values_step` |  | empires descending, partners descending | 0 |  | 2 |  | ported in #141 part 5 (`treaty_values_step`): trade / research treaty values grow toward their targets, then the citizen counters per empire are recounted (verified); growth part verified 2026-12-17 (section 3c) |
| 20 | `0x13738` | `0xffeea` | `fleet_movement_pass` |  | ships ascending | 0 |  | 0 |  |  |
| 21 | `0x1373d` | `0x10192b` | `spy_turn` |  | empires descending, then shuffled (V) | 4..22 | `shuffle_bytes` n=1,2,3,4,5, `spy_contest` n=100, `spy_steal_tech` n=5,15,50,100,150,200,250,330 | 17 | `espionage.py` |  |
| 22 | `0x13742` | `0xe3fdc` | `turn_colony_step` |  | colonies ascending (V) | 4..36 | `util_shuffle16` n=1,2,3,4 | 10 | `economy.py` |  |
| 23 | `0x13747` | `0xe4dc9` | `absorb_pass` |  | stars, empires | 0 |  | 8 | `council.py` |  |
| 24 | `0x1374c` | `0xd574d` | `frame_stack_pop` |  |  | 0 |  | 0 |  | verified (oracle, 2026-12-19): releases the last mark of the memory pool (the working tables of the AI data pass); no game effect |
| 25 | `0x13751` | `0xe9d62` | `turn_battle_search` |  | stars descending, opponents by shuffle (V) | 8..20 | `shuffle_bytes` n=1,2,3,4,5,6,7,8, `battle_pick_opponent` n=1,2, `weighted_pick_u8` n=1 | 79 | `combat.py`, `battles.cpp`, `turn_small.cpp` | **ported (#187 part 4, section 9)**; builds the ship presence table (per star and empire, monsters), runs the battles and the retreat pass, and ends with the **star discoveries** (`0xe9927`, section 8) |
| 26 | `0x13756` | `0x2230a` | `random_event_step` |  |  | 1..5 | `random_event_step` n=29,40,512, `weighted_pick` n=4, `event_pick_colony_any` n=1 | 7 | `events.py` |  |
| 27 | `0x1375b` | `0x14a27` | `leader_crew_training_step` |  | ship slots 0..499 | 0 |  | 0 | `turn_small.cpp` | crew experience, see section 8 (verified: ship bytes +0x71 / +0x72 equal on the three turn pairs) |
| 28 | `0x13760` | `0x206a2` | `event_turn_effects` |  | event slots | 0 |  | 18 | `events.py` |  |
| 29 | `0x13765` | `0xed8bf` | `supply_recall_pass` |  | ships | 0 |  | 11 | `movement.py` | recall of ships parked beyond supply range (#137, oracle-verified) |
| 30 | `0x1376a` | `0xe2b31` | `econ_colony_pass` |  | colonies descending, empires ascending (food), colonies descending, empires ascending (sums) (V) | 0 |  | 0 | `economy.py` | first of two passes |
| 31 | `0x1376f` | `0xe4f49` | `turn_player_economy_step` |  | empires descending (V) | 2..47 | `research_turn_check` n=100, `routine_05fa87` n=20, `routine_0616a5` n=8, `routine_060b59` n=100 | 10 | `economy.py` | includes research_turn_check (research.py); at the end of each living empire it sets that empire's "interesting" flag when its s16 at +0xB0 or +0x38 is negative (#177) |
| 32 | `0x13774` | `0xe5097` | `star_blockade_pass` |  | stars, ships | 0 |  | 2 |  | verified (2026-12-17, #172): rebuilds the blockade masks (clear and set branch, live) and raises the relation event for a war pair; ported, oracle (#192) |
| 33 | `0x13779` | `0xff212` | `pop_transports_step` |  | empires descending | 0 |  | 0 |  | verified (oracle, #192): pops on their way between colonies: countdown, arrival, loss; ported |
| 34 | `0x1377e` | `0xe2b31` | `econ_colony_pass` |  | as above | 0 |  | 0 | `economy.py` | second pass |
| 35 | `0x13783` | `0x10011b` | `ship_slots_reserve` |  | colonies, ships | 0 |  | 0 |  | ported in #141 part 5 (`ship_slots_reserve`, verified on 3 pairs): owner bytes of the free ship slots |
| 36 | `0x13788` | `0x92fda` | `leader_experience_pass` |  | leader records | 0 |  | 0 | `leaders.py` |  |
| 37 | `0x1378d` | `0x934cf` | `leader_timers` |  | leader records | 0 |  | 0 | `leaders.py` |  |
| 38 | `0x13792` | `0xed44a` | `colony_ground_pass` |  | colonies ascending (V) | 0 |  | 13 |  | verified (oracle, #192): conquered pops that are not integrated may rise for their old empire; ported |
| 39 | `0x13797` | `0x580f5` | `ships_drive_upgrade` |  | ships ascending | 0 |  | 0 |  | verified (2026-12-17, #172): a ship of kind 0 in orbit with another drive than the owner's best known one gets that drive back (live poke); the repair at own colonies: oracle (#192); ported |
| 40 | `0x1379c` | `0xe64f4` | `star_controller_pass` |  | stars descending (V) | 0 |  | 0 | `turn_small.cpp` | the controller byte of every star (claim pass `0xe6170`), refund of the building-11 colonies, then the **reservation byte +1 of the free colony slots** (section 8; verified: stars and colonies tables equal on the three pairs) |
| 41 | `0x137a1` | `0xeb192` | `contact_recalc` |  | empires descending, stars descending (V) | 0 |  | 0 | `espionage.py`, `turn_small.cpp` | rebuilds the contact rows (+0x584) and range marks (+0x595) from the colony pairs, then the loss of contacts (section 8) |
| 42 | `0x137a6` | `0x50b57` | `diplomacy_first_contact` |  | humans | 0 |  | 1 | `diplomacy.py` | first meeting of a human with an empire: warflag, treaty cleared, bond, a relation event of the AI subject or a memo between two humans; no draws (verified by the step 44 draws of two recordings, section 8) |
| 43 | `0x137ab` | `0x10087d` | `star_hold_mask_update` |  | stars descending, empires descending | 0 |  | 0 |  | verified (oracle, #192): the hold mark goes when the empire is alone at the star; ported |
| 44 | `0x137b0` | `0x4eb06` | `diplomacy_ai_messages` |  | AIs | 0 |  | 16 | `diplomacy_talk.py` |  |
| 45 | `0x137b5` | `0x4dab2` | `diplomacy_turn_end` |  | pairs | 0 |  | 1 | `diplomacy.py` |  |
| 46 | `0x137cc` | `0x168af` | `council_trigger` | game mode 0 and end suppression 0 |  | 0 |  | 15 | `council.py` |  |
| 47 | `0x137d8` | `0x97a66` | `leader_offer_roll` | loop over all empires | empires ascending (V) | 0..11 | `leader_offer_roll` n=100, `leader_offer_pick` n=18,21,23,28,31,33,35,45,67 | 2 | `leaders.py` |  |
| 48 | `0x137e9` | `0xef827` | `event_messages` |  | colonies descending, stars descending (V) | 0 |  | 0 |  | verified (oracle, 2026-12-19, section 3c): the messages of the running events (no draws) |
| 49 | `0x137f8` | `0x92c87` | `leader_stranded_marks` | data word 0x17C374 == 0 | stars | 0 |  | 0 | `turn.cpp` | verified (oracle, 2026-12-19): changes nothing in 1.31, see section 3c |
| 50 | `0x137fd` | `0x10208a` | `history_record` |  | empires | 0 |  | 0 |  | `record_history` (`turn_history.cpp`): one value per graph and empire into the history arrays, rescales them, advances the history write position = the **turn number** (save 0x31C06); parity-verified on 3 pairs (#177) |
| 51 | `0x1381b` | `0x123e6c` | `mouse_field_table_set` | data byte 0x194196 == 0 |  | 0 |  | 0 |  | UI only |

The steps 30 and 34 are the **same routine** called twice, with the economy step 31, the blockade pass 32 and the transport
pass 33 in between. Step 47 is a loop of the turn routine over the empires (index 0 up), each iteration one call.

**1.40b23** moves `turn_player_economy_step` (31) to the front of the ten calls of steps 22 to 31 (the credit cheat fix,
[`fixes-140b23.md`](fixes-140b23.md) item 12); everything else in the table is the same. **Verified** by recordings in part 3
(section 3b); the community **1.50** reorders two more calls and adds two calls into its extension (section 3b).

*Static* (2026-12-28, #1994): the moved step changes more than money and research. The worth of the known technologies (graph,
ranking of the news), the warning of a nearly empty treasury and the mark for missing food or freighters then judge by the turn
before, and a lucky research event can complete once more the field that was finished a moment earlier. 1.40 was not watched.

**The end of an empire** is one look a turn (0xE4EB3), at the end of step 25. An exploding star (step 28) and a rising of
conquered colonists (step 38) come later, so whoever loses the last colony there plays on for one turn with nothing. The order
of the steps is *verified* (oracle); the case itself is a **hypothesis** (from the order, 2026-12-28, not played).

## 3. Random draws of a turn

A quiet turn of five empires (no battle, no event, no tech breakthrough) makes **about 460 to 500 draws**; the counts of
the steps are the same in every such turn (the numbers below are for five empires; a save with two empires gave 8 draws
for each ratings block and 16 for the relaxing of relations), which makes a port easy to check:

| Step | Draws | What |
|---|---|---|
| 5 `ai_compute_data` | 92 to 100 | `rnd(2)` from `ai_empire_ratings`: five sites, one per rating byte, each run for every living empire; the count depends on the records (92 in saves with fewer rating cases, 100 otherwise) |
| 8 `diplomacy_turn_begin` | 100 | `rnd(5)` of `relax_relations` ([`diplomacy.md`](diplomacy.md) 2a), four components of 25 ordered pairs |
| 9 `diplomacy_ai_planner_pass` | 16 | 12 x `rnd(250)` (the AI-AI treaty gate, `250 - 40 x difficulty`: 170 in a save with a higher difficulty) and 4 x `rnd(100)` (war planner), [`diplomacy.md`](diplomacy.md) 6.3 and 6.4 |
| 10 `diplomacy_attitude_drift` | 63 to 70 | `rnd(105)`, `rnd(4)`, `rnd(2)` per ordered pair ([`diplomacy.md`](diplomacy.md) 3.1 c) |
| 12 `ai_empire_needs` | 6 to 9 | `ai_compute_needs`: `rnd(2)`, `rnd(9)`, `rnd(10)`, `rnd(100)` |
| 13 `ai_colony_planner_pass` | 6 to 15 | extra farmers `rnd(10)`, freighter top-up `rnd(50)`, building planner `rnd(700)`, weighted picks ([`ai-colonies.md`](ai-colonies.md)) |
| 16 `ai_research_pass` | 92 to 100 | `ai_empire_ratings` again (the same block as step 5), then `ai_tech_select` ([`research.md`](research.md) 4.2) draws only when a pick is needed |
| 21 `spy_turn` | 10 to 22 | `shuffle_bytes` over the empire lists, then the contests `rnd(100)` and the stealing picks ([`espionage.md`](espionage.md)) |
| 22 `turn_colony_step` | 4 per colony | the shuffle of four items per colony: `rnd(4)`, `rnd(3)`, `rnd(2)`, `rnd(1)`, colonies ascending |
| 25 `turn_battle_search` | 13 to 20 | `shuffle_bytes` of the battle list and `battle_pick_opponent` draws; **a real battle adds its own draws** (section 3a: 31 to 34 for a small auto-resolved battle, 538 for a colony with all defences that is bombed; [`combat.md`](combat.md)) |
| 26 `random_event_step` | 1, or 5 on a turn with an event | `rnd(512)`, the event gate; when an event is rolled the type `rnd(29)`, a second pick `rnd(40)`, a weighted pick and the victim pick (`event_pick_colony_any`) follow ([`events.md`](events.md)) |
| 31 `turn_player_economy_step` | 5 per turn plus | `research_turn_check` `rnd(100)` per empire; an AI that gains a technology draws the ship design rolls (`rnd(20)`, `rnd(8)`, 32 x `rnd(100)`, the AI ship design routines, issue #131) right there |
| 47 `leader_offer_roll` | 1 to 3 per empire | `rnd(100)`, then `leader_offer_pick` `rnd(n)` when an offer is made ([`leaders.md`](leaders.md)) |

## 3a. Turns with a battle, a council, a first contact and a breakthrough (recorded 2026-12-15, #134 part 2)

Same recorder, English 1.31, instance 3; the dialogs of the turn were answered by scripted clicks through the REST
API (`turn_seq_record.py ... --do "quiet 8;click X Y;..."`). The chain check of `turn_seq_annotate.py --check` passes for all of them
(no draw lost, every draw in the call tree of its step, steps in table order, all 51 steps run). Start saves are edited
start-of-game saves (local only); the draw counts are for 5 empires.

| Case | What was set up | Step | Draws and result |
|---|---|---|---|
| Battle, ships only | a hostile AI frigate at the human home star, war pending; answer: click the own fleet icon in the "select combat" dialog (close skips it), then close the result | 25 | 34 draws (the quiet 8 to 20 plus the fight): `shuffle_bytes` x7, `battle_pick_opponent` x8, `autocombat_target` x9 (n=1,2), `autocombat_beams` x6 (n=4 and 100), `weighted_pick_u8` x4. The auto-resolve of two against one is 3 rounds: **about 20 draws** for the fight itself. 2 human ships against 1, human won |
| Battle against a colony with all four defence flags | human fleet at the AI home star; answer: click the planet (not the fleet icon), then close the result | 25 | 31 draws: `autocombat_target` x4, `autocombat_missiles` x1 and `autocombat_beams` x6 (n=100); the human fleet lost |
| Same colony, human attacker with bombs | as above, then the dialog asks bombard or cancel; answer: bombard, wait, cancel | 25 | **538 draws**: the 31 of a colony fight (here 103 `autocombat_beams`, 71 `autocombat_missiles`) plus 300 `autocombat_bombs` `rnd(10)`, then the bombardment screen: 14 pairs of `rnd(44)` (`bombard_strike_step`) and 12 `rnd(n)` building picks (`colony_building_destroy_pick`, n counting down 13, 12, 11 ...). The AI empire's last colony was destroyed, the news screen after the routine named its end. Steps 26 to 51 followed as usual (the human's choice is made inside step 25) |
| Council meeting | start save at turn 30 (stardate counter 35030), the stars condition of `council_trigger` bypassed by a 2-byte code poke (the `jl` after the star count test written as two `nop`s, linear address 0x23A93C; the older address in [`council.md`](council.md) is not the live code); answer: click through the speeches, vote "yourself" in the vote dialog | 46 | **6 draws** `council_voter_leans` `rnd(200)` (three AI voters, two each), as the model in [`council.md`](council.md) predicts; the dialogs run inside step 46, the leader offers of step 47 follow after the last click. Without the poke: 0 draws |
| First contact | AI home star moved next to the human home star (45 and 30 units away), no contact before | 41, 42 | **0 draws** in steps 41 and 42. `contact_recalc` set the contact bytes of the human pair (both directions) at step 41; the ambassador speech is shown after the routine and draws `diplomacy_text_get` `rnd(9)` x2 and `rnd(3)` (a routine at 0x1B92E) |
| Human research breakthrough | the human's accumulated research points set above the target's cost | 31 | **no extra draw**: the five `research_turn_check` `rnd(100)` of every turn (human last) are all there is; the completion screen of the advisor comes after the routine, then the usual five `rnd(1000)` of the next screen |

| Played (tactical) battle | tactical combat switched on in the save (file byte 0x106 = 0), the stored combat speed of the frigates set to 10 (with 0 they are immobile and the computer stalls); answer: fleet icon of the select dialog, then the AUTO button of the tactical screen | 25 | **74,305 draws** (whole turn 74,747): 73,986 `rnd(100)`/`rnd(3)`/`rnd(7)` from one effect routine of the combat screen (`combat_fx_particles`, 0x13bec4), about 320 for the fight (`combat_beam_fire` 38, `combat_overwatch_fire` 32, 152 x `rnd(3)` and 72 x `rnd(12)` from two helpers, 8 x `battle_pick_opponent`); no result screen, the turn goes on. Recorded twice: the two files are byte-identical |
| Big fleets, auto-resolve | 20 + 2 human frigates against 20 + 1 enemy frigates at the human home star (copies of a start frigate record in free ship slots) | 25 | **593 draws**: `autocombat_target` x310 (n up to 22: the number of enemy ships left) and `autocombat_beams` x263 (`rnd(100)` and `rnd(4)`); losses 18 of 22 and 21 of 21 |
| Bigger fleets | 80 + 2 against 80 + 1 | 25 | **2,461 draws**: `autocombat_target` x1304 (n up to 82), `autocombat_beams` x1137; 12,152 ring events in all |
| Human refuses the council ruling (2026-12-28, #2044) | a recorded game before its council, the colonies of the human enlarged so that he is elected with 17 of 23 votes; the answer "No" (click 255,446; the picture shows the refusal and the other candidate as high master), the generator read before every click | 46 | **no draw** after the vote: neither for the answer nor for the surrenders. The run of 2026-12-16 that had 5 x `rnd(14)` here clicked at y 436, which is still the line "yes" ([`council-screens.md`](council-screens.md) "Click zones") |
| Human accepts the council ruling (2026-12-16, #172) | as the council row, the population of the human colony raised to 40 (4 of 8 votes) so that the human is elected; answer "Yes" (click 235,414) | 46 | **11 draws**: the 6 voter draws and **5 x `rnd(14)`** (`council_speech_pick`), one speech of the ceremony for each of the five empires; the same on 2026-12-28 with five empires, one draw or more before each speech. The ceremony comes only when the human is elected and says yes (0x169C9, called from the accepting branch of 0x1660B alone). Steps 47 to 51 run as usual; the game then ends: after step 51 the end-of-game sequence draws **55** `rnd(2..11)` (`routine_09f540`) and **80** `rnd(40)` (`routine_09fcf0`, pairs from two sites 0x9fe3c / 0x9fe46) before the game returns to the main menu (the ring held 615 draws, 2,620 events; the chain check passes). A port of the turn routine needs none of the after-routine draws |
| Played battle, human moves and fires by hand (2026-12-16, #172) | the AUTO-battle save with tactical combat on and the combat speed of all ships 60; own ship moved next to the enemy with a click on empty space, then a click on the enemy ship fires the selected weapon group (the pointer shows a prohibition sign over own ships); DONE passes the ship. Only relative pointer moves keep the view (see section 6, `rclick`) | 25 | recorded for the first rounds only (the script ended after 260 s, no result screen): **4,128 draws in step 25** (whole turn 4,564): 3,873 `combat_fx_particles`, 224 `combat_overwatch_fire` (`rnd(100)`, from the start, before the first shot), 3 `combat_beam_fire` (one per click that fired; the click order and the ring agree), 12 + 6 + 1 draws of three effect / helper routines (`rnd(3)`, `rnd(12)`, `rnd(20)`), 7 `shuffle_bytes`, 2 `battle_pick_opponent`. **The effect routine draws only around a shot or explosion**: the first beam draw is draw 216 of the step, the first effect draw 219; so the 74,305 draws of the AUTO battle come from the animation of the whole fight |
| Played battle against a colony, AUTO (2026-12-16, #172) | the colony save (all four defence flags), tactical combat on, speed 60; answer: click the planet (252,251) in the select dialog, then the AUTO button | 25 | **8,316 draws in step 25** (whole turn 8,757; chain check passes, 54 step runs): 7,092 `combat_fx_particles`, 678 from a combat routine at 0x3dbd1 (`rnd` per call, role open), 402 `combat_internal_damage`, 39 `combat_beam_fire`, 12 `combat_raid`, 6 `combat_select_internal`, 34 + 12 draws of the two helper routines, 8 `shuffle_bytes`, 8 `battle_pick_opponent`. The turn ended without a result screen (the fight ran to its end, the galaxy map showed the next stardate) |

Findings: (1) a fight adds draws in step 25 only; the auto-resolve of a small battle costs about 20 draws, the number grows with
bombs (10 per bomb volley, 300 for the bombed colony) and with the bombardment screen. (2) The council meeting draws only in the
voter step (6 draws for 3 AI voters); the vote dialog and speeches are inside step 46. (3) First contact and a human tech
completion make no draws inside the routine. (4) After the routine the news / ambassador / advisor screens of the next turn
draw (`rnd(3)`, `rnd(9)`, `rnd(1000)`), which a port of the turn routine does not need.
(5) The effect draws of a played battle (`combat_fx_particles`, the beam effect) sit inside a saved and restored random state, so
only 76 of the 74,305 draws of the AUTO battle change the stream (2026-12-17, #187: `turn_seq_mainstream.py`, [`tactical-ai.md`](tactical-ai.md)).
(6) The colony recording has draws that continue no earlier state (the first is draw 6373, `rnd(3)` from 0x3dcb2): the stack
drawing routine 0x3dbd1 saves the random state, **seeds the generator with the time of day** (a DOS call, 0x1484ce) plus the
stack number and the frame tick, draws two `rnd(3)` jitter offsets and writes the saved state back. The bracket starts with a
new seed but returns to the main stream, so it changes nothing; `turn_seq_mainstream.py` accepts such brackets (2026-12-17,
#187 part 5). The battle of that recording then splits into **480 main-stream draws**, which the reference executor reproduces
draw for draw from a capture of the same save, with the same end state ([`tactical-ai.md`](tactical-ai.md) section 14).

**After the routine** (the next turn's dialogs, not part of the routine): the event news text draws `rnd(4)`
(`event_news_build`, 0x21371, when an event is announced) and the screen of the next turn five `rnd(1000)` (a routine at
0x147E9F: it scatters the pixels of a picture that dissolves, one draw per picture; *read*); they came after step 51 in the recordings.

Steps 17 to 20, 23, 24, 27 to 30, 32 to 46 (45 not even with the pressure rule, it is for difficulty 3 and 4 only), 48 to 51 made no draw in the recorded turns. Static reading shows
where they could draw: pending actions (6, a declaration of war), the fleet and conquest passes (14, 15), events (28, the
damage events), the council (46), messages (44), the invader routine (3). These need a turn that triggers them.

## 3b. The same turns on 1.40b23 and on the community 1.50 (recorded 2026-12-15, #152)

Same recorder with the build switches of section 6 (1.40b23: install `1.40b23-en`; 1.50: install `1.50-en`, started through
`ORION150.EXE`), the same saves and answers as section 3a, instance 3, English. The 1.40b23 and 1.50 builds load the 1.31
saves; the recorder hooks the same state variable (the data object lies 0x8000 higher in both, linear 0x3D7E34); the code
addresses of the routines are the 1.31 ones. The chain check passes for every recorded turn of 1.40b23 and for every turn of
1.50 except the played battle (see below). **Order of the calls of the turn routine (read live from memory and seen in the
recordings):**

| Build | Order of the steps (numbers of the table in section 2) |
|---|---|
| 1.31 | 1 ... 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32 ... 51 |
| 1.40b23 | 1 ... 21, **31**, 22, 23, 24, 25, 26, 27, 28, 29, **30**, 32 ... 51 |
| 1.50 | 1, 2, 3, **5** (the picks restore, step 4, is not here), 6 ... 21, **30, 31**, 22, 23, 24, 25, **4**, 26, **27 as a call into the extension**, 28, 29, 32 ... 46, **47 as a call into the extension**, 48 ... 51 |

The sites (call instruction addresses) are the same in all three builds; only the target at a site differs, so the step of a
marker depends on the build (`turn_seq_annotate.py --version 131|140b23|150`). **Draws, step by step, same save and answers
(quiet steps):** identical count and identical drawing routines in all steps for 1.31 and 1.40b23 (four paired turns: auto-resolve
fights, a played battle, the council refusal), although the steps 22 to 31 run in another order and so start with another
random state. **1.50 differs in two places:** (1) step 47 makes **5 more draws every turn**, `rnd(5)`, `rnd(4)`, `rnd(3)`,
`rnd(2)`, `rnd(1)`, from a routine of the extension (label `v150_leader_offer_shuffle`; **verified 2026-12-16 by reading the
routine's bytes in the running 1.50: it draws `rnd(empires - k)` and takes the r-th empire whose flag in a table of eight dwords is
still clear, sets the flag and calls the leader offer roll of that empire, so the empires roll their offers in a random order
without repetition; the table is cleared when the routine is entered with argument 0**) before the usual `rnd(100)` of the offers, (2) step 22 makes **79 extra growth rolls**
(`econ_apply_pop_growth`, `rnd(1)` ... counting up) in a save whose human colony has far more population than the planet allows
(an edited save), which 1.31 and 1.40b23 do not make for the same save; all other steps of 1.50 match 1.40b23 in count and
routine. 1.50 does not restore the saved random state when a game is loaded (the state read after the load is another
one), so recordings of 1.50 start from whatever state the load left.

**Fights differ between 1.31 and 1.40b23: cause found (2026-12-16, #172): no cap, a bankrupt empire.** The same save with 82 human
frigates against 81 enemy frigates, auto-resolve: **1.31** 2,461 draws in step 25 (and 2,095 and 2,374 with two other pinned
states), **1.40b23** 315 draws (316 and 343 with the same states); 22 against 21 frigates: 593 draws (1.31), 245 (1.40b23), 246
(1.50). The result window of 1.40b23 showed the defending side with 8 ships at the start instead of 81, and the target draws of
the human side were `rnd(8)` (175 times) instead of `rnd(81)`. **There is no cap on the fleet size.** The code check: the
auto-resolve routines (`autocombat_main`, `autocombat_load_side`, `autocombat_target`) and the code that collects the ships of a
star are **byte-identical** in 1.31 and 1.40b23 (the EXE diff has no site in 0x3fef2 to 0x42b70, none in the collector 0xe6a0c and none in the battle search code 0xe7343 to
0xeb121 except the artifact-planet fix at 0xe98f6, a different routine; the collector walks the ship table for ships of mode 0 at
the star, up to 500 ships), so the lists differ only through the state at step 25. The difference of
the two builds' step order is the cause: 1.40b23 runs the economy step (31) **before** the battle search, and the test save gives
the AI empire 81 extra frigates with a treasury of 58 BC, so the upkeep of the extra ships bankrupts it, the economy step
scraps ships and only 8 are left at the battle. Empirical proof: the same save with the treasury of all five empires set to 2,000,000 BC fights the full 82
against 81 in all three builds: **1.31 2,461 draws, 1.40b23 2,299, 1.50 2,299** (target draws `rnd(82)` and `rnd(81)` again; 2,741
draws in the whole 1.40b23 turn, 2,746 in 1.50). So the shorter big fights are a test-save artefact of the 1.40 step order (a bankrupt
empire's ships vanish before the fight instead of after it); a Classic port (1.31 order) must still not take fight lengths from a
1.40b23 or 1.50 recording of a bankrupt empire. The scrapping is the deficit sale of the economy step ([`economy.md`](economy.md)); 1.31 does it in step 31,
after the battle (*verified (oracle)* 2026-12-24, #920).

**Played battle in 1.40b23 and 1.50.** 1.40b23: 74,725 draws in step 25 (1.31: 74,305), the same routines, the effect routine
makes 74,430 of them; 1.50: 20,331 effect draws and a shorter fight (9 beam draws against 38 in 1.31), with the chain check
failing about 100 times (the hook does not see all the draws of the effect and fight routines in the extension build: some
draws bypass the hooked tail), so the exact draw count of a played battle in 1.50 is not known.

**1.50 hook and the fight draws (analysis 2026-12-16, #172).** In the recorded 1.50 played battle 99 of 20,870 draws break the chain
(0.5 percent): in every case a draw of the effect routine (sites 0x13bfc1, 0x13bfd1, 0x13c041, 0x13c051) is followed by the next draw
(from the same site or from 0x0a6e5c, 0x39738, 0x2ac28, 0xe8217) whose recorded state is **not** any of the next 20,000 steps of
the generator, so it is no run of skipped draws: the state variable was replaced by another value between two recorded draws
(a second writer, probably the extension's effect code or an interrupt, hypothesis; not located). The other 20,771 draws are in
chain, so draw counts per routine are right to about 0.5 percent, but an exact replay of a 1.50 played battle from a recording is
not possible. The hook of the other builds sees every draw; 1.50 quiet turns and auto-resolved fights (the four saves below, big
fights) pass the chain check without a break, so the problem is limited to the tactical effect code.

**Quiet turns of 1.50 with other saves (2026-12-16, #172).** Four more saves (the turn pairs of the C++ parity tests: two
start-of-game saves, one game at turn 32 and one event save, all with five empires) recorded in 1.50 (instance 3, the 1.50 switches of
section 6) and compared per step with the 1.31 recordings of the same saves: **the draw counts of every step are equal except
step 47, +5 draws** (the leader offer shuffle; 462 vs 467, 461 vs 466, 463 vs 468 draws in total; the turn-32 save also shows other
counts in steps 10 and 31: 65 vs 60 and 44 vs 54, which follow from the different state path, since 1.50 starts from another
random state: the AI tech-gain rolls of step 31 depend on the values). All four pass the chain check (54 step runs). **No extra
growth rolls in step 22 in any of them**, so the 79 extra `econ_apply_pop_growth` rolls of the edited save (a colony far above the
planet's population limit) appear only for over-populated colonies; the growth routine's code in 1.50 is changed (the patched
function is shorter and the decompiler cannot follow it) and was not read to the end, so the reason (hypothesis: 1.50 changed the
handling of population above the limit, community fix B8) is open.

**Council, the answer clicked at y 436** (the line "yes", so an acceptance; the runs were meant as refusals). 1.40b23: 11 draws in step 46 as in 1.31 (6 voter draws and 5 x `rnd(14)`). 1.50 (same clicks): 6 draws, no
`rnd(14)`; whether the answer dialog was reached in the same way was not checked, so this is no finding about the rule.

## 3c. Live checks of single routines (2026-12-16, #172)

Method: English 1.31 (and 1.50 where named), headless instance 4, a start-of-game save of the turn-pair set; values are **poked
into the running game's memory** (REST memory write, tables found through the table pointers of `labels.csv`, data VA + 0x21E000
= DOSBox linear) after the load, one turn is ended (TURN click, 25 to 30 s wait; the turn summary dialog stays open, so the
memory is read instead of saving), the same bytes are read back. Own helper scripts, local only (`local/tmp/turn-sequence-4/pt/`).
All 25 roles of the labels with `#134` / `#152` are verified: 10 on 2026-12-16, 7 by the live checks of 2026-12-17 and the oracle checks (#187, #192), the
last 8 by the oracle checks of 2026-12-19 (`check_turn_roles.py`, `turn_steps_ref.py --change roles`); every `labels.csv` comment says which.

| Routine (label) | Result |
|---|---|
| `player_picks_restore` | **verified** (live 2026-12-16; oracle 2026-12-19, 455 changed states and every whole-turn set below). `+0x8DD` ("chose again") non-zero and `+0x8DE` ("in use") 0: pick bytes 1 to 30 (byte 0, the government, stays) are copied from `+0x8BF` to `+0x8A0` and `+0x8DE` becomes 1, players highest first. It is no restore: the new picks of the player wait in the second block until the next turn. `+0x8DD` is set by 0x5B0AA: for a human after the screen on which he chooses race picks again (technology #62), for an AI in step 16 (0xDCA69: the technology known and `+0x8DD` 0), whose second block is taken over at once. 1.50 does not run the step. Ported: `changed_picks_step`, `ai_changes_picks`; the human's screen: [`new-game.md`](new-game.md) "Race picks chosen again" (#261) |
| `reports_clear` | **verified** (live 2026-12-16: report count 3 before the turn, 0 after; oracle 2026-12-19, 300 random states): the report count, the nine bytes at 0x1A3504, the bytes 0x1A350D to 0x1A350F and the eight "interesting" flags become 0 |
| `pop_transports_step` | **verified.** Two poked entries (byte 1 = planet of a human colony, countdown in the high nibble of byte 2): the nibble drops by 1 per turn (5 to 4); the entry at 1 arrives (0): the count drops 2 to 1 and the colony gets one more pop job (8 to 9). **Byte 0** is the number of the colony the people left (0xFF116 writes it: people sent from the colonies 3, 11, 15 and 16 gave 3, 11, 15 and 16); the step sets it to 250, no colony, at its first pass (*verified (oracle)* 2026-12-24, #920) |
| `star_controller_pass` | **verified.** Controller byte 7 poked at all 36 stars: afterwards the five home stars carry their empire (0 to 4), every other star 0xFF |
| `star_blockade_pass` | clear branch **verified** (mask 0x3F at all stars reads 0 after a quiet turn); set branch and relation event **verified** (2026-12-17): a kind-0 ship of empire 1 in orbit at a star where empire 0 has a colony (colonized mask bit poked), treaty byte 5 between them: star mask +0x2A = 0x01, per-empire byte +0x2B = 0x02, the AI side got event kind 0x11 and message 3. Only the treaties 4, 5 and 6 block: the same pair with the treaties 0 to 3 and 7 leaves the masks empty (*verified (oracle)* 2026-12-24, #920) |
| `leader_stranded_marks` | **verified** (oracle, 2026-12-19: 300 states with random star specials and leaders in every state, and step 49 of every whole turn of section 8): **no byte changes**. The routine looks for a leader in state 5 at every marked star and then uses the answer for nothing. The mark that read 0 after a live turn (2026-12-16) was cleared by the star discoveries of step 25 |
| `turn_progress_slices` | **verified** (oracle, 2026-12-19, 300 cases with 1 to 8 empires): the name is wrong. The k-th of n living empires gets the places `100 k / n` up to `100 (k + 1) / n` of the turn's list of 100 messages (first 0x1A240C, save 0x32826; capacity 0x1A2B24, save 0x3282E; the used count 0x1A2B1C becomes 0); the message routine 0xEF629 drops what does not fit. Eliminated empires get none |
| `ship_slots_reserve` | effect **verified** in 4 before/after pairs and the rule **verified** in part 5 (below): the ships table of 3 turn pairs is byte-equal |
| `combat_fx_particles` | role **verified**: draws only around shots and explosions (section 3a, hand-played battle) |
| `v150_leader_offer_shuffle` | **verified** (section 3b): random order of the empires for the leader offers, bytes read in the running 1.50 |
| `battle_next_pair` | **verified** (2026-12-17, oracle, #187 part 4: the whole step 25 against the battle search, 44 cases); live: called once per battle plus one final call |
| `council_speech_pick` | **verified** (oracle, 2026-12-19, 300 cases): `rnd(14)` is drawn until a speech comes up that was not used in this meeting; it is marked as used and text entry `14 x language + speech` is read. So every speaker of the ceremony costs one draw or more; a refusal has no ceremony and no draw (*verified* 2026-12-28) |
| `colony_ground_pass` / `colony_ground_event` | **verified** (2026-12-18, oracle, #192; section 8 "steps 3, 32, ..."): risings of conquered pops. The quiet live turns of 2026-12-17 were just small chances (8 pops: 80 to 160 of 1000) |
| `ships_drive_upgrade` | **verified** (2026-12-17): the drive byte (+0x13) of a human ship poked from 1 to 4 reads 1 again (the best known drive) after one turn; a speed byte alone is not rewritten (2026-12-16). With the drive the speed byte (+0x60) moves by the difference of the two drives' values for the hull (engine table +32): drives 4, 6 and 2 with the speeds 20, 40 and 9 came back as drive 1 with 14, 30 and 7 (*verified (oracle)* 2026-12-24, #920) |
| `ai_fleet_pass`, `ai_fleet_planner`, `ai_monster_moves` | **verified** by the routine oracle (#192, 300 cases of the whole step, 2026-12-17; older live note: planner called for AIs 4, 3, 2, 1 and the order routine once in step 14, no AI ship ordered in the 5 recorded pairs) |
| `treaty_values_step` | recount **verified** (the counters `+0x5A2` and `+0x5C4` rise together by 1 when an empire gains a colony: 3 pairs). Growth part **verified** (2026-12-17, live): trade flag `+0x62F` and research flag `+0x637` poked between the human and two AIs with the values `+0x5A4` / `+0x5C6` at -10: after one turn the targets `+0x5B4` / `+0x5D6` were recomputed (6 and 4 for the two sides of the trade pair, 6 and 2 for research) and each value moved by one (-10 to -9, a fifth of the target rounded down); pairs without the flag stayed 0. A later step clears poked flags and treaty bytes of pairs without contact, so the value then stays |
| `diplomacy_war_memory_update` | **verified** (oracle, 2026-12-19, 455 changed states: 72 stored targets; reset live 2026-12-17). Per living AI and human in contact, with the human in range (+0x595 = 1) and no flux event: the AI looks for the best target among the human's colonies as its attack planner does (0xDBC5C: value per strength needed, at most 100 times its own) from its staging star (+0x59E), only from the difficulty "average" (2) on, and stores the planet (+0x837), its value (+0x847) and the ratio (+0x857); every other pair gets -1 / 0 / 0. The notes feed the AI's war threats and demands (steps 9 and 44). The old remark about a "world flag" 0x1A21C8 was wrong (it is the pointer to the fleet index table). Ported: `AiFleets::note_war_targets` |
| `event_messages` | **verified** (oracle, 2026-12-19, 300 cases, 2,585 messages). An event counts in the states 2, 4 and 6. First the flux event (slot 9): message type 8 to every empire; then per colony, highest first, to its owner a message of type 0 with the planet and the kind 6 (slot 16), 7 (slot 17) or 8 (slot 2); then per star type 0x10 to every empire (slot 25); at stardate 3502.3 type 0x15 to every empire when the computer's real date is an April 1st. Receivers highest empire first |
| `bombard_screen`, `bombard_strike_step`, `colony_building_destroy_pick` | **verified** (2026-12-18, live): the generator after 11 hits and after a whole bombing equals the port (section 9, "Dialogs of a human attacker") |
| `frame_stack_pop` | **verified** (oracle, 2026-12-19, 300 cases): the mark count 0x17C378 drops by 1 and the marked block of the memory pool ends again where it ended when the mark was set; no byte of the game state changes |

## 4. Order of empires and records

Verified (V) = the marker arguments of the recordings show the order (record numbers of the visited empire, colony, star
and ship records, saves with 5 empires and 5 to 9 colonies); the other orders of the table are read from the loops of
the code.

- **AIs only, highest index first (V):** `ai_leader_turn` (11), `ai_colony_planner_pass` (13), `ai_fleet_pass` (14),
  `ai_colonise_pass` (15), `ai_research_pass` (16). The human is empire 0, so it never takes part and the loops end
  with empire 1.
- **All empires, highest index first (V):** `turn_player_economy_step` (31, the human is last), the first pass of
  `spy_turn` (21, then a shuffled order for the second pass and for the contests), `contact_recalc` (41),
  `player_picks_restore` (4), `treaty_values_step` (19), `pop_transports_step` (33) (the last three *verified (oracle)* 2026-12-24 by the order
  in which the routines read the records).
- **Empires ascending (V):** the leader offer roll (47, one call per empire from the turn routine itself), the food
  shipping and the empire sums inside `econ_colony_pass` (30, 34).
- **Colonies ascending (V):** `turn_colony_step` (22), `colony_ground_pass` (38). **Colonies descending (V):** the colony
  step and growth parts of `econ_colony_pass` (30, 34), the colony part of `event_messages` (48). The loops walk the
  whole slot table to its end pointer (a save had colonies in slots 0 to 4 and 6 while the count word said 5), free slots
  are skipped.
- **Stars descending (V):** `turn_battle_search` (25, the battle list is shuffled first, then every star is visited from
  the highest number), `star_controller_pass` (40), the star part of `contact_recalc` (41), the star part of
  `event_messages` (48). **Ships descending (V):** the per-ship strength sums of `ai_empire_needs` (12). **Ships ascending
  (V, oracle 2026-12-24):** `fleet_movement_pass` (20), `ships_drive_upgrade` (39).
- **`turn_battle_search` (25):** when the human has a possible battle the routine **waits inside this step** for the
  human's choice (a dialog; verified with two battle saves: the recordings end after 25 step runs, the turn continues after
  the choice); per star with ships of several empires the opponent is chosen by `battle_pick_opponent`
  (every set bit of the opponent mask is taken with the chance 1/k: a reservoir pick); a real battle then runs
  ([`combat.md`](combat.md)).

## 5. Blueprint for the remake's turn loop

1. `begin`: progress slices (2); race 13 routine if the option is on (3); restore picks (4).
2. **AI data and planners:** `ai_compute_data` (5), diplomacy: pending actions (6), war memory (7), turn begin (8), the AI
   planner pass (9), attitude drift (10); AI leaders (11), needs (12), colony planner (13), fleets (14), star conquest
   (15), research (16).
3. **Housekeeping and movement:** dead ships out (17), report queue (18), treaty values (19), fleet movement (20).
4. **Spies and colonies:** `spy_turn` (21), `turn_colony_step` (22), absorb pass (23).
5. **Battles and events:** `turn_battle_search` (25), `random_event_step` (26), crew training (27), `event_turn_effects`
   (28), monsters (29).
6. **Economy:** `econ_colony_pass` (30), `turn_player_economy_step` (31), blockades (32), transports (33),
   `econ_colony_pass` again (34), ship slots (35).
7. **Leaders and contacts:** experience and timers (36, 37), colony ground events (38), drive upgrade (39), star
   controllers (40), `contact_recalc` (41), first contact (42), hold masks (43).
8. **Messages and closing:** AI messages (44), diplomacy turn end (45), council (46, mode 0 only), leader offers per empire
   (47), event messages (48), history (50), then the turn counter is increased by one (the stardate x 10 word, 0x18AFD8).
9. After the routine: end-of-game checks, then the next player's dialogs.

Port rule from the recordings: keep one random stream and call the steps in exactly this order; a step that only reads
the state (no draw) can be moved without changing the draws, but not without changing the results of later steps.

## 6. Method (for the next agents)

```
py -3 -I original/tools/turn_seq_record.py record 3 SAVE.GAM TAG --turns 1 --sites SITES.csv --funcs CALLGRAPH.csv
    [--do "quiet 8;click 172 351;quiet 4;click 318 309"]   # scripted answers: wait S, quiet S, click X Y, snap NAME
    [--poke 0x23A93C:9090] [--cap N]                       # bytes written before the turn; ring size (tests)
py -3 -I original/tools/turn_seq_annotate.py local/tmp/turn-sequence/rec/TAG-t1.txt --check      # summary
py -3 -I original/tools/turn_seq_annotate.py REC.txt --order | --full | --states | --json
```

`SITES.csv` / `CALLGRAPH.csv` come from the Ghidra helpers `CallSites.java` / `CallGraph.java` in
`original/tools/ghidra/` (run with `run.ps1` on a private project copy; they stay local). The recorder writes stubs to
conventional memory 0x60000 to 0x70000 and a ring 0x70000 to 0x9F000 (checked zero first): the marker stub is placed
over the 5-byte call (`E8` kept, the stub saves three registers, appends marker, EAX and the state, jumps to the real
target). Other places did not work: memory above 1 MB crashed the game (not mapped), and a `jmp` instead of the `call`
loses the return address. A quiet turn needs about 2,400 ring entries, the recorded battle and council turns 2,200 to 2,900, so the ring of about 15,700 entries holds a whole turn. The ring now **wraps** (a slot index at +0, a total counter at +4) and the recorder polls it from a background thread (`Drain`), so longer turns can be copied out; the game fills the ring faster than a REST poll can answer (a test with 1,000 entries lost the oldest 1,400 of a 2,400-entry turn, the newest 1,020 equal to the full recording), so the poll only helps when the ring is large enough for one poll interval. The recorder reports `lost` when the oldest entries were overwritten.
Saves that show a dialog after the turn change time out in the harness; the recorder still reads the ring.
Other builds (#152): `MOO2_INSTALL=1.40b23-en MOO2_RNG_ADDR=0x3D7E34 MOO2_DATA_SHIFT=0x8000` for 1.40b23, with the call-site
and call-graph exports of a private copy of the 1.40b23 project (`--sites`, `--funcs`; annotate with `--version 140b23`); for 1.50
additionally `MOO2_EXE=ORION150 MOO2_BUILD=150 MOO2_SKIP_RNG_WAIT=1` (annotate `--version 150`). With `MOO2_BUILD=150` the
recorder reads the targets of the turn routine's calls from memory and hooks the extension's own `rnd` (found by its last
instructions); every other call site whose bytes are no longer the expected call is skipped with a message (14 of 210 in
1.50). A played battle: fleet icon, then the AUTO button of the tactical screen (300,373), no click on the result.
**Hand-played battles (2026-12-16):** every `click` first slams the pointer into the top-left corner (the game reads relative
mouse motion), and on the tactical map that scrolls the view away from the ships. The recorder therefore has `rclick DX DY`
and `rmove DX DY` (relative moves, no corner slam; the pointer is parked at 300,440 after a click, so the first move is
relative to that). Tactical buttons: AUTO 300,373, WAIT 300,429, DONE 364,429; a click on empty space moves the selected ship
(about 3 pixels per move point), a click on an enemy ship fires. The harness save needs a combat speed of 60 so that the two
sides meet in the first round (with 10 they start about 300 move points apart).

## 7. Open points

- Recorded in parts 2 to 4 (sections 3a, 3b): battles (ships, colony, bombed colony, played with AUTO, played by hand for the
  first rounds, played colony battle, big fleets), a council meeting with refusal and acceptance of the ruling, a first contact
  and a human tech breakthrough; 1.40b23 and 1.50 for the battle, played battle, big fleet and council turns, four more quiet
  turns of 1.50. Not recorded: a played hand battle to its end (the script ran out of time after the first rounds), a hand-played
  battle against a colony, an exact draw replay of a 1.50 played battle (section 3b: the hook loses about 0.5 percent).
- Answered in part 4: why big fights are shorter in 1.40b23 / 1.50 (a bankrupt test empire, no cap, section 3b), the 1.50 leader
  offer shuffle (verified), the extra growth rolls (only for over-populated colonies; the 1.50 growth code was not read to the end).
- No role of a step is a hypothesis any more (2026-12-19).
- Council live poke: the code is at linear = Ghidra VA + 0x224000 (0x23A93C for the stars test jl, the same bytes in 1.40b23);
  0x210bb3 of older notes is a stale copy.
- Harness calls (hl click/snap via wsl) block for seconds while the game runs; a turn's ~2400 ring entries are written in well
  under a second, so the ring must hold the whole turn (15,700 entries); polling cannot rescue a small ring. A played battle
  (77,664 events) was polled out in time by the background thread (lost 0); a played battle in 1.50 still loses draws at the hook.
- Battle dialogs (select combat -> click the enemy fleet icon 172,351 or the planet; result close button 318,309, y differs by size;
  bombard dialog 422,322; cancel 422,347); news screen after the routine does not close by click. Council dialogs: speeches
  click 320,300; vote line "yourself" 253,425; answer "Yes" 253,425, "No" 253,446.
- Test-save traps: frigates of the harness saves have a stored combat speed of 0 (immobile in a played battle: the computer
  stalls); the pointer parked at a screen corner scrolls the tactical map; the population total in the player record is
  recomputed every turn, edit the colony records (+0x0A) to change council votes.
- First contact: move an AI star next to the human star in the save; contact bytes set at step 41, no draws.
- Human breakthrough: set research_accumulated (+0x1EB) high; no extra draws.

## 8. C++ turn loop (issue #141)

`sim::run_turn` (`src/sim/include/openmoo2/sim/turn.hpp`, `src/sim/src/turn.cpp`) runs one whole end-of-turn on a
`TurnState` in the order of section 2, then adds 1 to the stardate. `save::to_turn_state(SaveFile)`
(`src/save/.../turn_state.hpp`) builds the state of a save: the seven record tables (colonies, planets, stars, leaders,
events, players, ships) in the original's byte layout, the counts, difficulty, options, galaxy size, game mode, stardate
and generator state, and the council and diplomacy globals of the file tail.

**One state, one stream.** The ports keep their own state structs; the loop owns the tables once and lends them to a
port for the length of a step (swapping the byte vectors, no copy), together with the generator. Everything a port
reports besides table changes lands in `TurnState::effects` (numbers only: port name, kind, values). Every draw is
logged (`Rng::set_log`: the `n` of `rnd(n)` and the state after it) in `TurnState::draws`; `TurnReport::runs` has per step
the first draw and the number of draws.

**Hooks.** A step without a port is a hook point (`StepKind::not_ported` in `turn_steps()`): it does nothing unless
`TurnHooks::replace[step]` is set; a set hook replaces the built-in step, ported or not. Since part 2 (#141) the movement
(#139) and the AI colony planner (#140) are built in: the movement pass runs at step 20 and the supply recall at 29 (the
recall includes the retreat pass; the retreat pass also closes step 25, where the unported battle search would leave it),
the AI data pass at step 5 (with the planet worth tables and the ship strengths, part 4a), the empire needs at 12 and the
colony planners with the empire building planner (`Ai::planner_pass`, `Ai::plan_empire`) at 13. They work on the tables of
`TurnState` and draw from `TurnState::rng`. The remaining hooks: `ai_ratings` (replaces the rating draws that open
step 16, which the loop now makes itself with `AiFleets::empire_ratings`, #192), `ai_ship_strengths` (step 12: replaces the strengths of step 5,
`TurnState::ai_strengths`, u16 per ship and empire), `after_player_research` (step 31: replaces the built-in design update
of an empire that gained apps), `council_vote` (step 46: the human's vote and answer after the AI votes, #481),
`before_step` / `after_step` (the parity test). The nebula pictures (not in a save) go into
`TurnState::movement_shell.nebulae`; the hyperspace-flux state is `TurnState::diplomacy.flux_state`. Both are needed outside a turn as well: the original reads
the flux from the event itself and has the pictures since the game was loaded ([`../design/commands.md`](../design/commands.md)
"What a turn state has and a save does not").

Ending a turn in the program (issue #174): `save::apply_turn_state(SaveFile&, TurnState)` is the inverse of
`to_turn_state`: tables, counts and generator as `apply_economy_state`, the stardate (header u32 at 0x29) and the tail
globals the turn changes (last event stamp, event delay, council session, winner, next council turn); only differing
bytes are written, so an unchanged state gives a byte-identical file. In the program `app::end_turn(Session&)` runs
`run_turn` with `TurnRules` assembled from the session's rule tables, applies the result to a copy of the save and
replaces `Session::save`; the galaxy map's TURN button (the original's mouse field,
[`input-fields.md`](input-fields.md)) then rebuilds the map; `--turns N` and `--save-to FILE` do the same without a click and write the
game with its sidecar. Known gaps: the unported steps stay hook points (battles, ship design rolls); the AI data tables are rebuilt every turn (they are not in a save).

Playable 2 (issue #178, `app::end_turn`; no change to `turn.cpp`): the nebula pictures (STARBG entry 9 + 4 * kind, cells from
+0x10, as the galaxy generator reads them) go into `movement_shell.nebulae` before the loop, so the nebula slow-down
runs. The **auto-save** of `turn_advance` (game modes 0 and 1, before the turn, when the stardate x 10 is a multiple of 4;
slot 10, file `SAVE10.GAM`; the option byte is the player's setting, default on) is wired with one deviation: the remake
has no save-folder setting yet, so it writes only with `--auto-save-dir DIR` and otherwise logs that one is due. The
**end-of-game checks** (`Council::end_check`: no human left, at most one empire left, Antares, council winner; also
clears the per-empire "message shown" bytes) run after the loop; a hit is logged as a warning and offered to
`Session::game_over_hook`; the **score screen and the end clips are not ported**, so the game goes on. The council winner is not in a save (the load routine sets it to "none"; the byte at
0x3283E, once taken for it, is the shown mask of the turn summary, *verified* 2026-12-19): the session carries it between turns. The new-game map has the TURN button, but a new game has no turn
state yet (the set-up ends at the galaxy view, issues #149 and #171): the click logs that and does nothing; the hook to
replace is the handler set in `start_new_game`.

| Steps | In the loop |
|---|---|
| 5 | `Ai::data_pass` (the star arrival masks and surrender marks it clears are table changes; since part 4a it ends with the planet worth tables, `Ai::planet_worth_pass`), `Ai::strength_pass` (ship strengths), then `AiFleets::data_tables` (the fleet planner's tables and the 100 empire rating draws, #192) |
| 12, 13 | `Ai::compute_empire_needs` (into `TurnState::ai_needs`, on `TurnState::ai_strengths` of step 5), `Ai::planner_pass` with `Ai::plan_empire` (empire building planner, ship design draws, part 4a) |
| 20, 25, 29 | `Movement::movement_pass`; `Movement::retreat_pass`; `Movement::recall_pass` (messages and special-star effects land in `effects`, source `movement`) |
| 6, 8, 9, 10, 44, 45 | `Diplomacy`: pending actions, turn begin, AI planner pass, attitude drift, AI messages, turn end (`turn_start`) |
| 11, 36, 37, 47 | `Leaders`: AI offers and rescues followed by the AI's assignment of idle leaders (`ai_assign`, #211), experience pass, timers, one offer roll per empire (empire 0 first) |
| 16 | the empire rating table again (`AiFleets::empire_ratings`, up to 100 `rnd(2)`; the `ai_ratings` hook replaces it), then `Research::ai_select_target` per living AI, highest first |
| 21, 41 | `Espionage::turn`; after the contact hook point `release_lost_contacts` |
| 22, 30, 34 | `Economy`: `apply_all_colony_changes` and the two `all_colony_calculations` passes; in step 22 a completed building runs the building routine (`Economy::add_building`, 0x13FD9) and every completion closes the queue's gaps (`close_queue_gaps`, 0xBAA3B), a completed building id 45 recounts the other empires' fleet travel times (`Movement::recompute_etas`) after the step (#192 part 3) |
| 23, 46 | `Council`: absorb pass (hand-over marks in the star records +0x67 + empire), trigger test (marked stars = stars with +0x14 set) |
| 23, 25 | `Endgame` with every call into another subsystem where the original makes it: colony hand-over, technologies of the absorbed empire, its ships and leaders, the new sums; an empire without a colony after the battles leaves the game with its news event (slot 29) |
| 25, 29 | withdrawing and recalled colony / outpost ships lose their target planet; technologies taken with a colony recalculate the new owner's colonies at once |
| 15, 20, 23, 25, after 51 | the owner marks of the stars (+0x14, `ship_icons_update` 0x8A4C4) are refreshed for the current player, whom the question whom to attack in step 25 moves (#974; the only place in a turn that does: of the 15 writes of 0x19199C two lie in the routines of the turn, both in that question; *static* 2026-12-24) (after 51 when the last window of the turn is closed, 0x8A84B, and after loading, #269) |
| 26, 28 | `Events`: `determine_event`, `turn_effects` with the loop's hooks (technology picker 0x58853, fleet picker 0x100519 with its draw and the arrivals, maximum population) and every effect applied where the original calls the other subsystem (`EventHooks::apply`: technology gain and research completion with the design update inside, colony recalculation, queue item, relations, lost leader and ship); colony damage, monster arrival, colony death and the kind 26 ship loss stay notes (#210, [`events.md`](events.md) "In the turn loop") |
| 31 | per living empire, highest first: the deficit sale (`Ai::cover_deficit`, 0xEE0B0, [economy.md](economy.md) "Deficit sale"), treasury += net income (+0xB2), the empire sums (0xE2710), known-tech cost (+0x224), `Research::check_breakthrough` with the design update inside every gain that recomputes the design lists (`ShipDesign::update_player_ship_designs` through `ResearchState::on_design_lists`, before the rest of the gain such as a Random-research reveal; the `after_player_research` hook replaces it); after the empires the "new this turn" flag (+0x80) of every computer empire's ship is cleared (0x100828, #192 part 3) |
| 1, 2, 24, 51 | UI only |
| 17 | the ships in mode 7 and 8 become free slots (`Movement::remove_ship`) |
| 25 | `BattleSearch` (presence tables, battle list, targets, battles on the campaign tables, withdrawals; section 9), then the retreat pass, `star_discoveries` on the presence marks the battles left, and the eliminated-empire check |
| 27 | `crew_training` |
| 40 | `star_controller_pass` (claims, refunds, the colony slot reservation) |
| 41 | `contact_recalc` (the contact rows from the colonies), then `Espionage::release_lost_contacts` |
| 42 | `Diplomacy::first_contact` |
| 14 | `AiFleets::fleet_pass` on the tables of step 5 (`TurnState::ai_fleet_data`); a war it declares runs `Diplomacy::declare_war` at once (#192) |
| 4, 7, 16, 49 | `changed_picks_step`; `AiFleets::note_war_targets`; `ai_changes_picks` after the target choice of each AI; step 49 does nothing, as in the original |
| 48 | the messages are not part of the state (the table in section 2 says what the step sends) |

Not in a save, so fixed inputs: the evaluations-since-the-event counter is in the save (u16 at 0x3284E, with the stardate of the last
random event, u32 at 0x3284A; part 1 had wrongly fixed both and the event save evC therefore drew too little), the Random Events
option (on: the recordings roll the gate in every turn) and the spy plan's empire statistic (the number of empires met, from
the contact table as the AI data pass counts it: *verified (oracle)* 2026-12-24, [`espionage.md`](espionage.md) section 1).

### The small steps of part 4b (issue #141; steps 17, 25 end, 27, 40, 41, 42)

All values are in `data/rules/classic-1.31/turn.rules` (the `turn` tables: crew level thresholds, the crew experience cap, the
training building, the two training skills, the cash of the specials 2 and 3, the markers); the code is `src/sim/src/turn_small.cpp`
(`turn_small.hpp`). Facts verified against the turn pairs 2026-12-16 unless marked.

- **Step 17.** Walks the ship table from the end and frees every ship in mode 7 or 8 exactly like the retreat pass does
  (officer of the ship back to the pool, star word 0xFFFF, mode 5). It does not move or renumber ships: the "compaction"
  of part 3 was the owner bytes of the free slots, which are step 35 (below).
- **Step 27, crew training.** Per colony leader (kind 1, status >= 0, timer 0, employer 0..7) the skill value of skill 22, else of
  skill 23 (the table value `((level + 1 + divisor - 1) / divisor) x value / 10`); the best per empire. Then for every ship slot
  0..499 with mode below 5 and owner 0..7: in orbit (mode 0) +1 for every own colony below with building 38; then experience =
  min(experience + 1 + best of the owner, 500) and the crew level = number of thresholds 50 / 150 / 500 / 1000 reached, +1 with the
  owner's famous pick, at most 5. Ship bytes +0x71 and +0x72 equal on all ships of the three pairs.
- **Step 25 end, the star discoveries (`0xe9927`).** The ship presence is built before the battles (a ship in mode 0 with the star
  word below 72 and owner 0..7 sets its empire's flag at the star, an owner of 8 and above sets a monster bit) and read after them.
  Per star, last first: a special of 50 or more (a marker of the last turn) is cleared together with the specials of the star's
  planets (1.31; 1.40b23 keeps them for markers from 90). Then, when the star has a special and no monster ship, the empires with a
  ship there are the weights of one `rnd(sum)` weighted pick (a draw even for one empire, the `weighted_pick_u8 n=1` of the
  recordings, always at the end of the step). Special 2 gives that empire 50 BC and the marker 50 + empire, special 3 gives 100 BC and
  60 + empire, 8 only the marker 80 + empire; 1, 4, 5, 6, 9 and above 10 only draw. Special 7 (a colony joins) and 10 (ancient artifacts,
  free technologies with their own draws) set the marker and have effects of their own (the table of part 5). Verified: stars
  table (+0x28) and treasuries equal on the three pairs, the draws of 8 of 10 recordings (the exceptions are below).
- **Step 40, the star controller bytes (`0xe6170`).** All stars start at "none" (8). Ships in orbit of kind 1 or 4 (colony ship, outpost)
  and colonies with building 11 claim a star: the first claim sets the controller, a claim of another empire sets
  "contested" (0xFF). Then per star: a claim by a kind-1 ship or base stays only while the empire could settle a planet there (a
  planet of kind 3 free or its own colony in state other than 0), a kind-4 claim only while a free planet is left, anything else
  becomes 0xFF. A warship (kind 0) in orbit of an empire at war with the controller (treaty 4..6) or of an owner of 8 and above sets
  0xFF. Last, a building-11 colony whose star is not its owner's or has nothing left to settle loses the building and the owner gets half
  its cost (100 BC), with a message (kind 0 / 0; *verified (oracle)* 2026-12-24, #920: 468 bases in 75 turns, 100 BC and one message for each. The original
  leaves the priority byte of that message and the bytes behind +7 as they stood on its stack; no text reads them). **Colony slot reservation** (the rest of `0xe64f4`): every colony
  slot's byte +1 is set to 0xFF; per empire the number of free planets at the stars it controls is its quota; the free slots (no
  planet, or beyond the high-water mark), ascending, are handed out one at a time round robin starting at (stardate mod empires)
  while an empire has fewer than its quota (the original reads past the list when quotas exceed the free slots: the port stops). The
  colony table's +1 bytes and the stars' +0x37 equal on the three pairs.
- **Step 41, contacts (`0xeb192`).** Per empire the old contact row (+0x584) is kept, the row and the range row (+0x595) cleared, the
  own entries set and +0x58C cleared. For every colony pair (c1 descending, c2 below c1, both with a planet): contact in both
  directions when the star of c2 is in the supply range of c1's owner at 3 range / 2 (C division) or the star of c1 in that of c2's
  owner (the ranges of `Movement::range_ok`, allies included); the plain range sets the range mark. Per empire the first
  differing entry from the top: a new contact sets bit k of +0x58C and counts +0x58D + k, any difference flags the empire (the
  "interesting" byte). Then the already ported loss of contacts. Verified: the contact bytes (+0x584 .. +0x598) of the start
  pairs are equal after the port (9 missed player bytes before, 2 after); the war recording that had poked a contact now draws
  nothing at step 44, as recorded.
- **Step 42, first contact (`0x50b57`).** For every human empire p and every empire o with contact row entry 1: first time (warflag
  +0x60F still 0): warflag 1, both treaties 0, bond +0x72F += 2 x the bond unit of each side, then for two humans the memo
  +0x657 (personality + 1, unless mode 3) else a relation event (amount -10000, kind 17) of the AI subject; a later new-contact bit
  (+0x58C bit o) gives, for two humans, the memo personality + 7 (the other side is hostile with treaty below 4) or + 13, else the
  relation event of kind 18. No draws. Verified by the step 44 draws of the recordings fix1 (3 draws too many without the port)
  and war1h.

**Part 4b results** (3 pairs `t-first`, `m5s-SAVE_050`, `e2-l3` with after-saves; the 10 recordings `turn-loop-2/all`):

| Item | Result |
|---|---|
| tables stars, colonies, planets, leaders, events after the turn | identical in all three pairs (part 3: stars missed +0x37 / +0x28, colonies +0x1) |
| treasuries | equal in all three pairs without any adjustment (the cash finds are the port's now) |
| ships +0x71 / +0x72 (crew) | equal; +0x63 of the free slots and 7 bytes of two AI ships remain (below) |
| players | 2 bytes missed in the start pairs (+0x5a2, +0x5c4), 77 in the mid-game pair (+0x50e..+0x5c4 region) |
| step 25 draws | 8/10: `battle1` stops in the battle dialog so its recording has no discovery draws; `fix1`: the port drew two weighted picks, the original one, because the loser of a battle at the star does not count (solved in part 5) |
| step 44 draws | **9/9** (was 8/9) |
| every other draw | unchanged: 3/3 on every step of the pairs dir except 12 and 13 (part 4a) |

### The steps 3, 32, 33, 38, 39 and 43 (issue #192, 2026-12-18)

All **verified** with the step comparison (below): every table, counter, draw and the generator state after the step equal the
original's. Code: `invaders.cpp` (3), `turn_small.cpp` (32, 33, 39, 43), `colony_loss.cpp` `rising` (38).

- **Step 3, the invaders** ([`rule-tables.md`](rule-tables.md) 2.1i): income, buying, attack test, victim, target star and the wave.
  The first ship appears like an event's monster at a drawn place near the target star (it depends on the map zoom), the others at
  the same place. Draws: the attack roll, the victim, two per half of the victim's stars (a shuffle) and one per star, the place. The
  cost and maximum tables are changed in memory and not saved ([`original-bugs.md`](original-bugs.md) Q13).
- **Step 32, blockades.** Star +0x2A = the empires whose colonies there are blockaded, +0x2B + q = the empires that blockade q. A
  warship (kind 0) in orbit blocks every empire its owner is at war with (treaty byte 4..6) that has a colony there; a ship of owner
  8 or above blocks all of them. Then, stars, blocked and blocking empires from the highest down, every blockader **without** a colony
  at the star costs `rnd(5)` attitude (relation event, code 7).
- **Step 33, pops on their way** (player +0x40 count, +0x42 entries of 4 bytes: bits 8-15 planet, 16-19 race, 20-23 turns left,
  24-25 job). An arriving pop joins when the colony can still hold one of its race; it is **lost** when there is no room, when the star is
  blockaded or closed by an event, or when the colony is not the empire's any more. A farmer who arrives at a colony with enough
  farmers becomes a scientist.
- **Step 38, risings** (0xED260 per colony; nothing once the integration state +0x12F is 4). The n conquered pops (pop bit 10) whose old
  empire still lives: one empire is drawn by their numbers, then they rise when `rnd(1000) <= n x 10`, halved with the building of
  +0x137, doubled while the state is 0, and for a human's colony with pops of a computer empire changed by `difficulty x 4 - 8`
  first. `rnd(n)` of them fight the garrison and the militia (a fifth of the free pops). When they win the colony goes to their empire
  with at most 4 infantry.
- **Step 39, ships in orbit** take the best drive their empire knows (the combat speed byte changes by the difference of the two
  drives); a warship (kind 0) at a star where its empire has a colony is repaired and its ammunition refilled.
- **Step 43**: an empire's hold mark of a star (+0x36) goes when no other owner has a ship in orbit or a colony there.

### Comparing every step of a turn with the original's code (issue #192, 2026-12-18)

[`turn_steps_ref.py`](../../original/tools/oracle/turn_steps_ref.py) runs the original's whole turn routine on a save in the routine oracle
and records after each of the 51 steps the changed bytes, the draws, the calls and the generator state. The data-gated test
`tests/sim/turn_steps_test.cpp` (`OPENMOO2_TURN_STEPS` = the folder of the recordings) runs the C++ turn on the same save, compares after every
step and goes on from the original's state, so **one wrong step never hides the next**. `--inject` puts an event of a chosen kind into
the save, `--vary` gives random states for rare steps. Recordings are game data and stay local. Compared with the lockstep this needs
no playing of the original; the recorder itself reproduces the saves
DOSBox wrote in 123 of 123 no-contact turns. `--data` gives it the nebula pictures of the installed game; they are not in a save, and a
galaxy with nebulae takes another course without them (with contact 19 instead of 68 of 91 saves reproduced).

Besides the recorded turns, randomly changed saves make rare steps act (`--vary N --change WHAT`, #172, 2026-12-19; every step of every
turn equal in the C++ loop):

| Change | What it makes happen | Turns compared |
|---|---|---|
| `roles` | new race picks, war targets, AI picks, stranded leaders (steps 4, 7, 16, 49) | 91 whole turns, 91 of steps 4 to 16 |
| `talks` | random treaties, wars, offers, tributes (steps 6 to 10, 42 to 47) | 91 |
| `spies` | many spies with random orders (step 21) | 273 |
| `falls` | empires without a colony, servants of another empire, stars marked for a hand-over (steps 23, 25) | 182 |
| `bases` | building 11 in colonies of computer empires (step 15) | 182 |
| `picks` | another race for every empire: government, amounts and all abilities, also both ways of research, all-seeing, cloaked and fast ships, veteran crews (2026-12-27, #1827) | 63 whole turns |
| `council` with `--council` | a meeting is due; the human votes and answers a ruling by chance (step 46, #1827) | 63 whole turns, 27 meetings, 4 rulings |
| `late` | the date is turn 344 to 355, four turns in a row, so the lists of the history (351 entries) run full (#1827) | 84 whole turns |

Control: with the steps 4 and 7 switched off the `roles` set fails in exactly these steps (81 and 91 of its 91 turns).

**Late games changed at random** (*verified (oracle)* 2026-12-25, #1038; states of recorded games from turn 50 to 300, Tactical Combat off, so every battle is calculated): 306 whole turns of six kinds: two to four people at one computer; one to five events at
once in any state; leaders in every state (offered, on the way, waiting at a star, full houses, offers not answered); fleets of all empires over foreign stars at war; and mixtures of these with late technologies, talks, spies and falling empires, for one
and for several people. 287 were equal in every step. The other 19 are explained: owner marks after a battle question in games of several people (7, #974), the pirates' halving (1, #944), the name of the prize ship that the test does not hand in (4), the
unset byte of the warp beast's record (4), and spies at an empire that is gone (3; none of 55 fallen empires in recorded games has them). Besides these, 184 battle steps with a person who attacks (617 battles) were equal but for the stand-ins named below:
eight differed, seven of them were run again as whole turns, six are equal there and one differs in the marks of #974 only.

Until 2026-12-19 the recorder had a stand-in for the owner marks of the stars (0x8A4C4). Two of the 91 turns with contact therefore held a
mark the game does not have; the next saves DOSBox wrote have the new value in both. The battle cases of step 25
(`battle_search_ref.py`) still have stand-ins for the marks, the recalculation of an empire, the elimination and the monsters' event slots; their test leaves the five
routines out of the C++ turn as well (`TurnHooks::battles_alone`, 808 of 808 equal), and the whole turns above compare them.

### Turn number, history block and empire flags (issue #177)

The u16 at save 0x31C06 that the test of #174 called the turn number is the **write position of the history graph
arrays** (verified 2026-12-16: static reading of step 50 plus the three turn pairs): `record_history` (step 50) writes
one byte per graph and empire at this index into four 350-byte arrays of the player record (+0xB9B population,
+0xCF9 summed building costs, +0x8DF ship strength, +0xA3D cost of the known technologies), then adds 1 (wrap to 0 at
350). The four u16 after it (0x31C08..0x31C0E, same order) are the graph scales: a value is stored as value / scale;
when a value / scale exceeds 250 the scale rises by 1 until it fits, and every old entry of the empire's arrays becomes
old x old scale / new scale. Inputs: population = s16 at player +0xA6; buildings = sum of the catalogue cost of every
building flag (colony +0x136 + id, ids 0..48) of the colonies of the empire whose state byte +6 is 0; ships = for each
ship in mode 0 or 1, 10 << (size class + 1) added to its owner; tech = u32 at player +0x224 (the C++ loop recomputes it
at the end of each empire's step 31, after the research check: a field finished in this turn counts at once, *verified (oracle)* 2026-12-24 with
and without a finished field). The C++ port is `record_history` in `src/sim/src/turn_history.cpp`.
The per-empire flags at 0x31FC9..0x31FD0 are cleared in step 18 and set by ship arrivals (step 20, already in the
movement port), by the shortfall test of step 31 and by two colony routines not ported (a ground fight pair and a
colony event). The data-gated parity check compares index, scales, all four arrays of every empire and the flags: equal
on all three pairs. Not ported: the colonize-check flag bytes (0x31FD1) and the two colony setters of the flags.

### Parity with the recorded turns

Data-gated test `tests/sim/turn_parity_test.cpp`: `py -3 -I original/tools/turn_seq_export.py REC.txt NAME.draws` exports a
recording (section 6) as a plain draw log; with `NAME.GAM` (the save it started from) in one folder,
`OPENMOO2_TURN_PAIRS=FOLDER openmoo2_tests "turn loop: ..."` runs one C++ turn per save and prints, per step, the draws of
the C++ step against the recorded ones with the first draw that differs. Steps without a port replay the recorded draws, and
the generator is set to the recorded state before every step, so each step is compared on its own (a difference in one step
does not hide the next). The test fails when a step of the list in the test (`must_match_steps`) differs.

Part 2 (2026-12-15): ten recordings (the seven of part 1 plus three more with an after-save, below), with the movement and
the AI planner built in and the event fix of 0x3284A / 0x3284E. Per step (recordings equal / compared; the draws are compared per step with the generator set to the recorded state before each step):

| Step | Result |
|---|---|
| 5 | 10/10 (the data pass draws nothing; the rating draws are the hook) |
| 8, 9, 10 | 10/10 |
| 12 | **1/10** (eco1): in the others the same number of draws in two recordings, otherwise two fewer, and the first differing draw is `rnd(2)` in the original where the C++ draws `rnd(10 - k)`: the ship strengths (input, not ported: the original has real values, the C++ without a hook zeros) steer the branch |
| 13 | **1/10** (fix1 only, which has no empire building plan): the original draws `rnd(700)` (the empire building planner, ship designs, not ported) before the colony weights; the C++ colony choices draw after it, 5 to 8 draws fewer; the draws that follow agree in state because the test resyncs the generator |
| 16, 21 | 10/10 |
| 31, 47 | 9/9 |
| 22 | 3/10: the **start saves** (stardate 3500.1, 5 empires) record 24 draws, the C++ 20: a colony ship of an AI empire settles in step 15 of the same turn (part 3 below) |
| 26 | 8/9: evC fires an event; the gate roll and the kind roll match after the fix, the victim pick draws `rnd(1)` in the C++ and `rnd(4)` in the original (solved with the steps of part 3) |
| 44 | 8/9: war1h has poked contact, which the original wipes in step 41 (contact recalculation, not ported); the C++ keeps it and draws the wish chance |
| all other steps | no draws in the recordings and none in the C++ loop |

Part 3 (2026-12-16): step 15 is not a star-conquest pass but the settling pass of the AI (`Ai::colonise_pass`, built in).
Result on the same ten recordings (three with an after-save):

| Item | Result |
|---|---|
| step 22 (colony step) | **10/10** (was 3/10): the colony the original founds before step 22 is the settling of step 15, a colony ship in orbit at a star its empire controls alone. Cause 1 confirmed |
| step 26 (events) | 9/9 (was 8/9) |
| colony 6 of the start saves | equal to the original's record byte for byte (data-gated check `check_after_turn`), with the planet link, the star mask and the colonised bit |
| treasuries | every treasury equals the original's once the cash finds of the turn are added: a one-shot star special 2 or 3 (discovery routine, not ported) gives 50 or 100 BC to the empire whose ship arrives and becomes the marker 50 / 60 + empire. That are the "+50 / +100 / +100" of part 2 (three AIs; the markers of the three stars name exactly those empires) |
| colony refund | no recorded turn has an id-11 building at a star without a free planet; **verified** with the oracle on changed saves (2026-12-19, set `bases` of section 8: 320 refunds in 91 states, every one equal in the C++) |
| still missed | free colony slots: byte +1 (the empire a slot is reserved for) is rewritten after step 22 for every free slot (step unported); star +0x37 controller and +0x33/+0x34 masks of the stars the ships reach (step 40); ship removal and owner shift (step 17), crew experience (step 27); history block (now ported, #177) |

Part 4a (2026-12-16, #141): the ship strengths (`Ai::strength_pass`, from the data pass of step 5), the planet worth tables
(`Ai::planet_worth_pass`: base worth per empire and planet inside the extended range, then the neighbourhood correction), the
best free planet search (`Ai::best_free_planet`), the empire building planner with its ship creation, the support ship
designs and the hull class 5 design draws (`Ai::plan_empire`), the refresh of queued ship designs (`Ai::refresh_queued_designs`)
and the design update of step 31 (`design_update` in `turn.cpp`) are built in. Result on the same ten recordings (the draws
of every step with the generator set to the recorded state before it):

| Step | Result |
|---|---|
| 12 (empire needs) | **10/10** (was 1/10): the ship strengths of step 5 are the input the original has |
| 13 (colony planners + empire building planner) | **10/10** (was 1/10): the `rnd(700)` outpost plan, the six-way and nine-way weighted draws, the ship creation and the colony weights agree draw for draw (5 to 15 draws per turn) |
| 31 (economy step with the AI design update) | **9/9** with the built-in design update (the 44 and 47 draws of the two turns with a breakthrough: `ai_design_class`, `ai_design_ship`, `ai_design_beam_mods` rolls of the five warship classes); `OPENMOO2_TURN_REPLAY_DESIGN=1` replays the recorded rolls instead |
| all other steps | unchanged (see part 3); 44 is the war save with the unported contact recalculation |

The test now requires 12 and 13 (`must_match_steps`). Table contents after the turn: step 13 changes players 4/4 and colonies 9/9 bytes
equal (e2-l3). Step 31 in e2-l3: the design update writes 113 player bytes, 69 equal; the 44 others are the names of the five designs of
empire 3 (solved in part 5). Not ported then: the AI's late-game refit ("ship upgrade cheat", draws after
stardate 3503.5 when an empire has two colonies; its refit list of the staging data is not built), the ship strengths against
nebulae and planetary shields (step 14 inputs), and the planet-worth quirk of stale production caches. Values the original reads
from globals that are not in a save and that the C++ sets to 0: the "no design" global (`TurnState::no_design_global`), the
"current player" (`TurnState::current_player`), the speed flag.

The planner's test for an anomaly is the blackout event (slot 25 at the colony's star, 0x2341E; *verified (oracle)* 2026-12-24: of the 36 slots only this one
answers). Open points of the planner state: the
doom-design cost compare reads the empire's own design table; step 3 (queued design refresh) uses the collected colony entries.

**Table contents after the turn** (`NAME.after.GAM` next to `NAME.GAM`, the turn pairs of `original/tools/turncmp/`: before and
after save with the generator state of the save as the seed; the test writes per step how many bytes the C++ step changed and how
many of them equal the after-save, and per table the bytes the original changed that no C++ step touched). Three saves: the start
save of a 5-empire game (t-first, 5 colonies, 29 ships; m5s-SAVE_050 has the same result) and a mid-game save (e2-l3, stardate
3503.2, 9 colonies, 34 ships):

| Table | e2-l3 | start save |
|---|---|---|
| leaders, events | identical | identical |
| colonies, planets, stars | identical | differ only by the colony founded in the turn (colony 6, its planet link, the star mask and controller of its star: 50, 2 and 9 bytes missed); every byte the C++ wrote equals the original |
| players | every written byte equal; 98 bytes missed: the graph history block (step 50, 5 x 4 positions), the rest 1 to 2 bytes each | 4 treasuries wrong (three AIs gain 50 / 100 / 100 BC more in the original than the economy step adds, one 2 more; the human matches), 37 bytes missed (history block) |
| ships | every written byte equal (movement 7/7 and 32/32); 67 bytes missed: the crew experience byte +0x72 (step 27, unported) and the owner byte +0x63 of the records after a removed ship (step 17 compaction) | 499 bytes missed: the colony ship that landed leaves the table and shifts the later records; +0x72 as left |

Per step in the bytes: step 5 (star masks) 3/3, 8 and 45 (diplomacy, players) all equal, 13 (AI planners, e2-l3 players 4/4 and colonies
9/9), 20 (movement: stars 10/10 and ships 32/32 in the start save, 7/7 in e2-l3), 22 (colonies 21/21 to 42/42), 30 and 31 and 34
(economy), 36 and 37 (leaders, 6/6 and 5/5): all equal; the only wrong bytes are the four treasuries of step 31.

The movement port moves every ship of the pairs exactly like the original; the step-20 table bytes of both turns match.

### Part 5 (issue #141: the remaining table parity items)

Result on the three turn pairs with after-saves (`t-first`, `m5s-SAVE_050`, `e2-l3`): **every table (players, colonies, planets,
stars, leaders, events, ships) is byte-equal to the original's after one whole turn**, and all draws of the ten recordings still match
(step 25: 9/10, see below). The data-gated test now fails when a table differs (the players table needs `OPENMOO2_TURN_DATA`,
a folder with the player's own `SHIPNAME.LBX`, for the AI design names).

| Item | What was found and ported |
|---|---|
| step 35 `ship_slots_reserve` (`ship_slots_reserve`, turn.rules `ship_slot_*`) | **verified.** Per empire the number of queued ship builds: colonies with state byte +6 = 0, the seven queue words at +0x115..+0x121 that are above -100 (so every empty word counts: -1 and -2 are above it). Free slots are the slots at or above the ship count and the slots of mode 5. The first `min(sum of the nine invader ship counters (save 0x32868, u16 x 9), cap 20)` are handed out, `+ 2` while the sum is not above 20 (a count the original adds with two INC instructions: always at least two slots) as owner 8, which is what ship creation takes first; then, in single player (game mode 0), the viewer (the current player) gets up to `min(own queued builds, 20)` slots; the rest goes round robin from `stardate mod empires` while an empire holds fewer slots than it has queued builds (a full round without a gift ends it); the remainder goes round the empires whose control byte +0x24 is 0. The two owner-8 slots were the "two slots stay 8" of section 3c. |
| step 19 `treaty_values_step` | recount **verified** (+0x5A2: pop entries of kind below 8; +0x5C4: those plus kind 8 with the 0x100 bit and not 0x80, per colony with an owner, 3 pairs). The growth part (trade BC +0x5A4 with target +0x5B4: half the smaller of the two empires' +0x5A2 times a percent (by the government `+0x89F`: 100, 150 at 4, 175 at 5, and 100 again at 6 and 7; +50 with the famous byte, plus the best colony leader skill 15 or 10 per level + 1); research RP +0x5C6 with target +0x5D6 from +0x5C4 and 50 / 75 / 100 / 100 / 150 / 175 / 100 / 100 percent; the value moves by a fifth of the target plus one when `rnd(5)` is not above the remainder of the target by 5, or jumps to the target) is **verified** for all eight governments (one turn of the original with both treaties 2026-12-19, #271; oracle 2026-12-24, #920: 120 turns with random governments, famous bytes, treaties and values below, at and above the target, every table equal in our program). **Pirates halve the trade:** while the pirate event runs (slot 14 in state 2, 4 or 6) at a star where one of the two empires has a colony (star +0x38), the base of their trade treaty is halved once, so the value drops at once; research is not touched (0x2346E, *verified (oracle)* 2026-12-24, #920: 58 turns with and 62 without such pirates; it was taken for a UI global before, repaired in #944). The same base counts when a trade treaty is signed (0x101EE3). |
| step 31 design names | the 44 wrong player bytes of part 4a were the AI designs' names: the original copies the text at race (player +0x25) x 48 + hull class x 8 + picture mod 8 of `SHIPNAME.LBX` (672 records of 16 bytes) into the design; the design routine now does the same from `DesignState::ship_names` (a pointer, filled from the player's data by the app and the new-game code). **Verified:** the players table of `e2-l3` is byte-equal. |
| player +0x5A2 / +0x5C4 | the recount of step 19 (above) |
| crew experience +0x72 | **verified, no gap left:** the move case `m1` and the job cases `j1` of the order runs have the same per-ship deltas as the turn pairs (+1 for 14 ships, 0 for 3 monsters / free ones) that step 27 now matches |
| spy refund 612 vs 713 | the original adds a spy to the owner's home pool (player byte +0xE57 + own number, low six bits, up to 63; `Economy::add_spy`) and refunds the 100 BC only when the pool is full; the turn loop now runs the routine (`use_spy_routine`), the oracle checks keep the per-case flag |
| colony +0x123 after a turn | **explained, not a turn step:** the original clears it in the colony screen's "item completed" notice after the player has seen it (the dialog routine sets it to -1 on closing); the remake does the same since #315 ([`colony-screen.md`](colony-screen.md) "Notice on entry") |
| step 14 AI ship bytes | covered by the fleet planner (#192): no ship byte of the three pairs differs any more |
| late-game refit | `ShipDesign::ai_ship_upgrade_cheat` (oracle-verified in #127) is wired into the empire planner after the freighter top-up and before buying (`Ai::ship_upgrade_cheat`) on the data pass's refit list; no recorded turn is late enough (stardate above 3503.5) |
| special 10 (artifacts) | `Research::artifact_technologies`: `rnd(4) / 4 + 1` technologies, each by reservoir pick (`rnd(k) == 1`) over the apps with `may_get` whose field state is 2 (current research), gained at once; marker 90 + empire, flag +0x70 set once. **Verified** (oracle, 2026-12-24, #920: 72 finds in 120 whole turns, every table and draw equal in our program; such stars stand in ordinary galaxies, a ship of an empire has to get there) |
| special 7 (joining colony) | `Ai::join_colony`: the first orbit planet with planet special 7, the first colony slot without a planet, up to `min(largest population, 3)` colonists with growth bits from `rnd(2)` per colonist (last first) when the planet has no food or the pick +0x8B1 is set, star masks, recalculation, last completed item 0xFFD9; marker 70 + empire. **Verified** (oracle, 2026-12-24, #920: 100 colonies that joined in the same 120 turns, also on planets without food) |
| step 25 draws of `fix1` | explained (fixed by the port of the battles, section 9): the presence flag the discovery reads (byte +6 of the per-star, per-empire battle table) is cleared for the loser of a battle at the star, and the battle itself is not ported; so a star where a fight ran draws no pick |

## 9. The battles of step 25 (issue #187 part 4, 2026-12-17)

`turn_battle_search` (0xE9D62) in own words (labels `battle_*` in [`labels.csv`](labels.csv)); C++
`sim::BattleSearch` and `campaign_strategic_combat` (`src/sim/src/battles.cpp`), wired in `turn.cpp` (`battle_step`).
**Verified 2026-12-17:** the original's AI data pass (step 5, 0xD3D34) and step 25 run in the routine oracle on saves
and mutated variants ([`battle_search_ref.py`](../../original/tools/oracle/battle_search_ref.py): ships moved to other
stars, treaties changed, `--provoke` sends warships to enemy colonies and sets war), and the C++ loop runs the same two
steps on the same save (`tests/sim/battles_played_test.cpp`, data-gated `OPENMOO2_BATTLE_CASES`): **44 of 44 cases end
with the same draws, random state and every table byte** (players, colonies, planets, stars, leaders, events, ships), with
39 battles (auto-resolve between computer empires, against the human, against colonies with defences and bases, the human
as attacker, withdrawals, transports lost; with Tactical Combat on the human's battles are a stand-in with a drawn result).
The recorded turns of section 3a (real DOSBox runs) agree too: with the built-in step 25 the turn parity test matches the
step-25 draws of **9 of 10 recordings** (the tenth, `battle1`, stops in the human's select-combat dialog, which the test
does not answer), and the tables after the turn of the three turn pairs stay byte-identical.

1. **Presence tables** (per step, not in the save): per star and empire 11 bytes: bytes 0..4 = a ship of kind 0..4 in
   orbit (mode 0), 5 = a transport (kind 2) in orbit, 6 = ships in orbit, 7 = number of colonies at the star, 8..9 (u16)
   transports arriving next turn, 10 = transports on the way; per star a byte of monster sides (bit k = side 8 + k in
   orbit) and a word of sides that **must attack** there: every empire with a warship (kind 0) in orbit and every monster
   side. The extra star (number = star count) always has bit 0 of the monster byte: side 8 is there, its fleet comes from
   counters and not from ship records ([`tactical-ai.md`](tactical-ai.md) section 17), and a human attacker is not asked.
2. **Battle list:** stars 0 .. star count + 1 with a side that must attack and no space anomaly (event slot 25 running
   there); `shuffle_bytes` (`rnd(n)`, `rnd(n-1)` ... `rnd(1)`, the draws at the start of the step).
3. **Loop** (single player only; network games fight elsewhere): from the end of the list a star and an attacker
   (`battle_pick_opponent`: reservoir pick with `rnd(k)` over the empires that must attack, or over the monster sides as
   long as one is present); the attacker's bit is cleared and its targets are collected: colonies in orbit slots 4..0 it
   may attack (stars below the star count), empires with ships and **no colony** at the star it may attack, monster
   sides present. No target: the next attacker; no attacker left: the star leaves the list.
   - May attack (`battle_may_attack`): a computer empire only at war (treaty 4..6) or, with no treaty at all, without a
     peace wish, trade and research treaty and with personality 0 (personality 3: `rnd(10) = 1`). Humans and monsters
     always may.
   - **Human attacker:** unless the star's byte +0x36 has its bit (declined earlier), the select-combat dialog (hook
     `TurnHooks::battle_target`); no choice sets the bit, a battle at the star clears the byte.
   - **Computer attacker** (`combat_ai_target`): a pending revenge target at the star (+0x7C7 planet, +0x7CA empire) is
     taken out of the player record; per side the summed strengths of the ships in orbit (the AI's strength routine
     against each other; own sums scaled up for fleets of more than 150 hull units); per enemy colony a value from the
     colony worth, own strength against defences plus orbital base and bombs against the ground defence; per enemy side
     `own x 16 / theirs` when the own strength is higher (equal: by the star marks, the revenge empire, personality 0..1,
     a coin `rnd(2)` for 2..3). The larger value wins (draws: one `rnd(2)` per equal side).
   - **Monsters** (`battle_monster_target`): side 13 never attacks; a reservoir pick among the target colonies (owners
     without the trait byte +0x8B9 first), else among the sides.
   - The defender is the target side or the colony's owner (whose +0x204 = attacker); side 12 at a human colony asks
     the human first (hook, default: refuses).
   - An attack a computer empire had planned in secret on a human opens with its leader's scene, which draws three numbers (hook
     `TurnHooks::battle_speech`, [`diplomacy-audience.md`](diplomacy-audience.md) "Before an attack planned in secret"); then the popup.
4. **One battle** (`battle_outcome`): the attacker's +0x717 + defender byte is cleared; both fleets in orbit (the
   defenders in reverse order); `combat_choose_mode` sets the empire flags of both sides and runs the **auto-resolve
   battle** (0x40148, [`combat.md`](combat.md) 7f) when Tactical Combat is off or **no side is human** (so battles
   between computer empires are always auto-resolved, also with Tactical Combat on), else the **tactical battle** (hook
   `TurnHooks::tactical_battle`, default: the AUTO battle below; with the AI retreat flag: the computer side owns another
   colony). The combat routine sorts both fleet arrays by hull class in place, so what follows the battle sees them sorted. Result -1/0/1.
   Afterwards: a defender that did not win against a non-losing attacker withdraws (all its ships in orbit get mode 9; the
   hyperspace flux destroys them instead when the empire lacks the fast-ships trait) unless it keeps a colony there, or
   loses every ship when it had no warship and no colony was attacked. **"No colony" is asked again after the battle**:
   an outpost destroyed in it protects nobody any more, so the other ships there are lost too, and a human owner first gets a
   message about them (`TurnHooks::noncombat_lost`; *verified* 2026-12-23, #235: a recorded turn of a human's game). The report of the
   battle still names the planet it was about. A non-winning attacker withdraws the same way; a
   side without ships left loses its presence marks; the winner over a colony goes on to the colony (`battle_colony_beaten`,
   [`combat.md`](combat.md) 7h: outposts destroyed, monster bombing, the human's choice through `TurnHooks::colony_choice`,
   the computer's mind control, surrender, bombing and invasion; C++ `ColonyAttack`). Then the must-attack bits of both
   sides are cleared unless the side still has ships there (monster sides always: their test shifts by the side number, an
   original quirk).
5. **The auto-resolve battle on the campaign tables** (`campaign_strategic_combat`): the ported routine of combat.md with
   the tech lookups (best missile, beam, bomb, shield, drive, computer, armour, computer attack, special weapon of a hull
   class), the leader fleet bonuses (helm to beam defence, the second skill pair to both bonus percents, weapons to the
   beam attack, engineering as the side's counter), the ship refresh before loading (the best equipment, Tactical Combat
   off), the design structure for the damage write-back, officers back to the pool or removed, ships removed, the
   relations change of both empires. **The building removal returns the caller's register, which is always 40**: every
   defence building and base costs the colony record 40 damage. The removal itself (with the colony recalculation:
   environment, race limits, the single-colony recalculation) and the destruction of a colony left without pops and queue
   are ported (`ColonyLoss`, combat.md 7h). The defender's minefield strikes before the fight ([`combat.md`](combat.md) 7g, #808);
   the end-of-combat message only builds two texts and stays a TurnEffect.
6. **After the loop:** the retreat pass (mode 9 ships to the nearest own colony star; a colony or outpost ship of a
   withdrawing group loses its target planet, +0x1C = -1, +0x24 = 0), the star discoveries on the presence marks as the
   battles left them, and the elimination check: an empire without a colony (outposts do not count) leaves the game
   (not ported beyond a note), and +0x204 of every remaining empire becomes 0xFF.

**The tactical battle inside the turn** (2026-12-17, #187 part 5): without `TurnHooks::tactical_battle` the turn plays a
human's battle with Tactical Combat on with AUTO for both sides (`run_tactical_battle`): the set-up from the campaign
tables, the C++ round loop and the end of combat ([`tactical-ai.md`](tactical-ai.md) section 13, verified against the
original's whole combat routine in the routine oracle). Where the battle reaches a path that is not ported
(network play, an endless loop of the original) the
tables are left unchanged and the auto-resolve fights it instead, with a note. **In the program** the TURN button runs
the turn on a worker thread with the hook `TurnHooks::tactical_play` (`src/app/src/turn_run.cpp`): the turn pauses after
the set-up, the tactical screen shows the battle, the human gives his ships their orders or presses AUTO and the screen plays it with the same C++ round
loop; the end state goes back to the turn, which writes the result into the tables and goes on (the next battle, or the
rest of the turn). **The step end to end** (2026-12-18): `battle_search_ref.py
--tactical on --combat real --provoke` runs step 25 with the original's own tactical battles (AUTO for both sides), bombardments and colony
attacks; the C++ turn ends with the same tables and random state in ENDCASES.
Checked headless: a turn whose step 25 has a monster attack on the human gives the same save with the
screen and AUTO as with the turn's own AUTO battle (`--turns 1`). The questions of a human attacker pause the
turn in the same way ("Dialogs of a human attacker" below). The end of a tactical battle also removes lost stations and bases with the colony recalculation, destroys an
emptied colony and applies the biological weapon penalty (0x4B11E) through `ColonyLoss`. Not ported: network games.

**Dialogs of a human attacker** (2026-12-18, #187; program: `src/app/src/battle_questions.cpp`, hooks `battle_target`,
`colony_choice`, `colony_bombing`, `invasion_shown`). Behind all of them stands the galaxy map.

- *Whom to attack* (0xE7CDB, popup 0xC9676): the star system box in the middle of the screen with the title E 0x45 (race,
  star). A click on a planet with a foreign colony attacks it, a click on a fleet icon attacks that owner in space. Refused with
  a message: a planet without colony (E 0x250, asteroids and gas giants 0x24F), the own colony (0x252), the own fleet (0x253), the
  fleet of an owner who has a colony or an outpost at the star (0x24E: attack the colony). CLOSE = no attack this turn. No draws.
- *A treaty partner* (0xE7B79): with a treaty (player +0x627, values 1 to 3), trade (+0x62F), research (+0x637) or a tribute the
  target pays (+0x63F) the game asks YES / NO, once per pair and turn; NO opens the box again. The text is R string 61, one line
  per agreement (E 0x275 + treaty, R 62, 63, 64), R 65.
- *A beaten colony* (0xCBAD0): buildings, shield, colonists and troops on the left, the attacker's infantry and bomb hits on the right;
  buttons from the bottom up: CANCEL, BOMBARD, INVADE (with troop ships in orbit), mind control (races with the pick +0x8B8; a click on the
  dark button tells the reason), DESTROY (special weapon 0x26). A right click on a button shows its help.
- *The bombing*: one hit every five passes of the popup; HALT and BOMBARD stop and resume it, DROP ALL applies the rest at once, CANCEL
  and INVADE lose the hits that are left. The popup counts down from the estimate of the first popup, the real number comes from a second
  bombardment with its own draws. **The popup then sets the generator back to the state before that bombardment**, so the hits
  are drawn from there; every explosion it shows draws its place twice (`rnd(44)` for a medium planet).
- *After an invasion* the original replays the fight on its own screen and restores the generator
  ([`ground-combat-screen.md`](ground-combat-screen.md)).
- *Technologies captured with the colony* (0x10D0DA, only for a human attacker, after his invasion and after mind control): the laboratory
  of a finished research field ([`breakthrough-scene.md`](breakthrough-scene.md) "Technologies captured with a colony", #1196). Hook
  `TurnHooks::techs_captured`, question kind `captured`.

**Verified** in the running original (2026-12-18, two saves, mouse clicks; the same steps in the program, headless): the generator
before the target dialog, before the first popup, after 11 bomb hits and after the whole bombing is the same; the popup before the
bombing, after it and with troops, and the treaty question differ in 0 pixels, the target dialog only in the animation phase of its
planets. After the turn the original is one draw ahead: its news screen was open, and the opening line of the news takes one `rnd(4)` ([`turn-reports.md`](turn-reports.md), "Draws of the windows"). Biological hits,
mind control and DESTROY were compared later with the original's code ([`combat.md`](combat.md) 7h, 251 cases with drawn answers); the treaty rules
other than a non-aggression pact with trade are only read.

**The monster that asks for money** (2026-12-19, #262; 0xCC735, effect 0xE9CD3; program: `ui/monster_demand_screen.hpp`, hook
`monster_demand`). When side 12 attacks a colony of a human, the dialog comes before the battle and before the attack notice. The other
monsters never ask; a computer empire is attacked at once.

- `MAINPUPS.LBX` 0x48 (640 x 480, at 0, 0) over the galaxy map, buttons 0x46 (186, 313; CANCEL, Escape) and 0x47 (381, 313; ACCEPT, key `y`).
  The small map (302, 156), 148 x 94, shows all stars with the 3 x 3 pictures `GSTAR.LBX` 1 + number (numbers as in the colonies list); a
  star's field is 6 x 6 pixels. The stars are drawn anew only when the text or the named star changes; each one drawn moves its picture on
  by one frame until the sixth, and nothing sets them back.
- The text (E 0x22B: 500 BC, leader, star) is squeezed into 262 x 35 at (188, 271), in the style the panel of the map was written in last.
- ACCEPT with less than 500 BC: E 0x247, only CANCEL helps. Otherwise E 0x1D0: the player chooses the star the monster shall go to; the
  star under the pointer is named at (376, 254), a black hole is not (a click on it counts all the same). A click on its own star
  gives the notice E 0x240. ACCEPT stays alive, CANCEL still refuses (nothing has been paid yet).
- CANCEL: it attacks (notice and battle as usual).
- A star: **one** ship of side 12 in orbit leaves, the one with the lowest slot; it gets the normal trip (0xFF799, 0xFFD08: mode 2, star + 1000,
  speed 1, so many turns), 500 BC are taken and the side's mark at the star is cleared. When several came together the others do not
  attack in this turn, and the pass at the end of the step (0xE6E52) lets each of them vanish with a chance of 1 in 2. The answer draws
  nothing.
- *Verified* live (English, German): all texts, the three states, the notice, the ships and the treasury after one and after two monsters.

The council (step 46) meets after these questions in the same turn and asks the human there
([`council-screens.md`](council-screens.md) section 3, #481).

**The beaten colony** (2026-12-17, #187 part 5): see [`combat.md`](combat.md) 7h. **Verified:** with
`battle_search_ref.py` running the colony attack, the building removal and the colony destruction for real (stand-ins: the
screens, the human's two popups with drawn answers, the bombardment with Tactical Combat on with a drawn result; the real one is
checked since 2026-12-18 in 251 more cases, combat.md 7h), steps 5
and 25 of the C++ loop equal the original in **717 of 717 cases** (draws, random state, every table byte; Tactical Combat
off and on; mutations with weak colonies, transports, the mind-control pick, the planet-destroying weapon, monsters and side
8 at colonies). The reference run had to get three start-up tables the program builds when a game starts (the research
fields' app lists, the technology type bytes, the hull name pointers: neutral names) and no longer skips the memory clear
0x127776. The recorded turns of section 3a stay at 9 of 10 (the tables of the three turn pairs identical). A bug of the
port found on the way: the damage write-back of an auto-resolve battle with Tactical Combat on read the design helper while
the battle had the tables (every computer ship came back undamaged); fixed.

## 10. Long games (2026-12-23)

Method: `turn_steps_ref.py --chain N` lets the original's own turn code play N turns in a row from a start save (the
oracle; a human who does nothing), and `original/tools/turncmp/longrun.py` records the running original, one save per turn.
Every step of every turn is then compared with the C++ loop (`turn_steps_test.cpp`: draws, random state, all tables, the turn
summary's records). Differences that only a long game showed, all repaired:

| Step | Cause |
|---|---|
| 46 | The council's votes change what the candidates think of the voter at once, and a refused ruling hands empires over and starts the war ([`council.md`](council.md)) |
| 22 | Item 44 (a better planet type): only the effective type 2 goes by the orbit; type 6 becomes 8, as 5 and 7 do |
| 25, 31 | Every technology gain recalculates the star marks and the empire's colonies **inside** the gain, before the step goes on: command points and net income were one turn late |
| 31 | Completing a starting field of a pre-warp game (0x16, 0x37, 0x39) writes the empire's designs anew, as for a new game (0x54FBF) |
| 25, 29 | The owner marks of the stars (+0x14) are rebuilt at the end of the retreat pass, before the finds at the stars, and again at the end of step 29: a colony that joins an empire in step 25 is marked in step 29 |
| 20 | The first ship at a star with the special 11 fills event slot 32 (empire, state 1), the news of that place |
| 26 | The random events and the race 13 option are the settings bytes 0x30 and 0x101 of the save. The loop took events as always on and read the other one from a byte that is always 0, so a game **without random events had them** and the luck pick's divisor was 6 instead of 8 |
| 39 | Ships of the owners above 8 (monsters) are repaired completely every turn, wherever they are |
| 5, 23 | A computer empire of difficulty 3 and above may **give up a star in a battle** (step 25 leaves the mark 8 + attacker at the star, +0x67 + owner). The next turn's AI data pass turns it into a hand-over when both still live and the star may be given (0xE4A09, 0xE4AB3), and step 23 moves the colonies. The oracle had a stand-in for 0xE4AB3 and the loop only cleared the mark, so **the attacker never got the colony** |

| 22 | A **colony without people** loses each building with 1 chance in 10 a turn, with all that hangs on it (0x145EA), and is **destroyed** (0xDCDAC, message kind 7, cause 3) when none is left and no empire has a settler on the way to it. The loop only listed both, so an abandoned colony stayed for ever |
| 31 | A building sold in a deficit takes its people with it (0x145EA, [`economy.md`](economy.md) "Deficit sale") |

| 25 | A **roaming monster** that bombs a colony, is beaten or goes away writes its event slot (0xF9711, 0x2332C, [`events.md`](events.md)). The oracle had a stand-in and the loop only listed it, so the event ran for ever and that kind of monster never came again |
| 28 | After a ship is lost in flight the owner marks of the stars are rebuilt (0x1007EC); only visible inside the turn |

Mass comparison with the oracle on 2026-12-23 (35 starts, up to 300 turns each, 9713 turns): 9635 equal in every step. The
others: 66 turns with a tactical battle of the human (nobody plays it in the oracle), 7 turns the original itself never ends
([`original-bugs.md`](original-bugs.md) L1), 3 turns that differ in the name of a ship found at the guardian's star only (it
comes from the player's data, which that test does not load), 2 turns with the undefined value below.

One undefined value is left: the first planner of step 14 may read stack bytes as "first covered turn"
([`ai-fleet-planner.md`](ai-fleet-planner.md) section 5).

**Real games** (`longrun.py`, `series_cmp.py`: the program plays one turn from every recorded save, all bytes compared):
see [`../roadmap/parity-1.0.md`](../roadmap/parity-1.0.md) row T10 for the numbers. What differs in those saves is not a rule: places of
the map's boxes and marks of news already shown, unused bytes of message and spy records, and the answers of the recording
script (officers sent away, research targets, audiences).
