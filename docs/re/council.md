# Galactic council and the end of the game (issue #115)

Status 2026-12-15, 1.31 English `ORION2.EXE`. Model: [`original/tools/council.py`](../../original/tools/council.py), check:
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
4. at least half of the stars (star count / 2, truncated) carry an owner mark: star byte +0x14 is not 0xFF. The mark is the map's star owner
   (refreshed by the ship-icon update 0x8A4C4 through 0x7A1A8: the current empire when it has presence at the star, else the empire with the most,
   0xFF when none; *static*, hypothesis for the exact presence rule). Saves of a start or of a quiet game carry very few marks, so the meeting
   needs a game where the empires have spread.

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
   * closing the dialog differently changes nothing.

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
  a colony); +40 when C has the race pick +0x8B3, -100 with the pick +0x8B2; +30 when C's government is 3; +50 when V voted for C at the last
  meeting (+0xE71); +50 for a non-aggression pact (treaty 1); +25 for a trade treaty; +25 for a research treaty;
* when C is the human and the difficulty is above 2: score = score x 6 / (difficulty + 6) (integer division);
* the voter backs C when a draw `rnd(200)` (1..200) is <= the score.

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
  (known ones), its colonies pass over, spies are recalled, treasury and the two per-turn totals are added to the master, the master byte is
  cleared and the empire is eliminated (`empire_eliminate` 0xE45FF). Both bodies are galaxy code; the oracle records their arguments
  (`("absorb", empire, master)`, `("star_handover", star, empire, new owner)`) and the model's effect list must equal them. *Live*: the three
  absorbed empires had the eliminated byte set (+0x24 = 1).

## 6. The end of the game (`turn_advance` 0x13870, oracle with the screens and clips recorded)

After the turn is processed, **when the game mode is not 2 or 3 and the suppression byte is 0**, checked in this order (the first hit wins):

| # | Condition | Clip | Score for |
|---|---|---|---|
| 1 | no human empire left alive (type 100, not eliminated) | loser clip (`LOSERFIN`) | the current empire |
| 2 | at most one empire alive | win clip (`GENWINFN`) | `last_winner` 0x139E8: the council winner when set, else the last empire (highest number) that has the Antares flag or is not eliminated |
| 3 | `winner` = -1: every empire (last to first) with the Antares flag +0x1F0 | the Antares clip then the win clip (`ANWINFIN`, `GENWINFN`), per flagged empire | that empire |
| 4 | `winner` set and not the current empire | loser clip | the current empire |
| 5 | `winner` is the current empire | none (its clips ran at the answer) | the current empire |

Each case computes the final score (0x9F712, not ported, section 8) and sets the screen id 10 (the score screen); otherwise the screen id is
reloaded from 0x191A10. At the end the per-empire byte +0x2D is cleared for all empires and the word at 0x1919E2 becomes 0xFFFF. A game
that is not over (no case) simply goes on. Ways a game ends, in short: the human is eliminated (1), only one empire is left (2), the human
defeats the extra enemy's home star (3: `battle_outcome` 0xE938C sets the flag +0x1F0 of the winning attacker when the battle is at the extra star, number = star
count), or a council ruling is accepted (4, 5). Capturing the Orion planet only sets flag +0x1EF (a score part).

*Live* (case 2 above): accept -> the loser clip ran (frame count 387 read from the open stream) for a human who accepted another empire's election.

## 7. Consumers of `session`

Static, for the other modules: the diplomacy turn steps treat 3 as total war ([`diplomacy.md`](diplomacy.md) 3.1 d, event damping); the AI message
chooser (0x4EB06) and the AI event routine (0x50B57) skip some messages in mode 3; random events 0x2373F and 0x23563 (hyperspace flux and the
related event slot) require `session` = 0 after turn 50; the AI's request logic (0x544A1) has a branch for `session` = 1 (the richest empire
proposing something); the diplomacy audience screen (0x16C4E) picks its mood text by 2 or 3. All of them read the word; none writes it.

## 8. Not ported / open

* The score (0x9EA3B and helpers: parts for turns, population, technology, council win +100, Orion +100, Antares +250, captured colonists,
  scaled by galaxy size and difficulty) and the hall of fame: a separate item.
* Bodies of `absorb_empire`, `star_handover`, `empire_eliminate` (galaxy code), screens, texts, the ceremony of the winner.
* Exact meaning of the star byte +0x14 beyond "presence mark" (hypothesis); multiplayer modes (2 and 3) skip the end checks; the meeting
  itself is only started in mode 0.
* Not checked live: a meeting with a human voter, many votes and real attitudes (only populations of 8 were available at the start); the
  oracle covers the whole value ranges.
