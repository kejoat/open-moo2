# Galactic council and the end of the game (issue #115)

Status 2026-12-15, 1.31 English `ORION2.EXE`. Model: [`original/tools/council.py`](../../original/tools/council.py) (part 2, #123: [`endgame.py`](../../original/tools/endgame.py), section 9), check:
[`original/tools/oracle/check_council.py`](../../original/tools/oracle/check_council.py) (routine oracle, [`routine-oracle.md`](routine-oracle.md)),
tests `original/tools/tests/test_council.py`. Names are ours ([`labels.csv`](labels.csv)); screens and texts are not described. Marks:
*oracle* = the model equals the original's routine on random inputs (whole player table, globals, effects, random state); *live* = seen in the
running original (headless, 2026-12-15); *static* = read from the code only. Clips: [`videos.md`](videos.md). Diplomacy values the votes read:
[`diplomacy.md`](diplomacy.md).

## 1. State

| Address | Save offset | Name | Meaning |
|---|---|---|---|
| 0x1920E2 | 0x32840 u16 | `session` | 0 no council yet, 1 a meeting runs or ended without a result, 2 the human was elected, 3 somebody else was elected. **Value 3 is also the diplomacy "total war" mode** ([`diplomacy.md`](diplomacy.md): every pair is set to total war, event kinds are damped), and 0 is required by the random events that start after turn 50 (consumers below) |
| 0x1920E4 | 0x32842 u16 | `next_turn` | turn number (the stardate counter minus 35000, +1 per turn) of the next meeting; 25 at the start of a game (the new-game routine writes 0x19) |
| 0x1920E0 | | `winner` | s16 empire whose election the human accepted, -1 none (reset by the new-game and load routines) |
| 0x1920D8 / D9 | | candidates A, B | the two empires with the most votes |
| 0x1920DD | | `side` | 0 = A, 1 = B: the leading / elected candidate |
| 0x1920DE | | screen state | 0 open, 1 speech, 2 vote cast, 3 abstained, 4 result, 5 no result, 6 refused, 99 done (screen only; the model keeps it so that the oracle can compare it) |
| 0x1920DC | | `chosen` | the candidate the AI empires side with after the human refuses |
| 0x1920DA / D4 | | voter / its votes | the voter being processed (0xFF none) and its vote weight |
| 0x1920D6 | | `total` | s16, all votes of the meeting |
| 0x1920C8 / CA | | tally A / B | s16 votes cast for each candidate |
| 0x1920B4 / B6 | | candidates' own votes | their own weights |
| 0x192030 / 0x192020 | | voter ids (u8[8]) / votes (s16[8]) | the voter list, sorted by votes |
| player +0xE71 | | `last_vote` | empire this one voted for at the last meeting, 0xFF abstained or never (0xFF at the new game) |
| player +0xE72 | | `master` | empire this one surrendered to, 0xFF none |
| player +0x1EF .. +0x1F1 | | `orion`, `antares`, `council_win` flags | final-score parts; set by the battle result (Orion, Antares) and by an accepted election |

## 2. When a council meets (`council_trigger` 0x168AF, oracle)

Called at the end of the turn-end sequence (after all the empires' turn steps, before the stardate advances), **only in game mode 0** and
when the end-of-game suppression byte 0x1A4E74 is 0 (mode 1 and the multiplayer modes never hold one). The meeting convenes when **all** of:

1. turn = the stardate counter minus 35000 is at least 25;
2. turn >= `next_turn`, or `session` is still 0;
3. more than 2 empires are not eliminated;
4. at least half of the stars (star count / 2, truncated) carry an owner mark: star byte +0x14 is not 0xFF. The mark (`star_mark` 0x7A1A8,
   refreshed for every star by `ship_icons_update` 0x8A4C4, *oracle*, section 9a) is the empire that has **colonies** on the planets of the star:
   the current empire (0x19199C) when it has one there, else the empire with the most colonies there (lowest number on a tie), else 0xFF. Only
   empires the current empire can see count: the current empire itself and those it has contact with (player byte +0x584 + empire), or everybody
   when the player bytes +0xE75 or +0x8BA of the current empire are set (a debug switch, 0 in normal games). Fleets do not mark a star,
   outposts do: an outpost is a colony record with byte +6 set, and the count does not ask for that byte (corrected 2027-01-01, #2817; read in our port, whose mark equals the original's in the oracle, 9b; on the map such
   a star has its owner's colour, [`galaxy-map.md`](galaxy-map.md)). So the meeting needs a game where colonies and outposts of the human and of empires he knows cover half of the stars.
   In the original's galaxies that is 10, 18, 27 or 35 stars. The Remake has larger ones and a rule that keeps these numbers (`opt.council.as_early_as_usual`, #1430).

When it convenes `next_turn` becomes turn + 25 (stored after the meeting returns; *live*: 55 for a meeting at turn 30).

## 3. The meeting (`council_convene` 0x15239)

1. **Set-up** (`council_setup` 0x156D4, logic 0x15764..0x159BA, oracle). Votes of an empire = population / 10 rounded up (`council_votes_of`
   0x15B90). Not eliminated empires only. Candidate A = most votes (the lowest number wins ties), candidate B = most votes of the rest. The voters
   are all other empires (**including the human when he is no candidate**), sorted by votes descending (stable bubble sort), `total` = all
   voters' votes + both candidates' own votes. Candidate bytes keep their old value when nobody qualifies as B (uninitialised at the first meeting).
2. `session` = 1, tally 0.
3. **AI votes** (`council_ai_votes` 0x15EBC, oracle): for every voter in list order (never the human) two draws, first "does it back A", then
   "does it back B" (`council_voter_leans` 0x16021, section 4). A only -> vote A, B only -> vote B, both or neither -> abstain. Then candidate A
   votes for itself (unless it is the human; weight 0 -> abstain) and candidate B likewise.
4. **The human's vote** (`council_human_vote` 0x1633C, oracle with the dialog stubbed; *live*): a dialog with three answers: first candidate,
   second candidate, abstain. His weight is his own population / 10 rounded up. The human may vote whether or not he is a candidate.
5. **Result** (`council_count_votes` 0x15DF8, oracle): needed = (total x 2 + 2) / 3 (integer division). A with tally >= needed wins, else B,
   else no result. A result sets `session` = 2 when the winner is the human, 3 otherwise; no result leaves `session` = 1.
6. **The human's answer** (`council_answer` 0x1660B, oracle, *live*): only when somebody won. The dialog asks whether the ruling is accepted:
   * **Yes**: `winner` = the elected empire, its `council_win` flag +0x1F1 = 1; when the winner is the human the winner's clips run at once
     (`WININFIN` then `GENWINFN`, [`videos.md`](videos.md)). The game then ends at the next end-of-game check (section 6). *Live*: accepting an
     AI empire's election gave `winner` = that empire and the loser clip (387 frames) in the same turn end.
   * **No** (*live*): `chosen` = the other candidate when the human was elected, else the elected one. Every other empire that is not eliminated,
     not the human and not `chosen` surrenders to `chosen` when it has no master and `chosen` did not surrender to it (section 5). The absorption
     pass runs at once. Then `chosen` ends the trade, research and tribute agreements with the human, breaks the pact and declares war on him
     (the diplomacy routines 0x519AC, 0x5175B, 0x51C02, 0x5138E, 0x51078, [`diplomacy.md`](diplomacy.md) section 4). The game goes on with
     `session` 2 or 3 (mode 3 = total war between all pairs from the next diplomacy step on, section 7).
   * Closing the dialog differently (a function key) changes nothing: `session` stays 2 or 3 and the game goes on (*live* 2026-12-29: [`council-screens.md`](council-screens.md) section 6).

*Live case 1* (headless, a start save moved to turn 30, one code byte pair changed so that the stars condition holds, random state pinned):
five empires, every empire 1 vote (population 8), human = candidate A, AI voters abstained, candidate B voted for itself, the human voted for
himself: tally 1 : 1, no result, `session` stays 1, `next_turn` 55; set-up values, the random state after the six draws (0xA1894194 -> 0xDD19317E) and the whole player table after the votes equal the model's (0 bytes differ).
*Live case 2* (same save, voters allied with candidate B and at peace with the human): all three AI voters voted B (certain: alliance score
200), the human abstained: tally 0 : 4 of 5, needed 4, B elected, `session` 3; table equal to the model before and after the answer (0 bytes);
answer Yes -> `winner` = B, flag +0x1F1, loser clip with 387 frames at the turn end. *Live case 3* (human voted for himself, answer No): the
three AI voters were eliminated in the order 4, 3, 2 (absorbed into B, master bytes back to 0xFF), treaty human/B = 5 (war), the game went on.

## 4. How an AI voter decides (`council_voter_leans`, oracle)

For candidate C (the other candidate O) and voter V the score is a signed 16-bit value:

* V has treaty state >= 4 (war) with C: **-1** (never); treaty 2 (alliance): **200** (always);
* otherwise: attitude of V about C (+0x617) + reputation (+0x6D7) + 2 x opinion (+0x7EE) - 20 x the s16 at +0x827 for C;
  +100 when V is at war (state >= 4) with O; +40 when C owns the Orion planet's colony (`orion_owner` 0x78398: first normal planet at star 0 with
  people); +40 when C has the race pick +0x8B3, -100 with the pick +0x8B2; +30 when C knows technology #200 (byte +0x1DF = 3); +50 when V voted for C at the last
  meeting (+0xE71); +50 for a non-aggression pact (treaty 1); +25 for a trade treaty; +25 for a research treaty;
* when C is the human and the difficulty is above 2: score = score x 6 / (difficulty + 6) (integer division);
* the voter backs C when a draw `rnd(200)` (1..200) is <= the score.

**The sign of +0x827.** This is the memory of answers and gifts (`remember_gift`, [`diplomacy-actions.md`](diplomacy-actions.md)): a yes or a gift raises it, a refusal lowers
it. In the price of an exchange it counts for the giver with the same 20, here it is taken off, so kindness costs votes, and a gift can lower the whole score although it raises
the attitude. Very probably a slip, but not provable: nothing in the original says what was meant. It moves only with what a person does, for both sides of the pair, so it is 0
between computer empires. A new game sets a start value by character only for a computer empire with a lower number than the person (`init_pair_state`, by our port); people get the
first numbers, so in an ordinary game it begins at 0. The Remake turns the sign round with `fix.diplomacy.council_memory` (#2281), Classic keeps it.

Oracle: edge draws (draw = score - 1, score, score + 1, 1, 200) found by searching a generator state, plus the real generator.

**Attitude events of a vote** (`council_cast_vote` 0x161E4, oracle): vote A: +24 (kind 0x10) about the voter for A, -12 (kind 9) for B; vote B
likewise; abstain: -6 (kind 0) for each candidate; the voter's +0xE71 = the empire voted for (0xFF when abstaining). They go through the
diplomacy relation event, so they only act on AI candidates with contact, and not at all when `session` is 3. A human candidate gets no event.

## 5. Surrender and absorption (`surrender_*` 0xE4CD2 / 0xE4D06, `absorb_pass` 0xE4DC9, oracle)

* `surrender_allowed(a, to)`: the master of `to` is not `a` and `a` has no master.
* `surrender_set(a, to)`: master of `a` = `to`; everybody whose master was `a` now has `to` as master; when `to` has a master itself, everybody whose
  master is `to` gets that master (one step of chain flattening).
* `absorb_pass` (also a step of **every** turn, after the espionage step): for every star (last to first) and empire (last to
  first) with a hand-over mark (star +0x67 + empire != 0xFF) the star handover runs (`star_handover` 0xE493A: moves the presence, clears the
  mark); then for every empire (last to first) with a master `absorb_empire` (0xE4B5F): its ships change owner, its techs are given to the master
  (known ones), its colonies pass over, spies are recalled, the treasury (+0x32) and the first per-turn total (+0x36, not +0x40) are added to the master's, the master byte is
  cleared and the empire is eliminated (`empire_eliminate` 0xE45FF). The council check records these bodies' arguments
  (`("absorb", empire, master)`, `("star_handover", star, empire, new owner)`) and compares them with the model's effect list; the bodies themselves
  are ported in `endgame.py` and checked in section 9b. *Live*: the three absorbed empires had the eliminated byte set (+0x24 = 1).
* **An offer is no hand-over yet (#1184).** A computer empire that gives up a star in a battle (step 25) leaves 8 + the attacker's number there (16 + in a
  game for 13 empires); step 5 of the next turn decides about it. When a ruling is refused in the same turn, the pass after the council would take the
  offer for the number of an empire. The remake leaves offers to step 5, in both modes; what the original does with one there is not known (*read only*).
  In a save that already has such an owner the star goes to the empire it was offered to, else to the computer empire with the most colonies: step 5 asks more (whether the
  star may be given away), but the number of the former owner is written over in every place, so that cannot be asked any more.

## 6. The end of the game (`turn_advance` 0x13870, oracle with the screens and clips recorded)

After the turn is processed, **when the game mode is not 2 or 3 and the suppression byte is 0**, checked in this order (the first hit wins):

| # | Condition | Clip | Score for |
|---|---|---|---|
| 1 | no human empire left alive (type 100, not eliminated) | loser clip (`LOSERFIN`) | the current empire |
| 2 | at most one empire alive | win clip (`GENWINFN`) | `last_winner` 0x139E8: the council winner when set, else the last empire (highest number) that has the Antares flag or is not eliminated |
| 3 | `winner` = -1: every empire (last to first) with the Antares flag +0x1F0 | the Antares clip then the win clip (`ANWINFIN`, `GENWINFN`), per flagged empire | that empire |
| 4 | `winner` set and not the current empire | loser clip | the current empire |
| 5 | `winner` is the current empire | none (its clips ran at the answer) | the current empire |

Each case computes the final score (0x9F712 shows it, `final_score` 0x9D977 computes it: section 9) and sets the screen id 10 (the score screen); otherwise the screen id is
reloaded from 0x191A10. At the end the per-empire byte +0x2D is cleared for all empires and the word at 0x1919E2 becomes 0xFFFF. A game
that is not over (no case) simply goes on. Ways a game ends, in short: the human is eliminated (1), only one empire is left (2), the human
defeats the extra enemy's home star (3: `battle_outcome` 0xE938C sets the flag +0x1F0 of the winning attacker when the battle is at the extra star, number = star
count), or a council ruling is accepted (4, 5). Capturing the Orion planet only sets flag +0x1EF (a score part).

*Verified* 2026-12-26 with two and three humans at one computer: cases 2 and 3 name the winner whoever sits at the computer ([`hotseat.md`](hotseat.md) "The end").

*Live* (case 2 above): accept -> the loser clip ran (frame count 387 read from the open stream) for a human who accepted another empire's election.

## 7. Consumers of `session`

Every place of the program that holds its address was read (2026-12-24, 24 places; marks behind each):

* The diplomacy step (0x4DD6B) sets every pair to total war with attitude -100 each turn in mode 3 ([`diplomacy.md`](diplomacy.md) 3.1 d, oracle), and the worst relation of a pair (0x50FDF) is 0 then (oracle).
* The first contact (0x50B57) and the messages to the human (0x4EB06) leave messages out in mode 3 (oracle, `check_diplomacy_ai.py`).
* The wishes (0x544A1) have a branch for 1 (oracle, `check_diplomacy_talk.py`).
* **The audience (0x16C4E): with 2 or 3 the empire refuses to talk** (*verified* DOSBox, [`diplomacy-audience.md`](diplomacy-audience.md) "Refusals").
  A request that was queued before the meeting is still asked afterwards, and a yes makes peace or trade in the last war: the messages are chosen in step 44, the council meets in
  step 46, and nothing between them clears the byte (*read only*). The Remake takes such requests back (`fix.diplomacy.outdated_requests`, #1715).
* **After a refused own election (2) an enemy can still offer peace** (*verified* 2026-12-29, 1.31; the 2 was written into a save with wars of 200 turns): in the next turn one of four enemies came with
  message 0x55 and offered a tribute, and a yes made the peace (treaty 3), while audiences stay refused. The war talk (0x4F694) asks for the length of the war only, and only 3 leaves it out. The Remake does the same (#2402).
* Two news that are no events ([`events.md`](events.md), slots 30 and 31; oracle): the early mark "nearly half of the stars" (0x23563) and the news of slot 31 (0x2373F, after turn 50) need 0. (An earlier note here took them for
  the flux event; the flux does not ask for the council.)
* The rest is the council itself, saving, loading and the network.

## 8. Not ported / open

* The score screen, the hall of fame, the clips and the council screens are ported ([`hall-of-fame.md`](hall-of-fame.md), [`council-screens.md`](council-screens.md), #207); the winner's ceremony and the animation too.
* The turn applies the hand-over and absorption bodies (`apply_council_bodies`): colony hand-over (data part of 0xE481F: owner, colonists' owner bits, present mask, then its recalculations: star marks, fleet travel times when the colony was transferring, environment, pop limits, queue cleared, the new owner's empire sums), star marks (0xE5296), colony destruction (0xDCDAC, without a message) for the outposts an empire still has when it leaves the game without a master (an absorbed empire's outposts go to its master like its colonies, *verified* 2026-12-19, routine oracle, 30 cases), ship owner change and removal (movement port), officers to the pool, technology gain (research port). *Verified 2026-12-18* (routine oracle, `original/tools/oracle/colony_handover_ref.py`, test `tests/sim/colony_handover_played_test.cpp`): the whole hand-over (0xE481F, with all its callees running for real) and the colony destruction equal the C++ bodies in the colony, planet, star, player and ship tables, the draws and the random state on 168 of 168 cases (six saves, colony bytes +6, +0x129, +0x13F, +0x163 varied; transfers and destructions). The order inside the hand-over is the original's: star marks, fleet travel times, environment, pop limits, queue, the colony step with the owner's food shipping (0xE1E84, only when byte +6 is clear), the owner's sums, then the colony flag byte +0xDC cleared and the star's present mask gains the owner. Control: without the 0xE1E84 step 80 of the 168 cases differ. Steps 23 and 25 as a whole (hand-over marks, absorption, an empire that lost its last colony) are *verified 2026-12-19* (#172): the changed saves of `turn_steps_ref.py --change falls`, every table and draw after every step of the turn.
* The galaxy bodies the end-of-game bodies call (colony hand-over 0xE481F, star recalculation 0xE5296, colony destruction 0xDCDAC, ship removal
  0xA163A, leader release 0x933F2 (ported in `leaders.py`), tech gain 0xE4204 (ported in `research.py`), the two fleet screen updates): recorded as
  effects in the model and replaced by stand-ins in the oracle.
* Multiplayer modes (2 and 3) skip the end checks; the meeting itself is only started in mode 0.
* Meetings with a human voter and a human candidate were seen in the running original on 2026-12-20 and 2026-12-23 ([`council-screens.md`](council-screens.md) section 5: up to eight empires, votes 14 : 1 of 18 and 15 : 1 of 19).
* A meeting with a human voter, many votes and real attitudes is checked since: three turns of recorded games with a human who voted (#481, `local/refs/council-turn`) and
  the councils of eight real games ([`turn-sequence.md`](turn-sequence.md)); the oracle covers the whole value ranges.

## 9. The end of the game, part 2 (issue #123): score, marks, bodies

Model: [`original/tools/endgame.py`](../../original/tools/endgame.py), check:
[`original/tools/oracle/check_endgame.py`](../../original/tools/oracle/check_endgame.py) (oracle on the tables of a real save with random owners,
colonies, ships, leaders, empires, picks, treaties, spies; whole tables, work block and recorded calls compared; 7 checks, 0 mismatches), tests
`original/tools/tests/test_endgame.py`.

### 9a. The final score (`final_score` 0x9D977, oracle + *live*)

All parts are 16-bit words (the original adds and stores 16 bits), the empire's record is meant. Parts and the score screen's lines:

| Part | Rule |
|---|---|
| time | `((size + 1) x 20 + 80) x empires - turns`, with `size` the galaxy size byte (0x191CB2), `empires` the player count and `turns` = stardate counter - 35000 (signed 16 bit); 0 when the empire has no colony people at all. A signed word, below 0 in a long game, and the page shows it so (*live* 2026-12-26, 1.31 English, #1312: medium galaxy, 5 empires, turn 690: -90 in the row, `(-60 x 1.0) -59` as the total) |
| people | the sum of the population byte (+0x0A) of the colonies it owns |
| conquest | 50 for each empire of the game whose stamp word at +0x1F2 + 2 x k is not 0 (the stamp is set when this empire eliminated k: the stardate, written by `empire_eliminate` into the table of the empire named by byte +0x204 of the dead one) |
| captured colonists | the word +0x202 x 2 / (size + 1) |
| tech | 3 for every research area (83 bytes at +0xC4) in state 3, plus 5 for every non-zero byte of the eight at +0x21C |
| Orion | 100 when byte +0x1EF is set (captured the Orion planet) |
| Antares | 250 when byte +0x1F0 is set (defeated the extra enemy's home star) |
| council | 100 when byte +0x1F1 is set (an accepted council ruling named this empire) |

In a game of the Remake the parts, their sum and the percent are kept in full (`EndgameRules::whole_numbers`, #2179): the numbers of a mod or the longer tables can leave 16 bits. Only the score itself
stops at 32,767, the most the file of the hall of fame can hold, and the page shows the same number.

`total` = the sum of the eight parts; `percent` (`race_modifier` 0x58F4A, oracle): 100, or 100 + 10 x the race builder points left. The points
left are 10 minus the costs of the empire's race picks (the 31 bytes at +0x89F: nine pick bytes compared with nine code triples give a cost
column, the first byte halved indexes a further cost row, 22 flag bytes add flat costs; the costs are the bytes of the race table's own record,
an input of the model that the importer takes from the player's data), plus 4 when the byte +0x155 of the empire is 3. Result =
`(total x percent + 50) / 100` (signed words, C division), the number the score screen shows as the total.

*Live* (headless, 2026-12-15, 1.31 English, a copy of the turn-30 start save; the council winner word 0x1920E0 set to the human so that the end
check of the turn end shows the score screen without clips, the player record changed through the REST API): two runs, every part and the work
block's total and percent equal to the model: run B (Orion and council flags, 123 captured colonists, two eliminated empires, ten more finished
areas, two flag bytes): parts 569 / 8 / 100 / 123 / 58 / 100 / 0 / 100, total 1058 on screen; run C (no picks, Antares flag, 3001 captured colonists):
percent 240, total 9238. Both equal the model (11 words each).

### 9b. Bodies checked by the oracle

* `empire_eliminate` 0xE45FF: sets the eliminated byte; for every colony of the empire (last to first) with byte +6 set the colony is destroyed
  (cause -1, recorded); every leader of the empire gets state 0xFE, its officer / star slot is freed and its owner becomes 0xFF; its ships are
  scrapped (recorded); the star marks are refreshed; for every empire its spies at the dead one go home (the dead empire's own spy bytes become 0)
  and both treaty rows (+0x627, +0x62F, +0x637 bytes, +0x63F words) between the pair are cleared; its two totals (+0x36, +0x40) and the treasury (+0x32)
  become 0; the killer's stamp is written (section 9a, only for a killer byte below 8).
* `absorb_empire` 0xE4B5F: ships and their officers change owner (officer released, recorded); the known techs are given to the master (tech ids 82
  down to 0, only when the master may get them); the colonies pass over (recorded with their star refresh); the dead empire's spies at every other
  empire are added to the master's home pool (cap 63); the master gets the dead empire's treasury and first total; the master byte is cleared; then the
  elimination above runs.
* `star_handover` 0xE493A: the empire's colonies at the star pass to the new owner; the star's owner bit mask (+0x38) loses the empire and gains the new
  owner, the present bits (+0x33) gain the new owner; the star is refreshed; byte +0x37 = 0xFF; the empire's leader slot at the star (+0x42 + empire) goes back
  to the pool; the hand-over mark (+0x67 + empire) is cleared.
* `star_mark` / `ship_icons_update`: section 2 point 4.

### 9c. Hall of fame (the screens and the file, seen in the running game, are in [`hall-of-fame.md`](hall-of-fame.md), issue #207)

The score screen routine keeps ten entries (name, score word, race number, difficulty byte, race name) in ascending score order in memory and in a file in
the save folder. It sorts a copy of (score, index) pairs through the C sort, takes the last sorted entry whose score is at most the new score and, when
there is one, shifts the entries below it down by one slot and stores the new entry there (the lowest entry drops out). When the byte +0xE69 of the
empire is set (a cheat flag, 0 in normal games) nothing is entered; otherwise one of two messages is shown, depending on whether the score beats the best
entry. The order of equal scores depends on the C library sort; the remake (`sim/src/hall_of_fame.cpp`) sorts them stably.

## 10. C++ port (issue #129)

The council and the end-of-game checks are ported to C++ (`sim`, pure integer) with the amounts in `council.rules` and `endgame.rules`
([`../tools/rule-tables.md`](../tools/rule-tables.md)); the player-record terms of a vote and the layouts stay in the code. The race-pick
cost record the final score reads is an input (`EndgameState::race_costs`), not a rule table of its own: from the player's data in a game of Classic, built from the game's rule tables (mods included, `sim::race_cost_record`) in a game of the Remake.

| File | Content |
|---|---|
| `sim/council_rules.hpp`, `src/council_rules.cpp` | `CouncilRules` and `EndgameRules::from_rule_file` |
| `sim/council.hpp`, `src/council.cpp` | `CouncilState` (player table, generator, council globals, star marks) and `Council`: votes, trigger, voter score, cast vote, set-up, AI votes, human vote, result, surrender, answer, absorb pass, end check, `open` (up to the AI votes), `finish` (the rest), `hold_council` (both) |
| `sim/endgame.hpp`, `src/endgame.cpp` | `EndgameState` and `Endgame`: final score (race modifier, parts), star owner mark, spies, elimination, absorption, star hand-over |

The diplomacy routines the council calls (attitude event, ending trade / research / tribute, breaking a pact, declaring war) and the
colony, ship, leader and tech routines the end-of-game bodies call are recorded as effects (`CouncilEffect`, `EndEffect`); the diplomacy
port (#128) wires them to the real routines.

**Tests.** `tests/sim/council_test.cpp` replays generated cases (`council_cases.inc` and `endgame_cases.inc`, written by
`original/tools/council_unit_cases.py`: 40 invented worlds each, about 1,700 council and 1,900 end-of-game operations, the council state
compared after every operation) and has negative controls. **Data-gated, all four ports** (`tests/sim/leaders_save_parity_test.cpp`):
`original/tools/leaders_save_cases.py --save-dir DIR --out FILE` writes, for every 1.31 save, the model's result of one leader turn, of the
event creation plus the per-turn effects, of one council meeting plus the end check, and of the star marks plus every empire's final score;
`OPENMOO2_LEADERS_CASES=FILE MOO2_SAVE_DIR=DIR` runs the C++ ports on the same saves. The options and globals the stages read are taken at the offsets
of [`save_layout.py`](../../original/tools/save_layout.py), the one place for them; the winner is in no save and starts as "nobody". Until 2026-12-24 (#1026) both sides read
other bytes for the two options of the events, the galaxy size and the winner, so random events were always off, attacks of race 13 too, and somebody had always won. With the right
values all 362 saves (1,448 stages) are equal as well. The case file holds values derived from the player's saves: keep it under `local/`. Result: see the issue comment.
