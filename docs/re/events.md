# Random events (issue #109)

Model: [`original/tools/events.py`](../../original/tools/events.py). Check against the original's routines:
[`original/tools/oracle/check_events.py`](../../original/tools/oracle/check_events.py) (28 checks, random worlds built
from a save, whole tables + event slots + globals + random state + calls into other subsystems compared; negative control
`--control`). Slot layout and the state machine: [`formats/save.md`](formats/save.md) part 4. Events are named by kind
number only (no message texts). All routines are in `0x206A2 .. 0x24511` of the 1.31 EXE (own labels in `labels.csv`).

Verified with the routine oracle on 2026-12-15 (1.31 EN): 1,500 random worlds per check on two seeds and two saves, 0
mismatches; the control (two rule values changed) fails 387 of 1,500 cases.

**The stories and what they do, seen** (*verified* 2026-12-28, English 1.31, #1934): 103 prepared saves, each with one event slot written: every kind but 13, new, running out and (kinds 2 and 24)
failing, for the human and for another empire, kind 30 in three phases, kind 31 with its four tables. Each was loaded in the running original, one turn ended, its windows clicked through. Our program from
the same save with the same clicks: all 103 saves after the turn equal; every page of the news, text and picture on the monitor, equal pixel by pixel wherever a story is told (the pages of the talks that followed in some runs were not compared). Kind 7 at a small colony of
another empire and kind 2 running out there tell nothing, in both. The saves are the run `recorded-game-events-1934` of the suite.

## Order in a turn

`turn_end_sequence` calls the creation routine `0x2230A` and right after it the per-turn routine `0x206A2`; the
announcement screen routine `0x2027E` (it draws numbers and edits the monster slots, see below: `0x21371` builds the message of each slot that is in state 4, 5 or 6,
`0x21B6D` shows it) runs later, then `0x201F9` empties all slots every 20 stardates when none is free
(which never happens, see "Every kind once in a game").

## Kinds 30 and 31 are not events

Slot 30 and slot 31 are the storage of two other mechanisms (the creation routine writes them after every attempt):

* slot 30 (`0x192CB2`): the **domination tally**. Per empire the stars it holds alone (star mask is a single bit) with a
  living colony are counted; the best count is compared with `(phase + 2) x (stars / 2) / 4` (`phase` = signed word +5, -1..2: a save whose slot
  was never used holds -1, so the first mark is a quarter of `stars / 2`; verified, oracle 2026-12-18);
  at phase 2 also with "at least stars/2 - 2 and below stars/2" in normal mode. When it holds enough: state 6, subject =
  that empire, target = its star count, phase + 1. Stops after phase 3. With fewer than 8 stars the first mark would be 0 stars
  and come at once; no galaxy is that small (the original's smallest has 20 stars, the Remake's 10).
* slot 31 (`0x192CBB`): a 1-in-40 roll (after turn 50, normal mode) sets state 6 and a word (+5) of `rnd(4) - 1`.

Kinds 29, 32, 33, 34 and 35 have no creator in the EXE except small setters (`0x233AB .. 0x233E6`: state 1, subject, kind
32 / 33 also a word); the per-turn routine ends them at once (state 5).

## Creation (0x2230A, once per turn)

1. Every living empire with the **event-luck** pick (player +0x8B9) gains 1 on its event-luck counter (u16 at +0xE73). Then, in
   empire order, the first event-luck empire whose `rnd(1000) <= counter / D` is the event-luck one and its counter is reset
   (`D` = 6 / 8 with Random Events on and Race 13 attacks off / on, 10 / 12 with Random Events off).
2. An event is attempted when a event-luck empire was found after turn 50 (even with the option off), or, with Random Events on
   and no event-luck empire: `rnd(512) <= chance`. `chance` = stardate - last event stardate (0 before turn 50, and 0 while the
   evaluation counter, a u16, is below 5: it is incremented instead), scaled by difficulty 0..4: 1/2, 2/3, 3/4, 4/5, 5/6.
3. Up to 5 tries: kind = `rnd(29) - 1`. A try fails when (in this order): difficulty 0 and the kind is bad; the slot of
   the kind is not free (state 0); the victim cannot be found; or a kind precondition fails (below).
4. Victim: with a event-luck empire it is that empire and only good kinds are accepted; otherwise `0x22D57`: bad kinds pick
   among living empires that have no bad event unfinished, weighted by the squared population distance to the smallest
   (the smallest is left out); good kinds pick among all living empires, weighted by the squared distance to the largest
   (the largest is left out); event-luck empires are spared from bad kinds. Weights are 16-bit and halved while their sum reaches
   0x200 (`0x586D4`). Kinds 9 and 24 have no victim. Good kinds: 0, 1, 5, 6, 12, 17, 18, 28; bad: the others.
5. A successful try writes the slot (state 1, timer 0xFF, target and amounts -1, subject = victim), sets the stardate of
   the last event and the evaluation counter to 0, and fills the kind specific fields. The domination tally (slot 30) and
   the 1-in-40 roll (slot 31) follow, whether or not an event was made.

Kind preconditions and fields (`target` / `a` / `b` / `timer`):

| Kind | Precondition | Fields |
|---|---|---|
| 0 | tech picker (`0x58853`) gives >= 1 | target, a = tech ids (a = 0 for one) |
| 1 | a colony of the victim on a planet of type < 8 | target = its planet |
| 2 | turn >= 200 and kind 9 running; a colony without event | target = colony; a = b = `(rnd(5) + 10 + difficulty) x 10`; timer = `rnd(5) + 10 - difficulty` |
| 3 | stock of research points >= 10 | none |
| 4, 5 | a contact that is not at war (treaty < 4) | target = that empire |
| 6 | | target = `(turn / 20) x 100 + 100` BC |
| 7 | a free colony | target = colony |
| 8 | a ship of the victim (mode 0 or 1) | target = ship |
| 9 | not under event-luck | timer 0 |
| 10 | victim not pollution-proof (+0x8B6); a free colony on a planet of type > 1 | target = its planet |
| 11 | a free colony on a planet of richness > 3 | target = planet |
| 12 | a colony on a planet of richness < 4 | target = planet |
| 13 | never | |
| 14 | victim's +0x36 >= 4; an owned star without event; strength >= 1 | target = star; a = b = pirate strength |
| 15 | treasury >= 100 | target = star; a = `(rnd(21) + 29)`% of the treasury |
| 16 | a free colony without event | target = colony; a = b = colony research x (2 x difficulty + `rnd(8)`) (must be > 0) |
| 17 | a colony without event whose max population differs from its population | timer 0, target = colony |
| 18 | | none |
| 19 .. 23 | turn >= 100 / 200 / 300 / 150 / 250 for kinds 19 / 20 / 21 / 22 / 23, or kind 9 running | target = an owned star; subject cleared |
| 24 | turn >= 200; a star with a free colony | target = star; timer `rnd(5) + 10 - difficulty`; a = b = timer x sum of colony research on the star |
| 25 | an owned star without event | target = star, timer 0 |
| 26 | a ship of the victim | timer 0 |
| 27 | a ship of the victim | state 3 at once (finished), target = ship |
| 28 | the fleet picker (`0x100519`) finds a fleet | target, a = its count and value |

## Per-turn routine (0x206A2)

Per slot, in kind order: state 5 becomes 3; states 4 and 6 become 2 (slot 19 state 4 becomes 3 first); a slot in state
1 becomes 6. A slot in state 1 or 2 then runs its effect. "Done" means state 5 (the announcement due). Slots that keep
a timer count it up at the end of a running turn. In state 6 (created this turn) kinds 2, 14, 16, 24 and the running
kinds only announce.

| Kind | Effect each turn |
|---|---|
| 0 | gives the tech(s); done |
| 1 | planet type 8, food byte changed by the table delta, colony recalculated; done |
| 2 | a -= ships in orbit at its star (ship count + 1 each); a <= 0 ends it, else timer - 1 and at <= 0 the colony takes impact damage and it ends; 1 in 20 re-announces (state 4) when a != b |
| 3 | `v = rnd(50) + 50`, capped at the stock; target = v, a = research target; stock -= v; done |
| 4 / 5 | a relation event -100 / +100 of the target empire about the victim; done |
| 6 | treasury += target; done |
| 7 | the colony takes damage; a = low word of the result, b = number of buildings lost; if both < 1 the slot is cleared; colony recalculated |
| 8 | the ship's leader (if any) is lost, then the ship; done |
| 9 | running: after timer 4 a 1-in-20 end; after timer 20 the end; timer + 1 |
| 10 | the colony takes accident damage (population based); done |
| 11 / 12 | richness -1 (min 0) / +2 (max 4); colony recalculated; done |
| 14 | with chance a/b % each empire that sees the star loses 1 of its +0x36; a -= ships in orbit; a <= 0 ends it |
| 15 | treasury -= a (not below 0); done |
| 16 | a -= colony research; colony recalculated; a < 1 ends it; after timer 4 a 1-in-20 re-announce; timer + 1 |
| 17 | running: colony recalculated; after timer 4 a 1-in-20 end; after timer 20 the end; timer + 1 |
| 18 | target = research target; the current research completes; stock and target cleared; done |
| 19 .. 23 | new: a monster of type 10 .. 14 appears at the star; running: ends after timer 4 or when a != -1 |
| 24 | a -= colony research of each colony on the star; a < 1 ends it; else timer - 1; at 0 every planet of the star becomes type 1 and its colonies die; 1 in 20 re-announces |
| 25 | running: every colony on the star recalculated; end as for kind 17 |
| 26 | running: end as for kind 17; while running the victim changes every turn (new random pick) |
| 27 | running: end as for kind 17 |
| 28 .. 35 | state 5 |

**Faults found 2026-12-24 (#652), all *verified* with the original's routines in the oracle; numbers and switch proposals:
[`original-bugs.md`](original-bugs.md), "Leaders, spies, diplomacy, events".**

* Kinds 4 and 5: the "other" empire is always empire 0, whoever knows whom (the contact test reads a bit of the first contact byte). In a game
  with one human that is the human, and the relation routine ignores a human subject: the news comes, no relation changes (2,478 events on 131
  saves of recorded games).
* Kind 2 needs a running hyperspace flux (slot 9) besides turn 200; kinds 19 .. 23 may come before their turn only while it runs. The test is the
  wrong way round.
* The 1-in-20 "announce again" roll of kinds 2 and 16 comes after the end was decided and overwrites state 5 with 4: the event runs one more turn,
  and a comet that was shot at strikes again.
* Kind 15 keeps its amount in a signed word: above 32,767 BC the raid adds money.
* Kind 24 with `a` = 0 (no research at the star) ends as averted in the next turn.
* Kinds 3 and 18 do not ask for a research field: without one the points of field 0 are stolen or "completed" (repair: `fix.events.no_research_field`).
* Kinds 2, 16 and 17 keep the empire they began with when their colony is conquered: the news name the old owner, and he counts as having a bad event (0x230B6), not the new
  one. *Verified* with the original's routines, 2026-12-30, #2125 (repair: `fix.events.new_owner`). Kinds 14 and 25 keep their empire in the same way, but
  their news hold only the star's name (code 0x8B, *file*, all five languages, 2026-12-30), so nothing wrong is read there.
* Kind 13 is thrown away after the draw; kind 27 is born finished and never announced.
* Kinds 19 .. 23, news: slot 19 goes from state 4 to 3 in the per-turn routine, so its attack, defeat and departure are never told; slot 23 tells
  nothing at its end (repair: `fix.events.monster_end_told`); the attack stories name the slot's subject, which is -1 there.
* A monster that attacks and falls together with the last defender (result 0 of the automatic battle) never closes its slot: the event runs on
  to the end of the game. The kind would not come again in any case, see below.

## Every kind once in a game (#1284)

A kind is only drawn while its slot is free (state 0), and an event that is over stays in state 3. The routine that would empty the slots (`0x201F9`, every 20
stardates) does so only when **none** of the 36 is free, but slot 13 belongs to a kind that is thrown away after the draw, so it is always free. *Verified* with the
original's routines in the oracle, 2026-12-25: 1,500 draws with all slots in state 3 start no event, with free slots 687; the emptying routine leaves the slots alone when only
slot 13 is free, and empties them when none is. In 8,049 recorded saves slot 13 is free in every one. Not watched as such in the running game.

For the player: the longer a game, the quieter the news; the lucky race pick brings at most eight gifts in a whole game (the eight good kinds), in practice
about 1.4 in 300 turns. About one event comes in 40 turns after turn 50: some 7 of the 28 kinds in 300 turns, 13 in 600 (measured 2026-12-26 with our program, whole games of computer players, #1284). The program does the same in both
modes with the switch off; `Events::periodic_reset` is ported and tested, but nobody calls it, because it could do nothing.

*Read in the routine, never seen to run:* it would have emptied **all** slots at once, in the first turn divisible by 20 in which no slot is free. That includes events that still run
(a plague would simply be gone), the tally of the stars (slot 30 would start again and tell every quarter a second time) and the date of the last event. The Remake's
switch `opt.events.come_again` (on in new games) does not copy that: each kind waits for itself, 20 turns after its own end ([`../design/rule-options.md`](../design/rule-options.md)).

## Other writers and readers

* `0x2332C`: a monster of type 10 .. 14 appears or is lost: slot `19 + type - 10` gets subject, target = star (or a =
  empire and timer 0x14 when the star is -1) and state 4. Reached through the wrapper 0xF9711 from step 25: the monster is
  about to **bomb a colony** (type, planet, -1), was **beaten** in an automatic or tactical battle (type, -1, the winner), or
  **went away by itself** after the battles (type, -1, -1; retreat pass 0xE71C9: type 10 always, 11, 12 and 14 with
  `rnd(2) == 1`, 13 never; the pass runs once after the battles and again for **every** empire in step 29, so with five empires a monster in
  orbit stays with 1 in 64, *verified* oracle 2026-12-24, #652). With this the next step 28 ends the event; without it the slot would run for ever. *Verified* 2026-12-23 in the running original: five prepared saves of a real game (one per kind, 15 turns
  each), every turn equal to the program's.
* `0x2401F`: a colony disappears: its kind 2, 16, 17 events end (state 3, subject cleared); kind 25, 14, 24 events at its star
  end when fewer than two empires see the star.
* `0x23E60` / `0x242FC`: which event is active on a colony / a star (used by the economy: blackout, disease, boom, research
  stop, [`economy.md`](economy.md)).
* The announcement builder `0x21371` is no pure screen routine: it edits the slots of the monster kinds 19 .. 23 while it tells the story (the target
  becomes -1). `sim::collect_news` does the same when the news of a turn are gathered.

## Stand-ins in the check

Callees that belong to other subsystems are replaced in the emulator and the model by the same functions: colony
recalculation `0xE2A70`, planet change notice `0xB206F`, tech gain `0xE4204`, research completion `0xE4410`, relation
event `0x4E3B5`, leader / ship loss `0x941C6` / `0xA163A`, monster spawn `0xA16BF`, colony death `0xDCDAC`, ship loss `0x100618`,
colony damage `0xDD2F2` (request of 0x49 bytes is compared), tech picker `0x58853`, fleet picker `0x100519`, maximum
population `0xE0B4F`.

## Findings that differ from earlier notes

* Kinds 30 / 31 hold the domination tally and a timed roll, not events.
* The research gift of kind 3 is `rnd(50) + 50` (51 .. 100), not 50 .. 99.
* Kind 16 uses `2 x difficulty + rnd(8)` as the multiplier (checked with the oracle).
* Uninitialised stack value: when no empire's population is below 32000 (bad kinds) or above 0 (good kinds) the victim
  picker removes a stale entry; real populations never reach that, the check avoids it.

## Live cases (2026-12-15, 1.31 EN, headless, turn harness, events option off, one turn from a save with injected slots)

Compared with a run of the same save without slots (same pinned random state): kind 11 richness 2 -> 1, kind 12 2 -> 4,
kind 1 planet type 7 -> 8 with the food byte +1, kind 6 +777 BC and kind 15 -30 BC (treasury difference 750 = 747 plus
the income of the richer planet), kind 3 amount 74 (inside 51 .. 100) with the stock reduced and the research target copied
into `a`; all six slots in state 5 afterwards. Running kinds 9, 17 and 25 (timers 6, 3, 4): timer + 1 each, state 2 (the
1-in-20 end roll did not hit). An announced event opens the news screen after TURN, so the harness needs a click to go on
(a local wrapper does it). The creation itself was seen live on 2026-12-13 (forced turns at stardate 35300 to 35316 started the kinds 0, 2, 8, 11 and
12, [`rule-tables.md`](rule-tables.md) 2.1f) and in the recorded turn of an event save.

## C++ port (issue #129)

The random events are ported to C++ (`sim`, pure integer, original arithmetic and order) with the numbers in
`data/rules/classic-1.31/events.rules` ([`../tools/rule-tables.md`](../tools/rule-tables.md)); which kind does what, the slot layout and the
domination tally stay in the code. An event is its kind number.

| File | Content |
|---|---|
| `sim/event_rules.hpp`, `src/event_rules.cpp` | `EventRules::from_rule_file`: good / bad table, planet food, event-luck divisors, chance scale, thresholds, tries, amounts |
| `sim/events.hpp`, `src/events.cpp` | `EventWorld` (the seven tables as bytes, counts, options, last event, evaluation counter, generator, hooks, effects) and `Events`: event-luck roll, slot queries, the pickers, victim choice, creation (`determine_event`), the domination tally, monster and message setters, `turn_effects` with the effect of every kind |

The routines of other subsystems are hooks (`EventHooks`: tech picker, fleet picker, maximum population, colony damage) and everything that
leaves the event code is an `EventEffect` (recalculate a colony, gain a tech, relation event, lost ship / leader, spawned monster, dying colony, ...).

**Tests.** `tests/sim/events_test.cpp` replays generated cases (`events_cases.inc`, written by `original/tools/events_unit_cases.py`:
40 invented worlds, about 3,900 operations, about 400 created events over every kind) with fixed stand-ins for the hooks on both sides, and
has a negative control. Data-gated: [`council.md`](council.md) "C++ port".

## In the turn loop (issue #210)

`sim::run_turn` runs step 26 (creation) and step 28 (effects) with the hooks set and the effects applied in place, so the
draws of the other subsystems come in the original's order (an AI's design rolls inside a technology gain of kind 0, the
fleet picker's draw inside the creation):

| Hook / effect | Original | In the loop |
|---|---|---|
| technology picker | 0x58853 (no draws) | over all empires: the best shield and the strongest beam weapon (top damage; a weapon of field 0x4A counts as weapon 10). Offered: the beam weapon of a field other than 0x4A whose top damage is 0..50 above that weapon's, the closest gap wins (later weapons win ties; the strongest weapon itself counts as gap 1), unless the victim knows it; then the best shield unless the victim knows it. Kind 0 needs at least one. |
| fleet picker | 0x100519 | the victim's ships in flight (mode 1) that are not one turn from their goal, ship slots from the highest, reservoir pick `rnd(k)`; every ship of the victim in flight with the same position, goal and speed byte +0x6C arrives at the goal at once (0xFFDDA). Result: found, number of ships, goal star. |
| maximum population | 0xE0B4F | `Economy::max_population` of the colony's planet for the victim |
| technology gain | 0xE4204 | `Research::gain_app` with the empire's design update inside (as in step 31) |
| research completion | 0xE4410 | `Research::complete_field(empire, field, 1)` with the design update inside |
| colony recalculation | 0xE2A70 | colony step, the owner's food shipping with the colony, the owner's sums (`Ai::colony_calculation`) |
| queue item | 0xB206F | `queue_delete_item` (kind 1 removes item 0x2C) |
| relation event | 0x4E3B5 | `Diplomacy::relation_event(amount, victim, target, 0)` |
| lost leader / ship | 0x941C6 / 0xA163A | `Movement::leader_dismiss` / `Movement::remove_ship` |
| colony damage (kinds 2, 7, 10) | 0xDD2F2 | `ColonyLoss::apply_bomb_hits` on the request record (the bomb record of a battle, attacker 0xFF): the same routine as a bombardment; the losses go back to the event (kind 7 shows them) |
| colony death (kind 24) | 0xDCDAC | `ColonyLoss::destroy_colony(colony, -1)`: no message |
| monster arrival (kinds 19 .. 23) | 0xA16BF | `AiFleets::monster_arrives`, below |
| ship lost in flight (kind 26) | 0x100618 | `AiFleets::lose_ship_in_flight`, below |

Verified (2026-12-17, 1.31 EN): the recorded original turn from the no-contact save `oN-t55` (an AI empire gets an event of
kind 0) matches the C++ loop draw for draw in every step (`turn_parity_test`, the 86 design rolls in step 28), and the AI
lockstep of that turn is byte-equal (players, ships, leaders). Unit test: `tests/sim/turn_test.cpp` (kinds 0 and 6 in step 28).

**Verified** (routine oracle, 2026-12-18): 23 event kinds were put into 23 saves of a game with contact (529 cases, step 28): every
table, draw and the generator state equal the original's in all 529 cases, the four effects of this table included.

### Monster arrival (0xA16BF)

1. The roaming design of the monster's owner number (10 .. 14; the routines 0x57C0B, 0x57E1B, 0x57A02, 0x57D14, 0x57B1C).
   Common: roaming flag, fixed drive of the owner (2, 4, 6, 6, 2), all-round arcs, combat speed = drive table value.

   | Owner | Hull | Computer byte +0x15 | Special bit | Extra speed | Picture +0x5C | Weapons (id x count, mods, ammo) |
   |---|---|---|---|---|---|---|
   | 10 | 3 | 2 | 0x27 | 0 | 0x08 | 0x2D x 2; 0x17 x 5, ammo 10 |
   | 11 | 4 | 5 | - | 0 | 0x09 | 0x2A x 1, mods 2; 0x1A x 5, ammo 10 |
   | 12 | 4 | 5 | - | 4 | 0x0A | 0x29 x 20, mods 4; 0x28 x 1, mods 0x4000 |
   | 13 | 3 | 4 | 0x13 | 8 | 0x0B | 0x2C x 2 |
   | 14 | 4 | 2 | 0x0A | 0 | 0x0C | 0x2B x 5, mods 2 |

2. The position (0xA1762) is computed in **pixels of the galaxy map at its present zoom** (`down(v) = v x 10 / scale`,
   `up(v) = v x scale / 10`, scale word 0x191992, saved at 0x32892), with `s = down(30)` (one parsec): `n = rnd(5) + 1` steps,
   `d = s x n + 10`. East is possible when `x + d < 526`, west when `x - d > 21`, south when `y + d < 420`, north when
   `y - d > 21`; with both sides free `rnd(2) == 1` means west (then the same for north), with none the offset is 0. Offset
   per axis = `s`, plus `rnd(s)` for each further step (x before y). The result is kept inside the map minus the size of the
   largest star icon (33; 37 in a session that generated a new galaxy) and converted back with `up`.
3. The ship is created there (0x100010) and gets the trip to the star (0xFF799, 0xFFD08); mode 1 and star + 500 are set
   even when the trip plan fails.

**Quirk:** the zoom the player left the galaxy map at changes where the monster appears (rounding, and how much of the
map the fixed limits 526 x 420 cover). *Verified* 2026-12-26 in play (1.31 English, #1233): from one save and one state of the generator the monster came to (591, 472) with the map
zoomed to scale 10 and to (591, 469) with the whole galaxy (15); the draws are the same, and the zoom stays after the turn. After loading the original shows the whole galaxy (#1150).
Classic gives the turn the scale the player left the map at (`zoom_of_turn` in `app.cpp`; with several people the one of who ends the turn), unless `fix.events.arrival_without_zoom` is on. The Remake always
takes the whole galaxy: what a player looks at decides nothing there, and recordings need no zoom.

### Ship lost in flight (0x100618)

Every turn the event of kind 26 runs, its empire loses one ship in flight (mode 1): a reservoir pick from the highest slot down,
`rnd(k)` for the k-th candidate. Its leader goes to the pool first (0x944A3), which clears his travel time. The next test, "he stays there when he is still travelling
(leader +0x37 > 0)", therefore never holds: who was on his way is treated like one on board (*verified (oracle)* 2026-12-26, #1426; kind 8 does not ask at all). He leaves the empire, except when the player byte +0x1CA is 3: then he takes over the ship of
kind 0 with the largest hull that has no leader and flies in the same fleet (same owner, mode, position, goal, speed byte +0x6C; the
highest slot wins ties), stays in the pool when the fleet has no such ship, and leaves when there is no other ship. The lost
ship gets mode 8 and is cleared by the next turn's clean-up step.
