# Leaders: pool, offers, hiring, experience, release, death, AI (issue #112)

The leader records (67 x 59 bytes, [`formats/save.md`](formats/save.md) part 2 and 4), their hire cost and upkeep
([`economy.md`](economy.md) "Officer upkeep"), and the bonuses they give in combat, ground combat and espionage
([`combat.md`](combat.md), [`espionage.md`](espionage.md)) are documented elsewhere. The screen that lists and hires leaders is described in [`leaders-screen.md`](leaders-screen.md). This page is the rest: **when leaders
are offered, how they are hired, gain experience, leave and die, what the AI does with them, and what every skill does.**
The Python model is [`original/tools/leaders.py`](../../original/tools/leaders.py), checked against the original with the routine
oracle ([`routine-oracle.md`](routine-oracle.md)) by `original/tools/oracle/check_leaders.py`. No leader names or texts appear
here: a leader is `leader record N` (its index 0..66), a technology `tech #N`, a skill is named by its bit.

Status of the findings: **verified** = oracle (the original's routine against the model, whole leader / player / ship / star
tables, effect lists and random state) and, where stated, a live turn of the running original; **static** = read from the
code only.

| Area | State |
|---|---|
| Offer chance, pick, roll, pending offer | **verified** (oracle, live) |
| Experience gain, level up, release reset, offer timers, travel timers | **verified** (oracle, live) |
| Hire, offer replacement, gift technologies, hire cost, AI decision to hire | **verified** (oracle, live) |
| Release, death, unassign, assign to ship / colony, marooned leaders, start-of-game offers | **verified** (oracle) |
| AI assignment of idle leaders (which ship / colony, section 11) | **verified** by the AI lockstep (2026-12-17), ported |
| Combat experience amounts, human screens | **verified** ([`tactical-ai.md`](tactical-ai.md) 13, oracle 2026-12-18; section 12, 2026-12-19) |
| Skill table with the role of every skill | roles taken from the consumers (code), see section 9 |

## 1. State of a leader record

`status` (+0x39), `employer` (+0x3A), `timer` (+0x37), `assigned` (+0x35), `experience` (+0x24), `kind` (+0x23: 0 ship
officer, 1 colony leader). The states and the routines that move a record between them:

| status | meaning | entered by | left by |
|---|---|---|---|
| 0xFF | in the pool (not in play, no employer) | start of the game; release | offer roll sets only the employer; offer / hire sets the status |
| 0xFF + employer set | **pending offer** (the empire's `+0x5A1` names the record) | offer roll (section 3) | the empire's decision the same turn: hire (status 0) or offer (status 4) |
| 4 | **offered** to the employer: waits, `timer` counts its age | rejected or unaffordable offer; start of the game | hire from the leaders screen (status 0); withdrawn when `timer` passes 29 (status 0xFF) |
| 0 | hired, idle | hire; arrival; unassign | assignment (status 1) |
| 1 | hired, assigned or on the way (`timer` = travel turns left) | assignment | arrival (timer 0, stays 1), unassign (0), death |
| 2 | in limbo (a leader being moved on the screen) | the move | cleared to 0 each turn start of the screen code |
| 3 | counted like 0, 1, 4 by the limits; never written (all 19 places that write the byte were read, 2026-12-24) | - | - |
| 5 | marooned hero waiting at star `assigned`; his employer is 0xFF like that of every free leader | new game (star special 8) | rescue (section 7) |
| 0xFE | dead | death (ship or colony lost) | never |

Counts used by every limit (`count_kind`): leaders of one kind whose employer is the empire and whose status is 0, 1, 3 or 4.
**At most 4 of a kind per empire** (hired + offered together) and **fewer than 8 leaders in total** for a new offer roll.

## 2. Order inside a turn

The turn driver calls, in this order (relative to each other): the AI's offer decisions and rescues followed by the AI's
assignment of idle leaders (both turn step 11, section 11), then the other turn steps, then the experience pass, the timers
and **last, once per empire, empire 0 first, the offer roll**. The order gives no advantage: each draw is an even choice among the free records (*verified* oracle, 2026-12-24, 6,000 turns, #652). The human's pending offer is shown at the end of the turn (a popup); rejecting it leaves the
leader offered (status 4), accepting pays the cost and hires.

## 3. The offer roll (empire p, once per turn)

1. **Chance** (percent, `offer_chance`, routine 0x9781D): 0 in the first four turns (stardate x 10 - 35000 < 5). Otherwise
   `score = (turns since the empire's last offer, or since the start when it never had one) + 1`, **+5** with the race
   pick at player +0x8B3, **-10** with the pick at +0x8B2; for every employed leader (status 0 or 1) of the empire with the
   famous-hero skill 0x40: + (level + 1); with 0x80: + (level + 1) x 15 / 10. Then `chance = score / (officers + colony leaders
   + 1)` (counts of section 1, at least 1; 16-bit signed arithmetic, truncating). Every leader the empire already has lowers it.
2. **Roll** (0x97A66): only when officers + colony leaders < 8 and the chance is above 0: `rnd(100) - 1 < chance` makes an
   offer. A chance of 100 or more is certain.
3. **Pick** (0x97B2D): range = `turns / 5 + 10 + number of empires`, **+10** with the pick +0x8B3, else halved with the pick
   +0x8B2, at most 67. Up to 101 draws of `rnd(range) - 1` (a draw is a record number): taken when the record is in the pool
   (status 0xFF, no employer), not record 0x41 or 0x42, and its kind still has room (fewer than 4 of that kind for the empire).
   The range starts small, so **early offers come from the low record numbers** and the pool opens up as the game goes on.
4. **Make** (0x97AD4): the empire's `+0x5A1` = the record, `+0xE6A` (last offer, stardate x 10) = now, the record's employer = the
   empire. No pick found: `+0x5A1` = -1.
   **Beaten empires roll too:** nothing asks for the empire's mark +0x24. A beaten computer empire keeps such leaders on its list, each for 30 turns; a beaten human cannot answer, the next offer overwrites +0x5A1, and the
   record keeps the employer with status 0xFF for the rest of the game, so nobody gets him any more. *Verified (oracle)* in whole games (67 saves of `turn_steps_ref.py --chain`: 22 records on the lists of beaten computer empires,
   115 lost with a beaten human) and in a save the running original wrote in the turn a human of a hot seat game was beaten (2026-12-24). The Remake skips them (`fix.leaders.no_offers_to_fallen`, #1425).
5. **Decision**: the **human** sees a popup (hire price and upkeep shown); hire = pay the cost, status 0, gift technologies;
   reject = status 4 (offered). The **AI** (control byte not 100) decides at the start of the next turn (section 6).

## 4. Hiring (`commit`, 0x9718F)

`commit(record, empire, hire)`: of the empire's other leaders of the same kind (status not dead / not in the pool) there may be
at most 4: with 4 present the **oldest offer** (largest positive timer) is released to make room, and with no offer among them
**nothing happens** (*verified* 2026-12-24 with prepared saves: the price is paid all the same and the leader is lost; the offer routine never picks a kind that
is full, so a game does not get there: marooned heroes count here and not in the offer roll, but they name no empire, see section 7). Then timer 0, employer = the empire, status 0 (hire) or 4 (offer). A hire gives the **gift technologies**
(0x99223): the three tech ids at record +0x2E..+0x30 that the empire is allowed to get; **leader record 0x2F** brings the
technology of the empire's government class instead (class = government / 2: 0 -> tech #42, 1 -> #92, 2 -> #65, 3 -> #77, other
classes nothing). A hired ship officer with an officer skill bit 0x10 or 0x20 sets the empire's `+0xE75`. The
owner marks of the stars (star +0x14) are written again when the map comes back, now with every empire's colonies (*verified*
2026-12-23 after an offer was accepted, #235). A hire on the leaders screen changes no mark by itself; the way back to the map writes them again, with or without a hire (*verified* 2026-12-25, two marks spoiled in memory, #1105). A colony leader
hired or offered makes the empire's colonies recalculate.

**Cost** = hire value (+0x32) x (level + 1) x 10 (level without the famous option), doubled for the cost-double / no-upkeep
skills, minus the famous-hero discount, at least 0 ([`economy.md`](economy.md) section "Officer upkeep"; the model ports it
again and the oracle checks it). Upkeep per turn = (cost + 99) / 100, at least 1 (0 for the two free skills and record 0x41).

**Only a game with rule numbers of its own** (a mod or own tables, in Classic as in the Remake, #2117): such a game can hold an offer without a place (saved before the limit of four was
narrowed, or from a start with many offers). Nothing is paid then and the leader is free again; the start gives no more offers than there are places. With the shipped
numbers the rules above apply unchanged, in both modes.

## 5. Experience, levels, release, death, timers

- **Experience**: +1 per turn for every record with status 0 or 1 and an employer (0x92FDA). Other gains go through the
  same routine (0x97C64, amount in BX): after a **tactical** battle the winner's officers on surviving ships get half the sum of (hull class + 1) of the ships the other side lost, at least 1
  ([`tactical-ai.md`](tactical-ai.md) 13, oracle 2026-12-18), their ships the same. An automatic battle gives neither of them anything (*verified (oracle)* 2026-12-25: 174 whole turns with
  calculated battles, not one byte of a leader's or a crew's experience changed in the battle step; 0x40148 writes none, and the leaders' routine has no other callers). A 16-bit signed add, values above 30000 become 30000.
- **Level**: below 60 -> 0, 150 -> 1, 300 -> 2, 500 -> 3, otherwise 4; 5 from 1000 with the empire's pick +0x8BD (record 66
  never). The record's flag `level_changed` (+0x38) is set and, for a colony leader at a star, that star's colonies recalculate.
  The roll routines use the level without the famous flag for pool leaders.
- **Release** (0x933F2; used when an offer expires, is replaced, or a marooned hero is turned away): the leader goes back to the
  pool: status 0xFF, employer 0xFF, assigned -1, timer 0, **experience raised to the start of its next level** (0 -> 60 -> 150
  -> 300 -> 500 -> 1000; nothing at level 5), so a leader that was hired and let go returns stronger; the ship's officer field or
  the star's leader slot of the employer is cleared (a marooned hero also clears the star's special).
- **Timers** (0x934CF): status 4 -> timer +1, released when it passes 29 (offered **30 turns** at most, counting the turn it
  appeared); status 1 with a positive timer -> -1, and a colony leader that reaches 0 recalculates its star.
- **Death** (0x941C6): when the ship carrying an officer is lost, or the colony leader's colony: status 0xFE, the ship / star slot
  A battle without tactics can save the officer of a lost ship (technology 179, [`combat.md`](combat.md) section 9).
  cleared; the employer stays. A destroyed colony names him in the turn summary; when the colony goes to another empire (invasion, mind control, a rising) nothing tells of him
  (*hypothesis*, from the code: no message is written there), so the Remake shows his employer a box (#2192). Dead leaders are never offered again, with one exception, a debt. **Unassign** (0x944A3) = back to idle (status 0).
- **Debt** (0xEDFE0, [`economy.md`](economy.md)): the step that dismisses leaders asks for the employer and for the upkeep the leader would have, not for the status. So a **dead** leader who still names the
  empire is released like the others: he is free again, with the experience of the next level. Leaders who are only offered go too. *Verified* 2026-12-26 in the running original from a prepared save (two dead leaders
  of the empire came back; one without upkeep and one without an employer stayed dead) and by the oracle in whole turns of a recorded game with every empire in debt. The Remake dismisses only those in service (`fix.leaders.only_serving`, #1423).
- **The mark of a new level** (+0x38) is set for the leaders of every empire, and only the window of a human clears it (0x949A7). Release and hire leave it: a leader who rose with a computer empire has it still when a
  human hires him, and the window opens. *Verified* 2026-12-26 for the release (running original: free with the mark; oracle: two more), the hire by the ported routine (section 10), the window by captures ([`leaders-screen.md`](leaders-screen.md)). `fix.leaders.only_serving` (#1424).
- **Events that take a ship** ([`events.md`](events.md)): kind 8 and kind 26 also kill an officer who is still on his way to that ship. *Verified (oracle)* 2026-12-26, both kinds with a timer of 3. `fix.leaders.traveller_survives` (#1426).
- **Nobody's officer** (#1386): none of these routines asks whether the leader still serves. A ship that names somebody who has left (it was captured with him on the way, then a debt
  made his empire dismiss him) sends him "idle" when it is lost: status 0 with employer 0xFF. The experience pass, the counts and the offers pass over him, so he is out of the game for
  good; the original saves, loads and plays on. *Verified* 2026-12-26 in the running original from prepared saves: a free leader with the rest of a journey to the lost ship, and one whose empire had fallen while a ship of another empire named him, both came back as nobody's; the original saved the game, loaded it and played on. The Remake keeps him among the free ones (`fix.leaders.gone_stays_gone`).
- **Assign** (0x98DAD ship, 0x98CEB colony): the previous leader of the ship / star slot goes idle, the leader's old slot is
  cleared; status 1 and `timer` = **travel turns** (the caller computes them from the fleet route table: the AI's officers got 4 turns in the live
  case, 5 is the default when no route is known and 0 applies to a colony leader sent to the capital's star while idle; section 12). A hired idle leader is not assigned by itself: the human
  assigns it; the AI does (section 6).

## 6. The AI

At the start of the turn the AI (control byte not 100), highest empire first, decides about its pending offer: it **wants** the
leader when the record has any of: wealth skill (common bits 0x100 / 0x200), research skill (0x1000 / 0x2000, only while the
empire's `+0x59D` is 0), spy attack (0x4000 / 0x8000) or spy defence (0x10000 / 0x20000), the common bits 0x01 / 0x02,
famous hero (0x40 / 0x80), command points (0x400 / 0x800), the trade treaties 0x40000 / 0x80000 (only without the
pick +0x8B2, whose empire has none), or, for a ship officer, helm (special 0x40 / 0x80) or weapons (0x4000 / 0x8000). A wanted leader is **hired** (the
cost is paid) when `cost + 50 < treasury`; otherwise the leader stays offered (status 4) and the AI never comes back to it.
Then every star whose special is 0x50 + an AI empire rescues the marooned hero there (section 7). Idle hired leaders are
assigned afterwards (section 11): an officer goes to the best unassigned ship of the empire (stronger hull, range, armour,
computer and more crew experience than the others), a colony leader to the star where the leader's skill is worth most (the
sum over the empire's colonies of the value the skill works on: industry, research, food, population, morale ...), and a
leader on a worse ship moves to a better one.

## 7. Marooned heroes and the start of a game

A star with special 8 gets a **marooned hero** (status 5, `assigned` = star) at galaxy creation ([`galaxy-generator.md`](galaxy-generator.md)).
When the star's special becomes 0x50 + an empire (a ship of that empire arrived), the empire's turn takes it (0x97F8D): with fewer
than 4 leaders of that kind it is **hired at once, for free, with its gift technologies**, then idle; with 4 or more it is
released into the pool instead. Nothing asks whether that empire is still in the game: found in the turn in which the empire falls, he serves the beaten one, idle, for the rest
of the game (*verified (oracle)* 2026-12-26 for the taking, 400 states; the order of finds and falls from [`turn-sequence.md`](turn-sequence.md); `fix.leaders.no_offers_to_fallen`, #1438). Until then he names **no** empire (employer 0xFF, from the player's leader file): *verified* 2026-12-26 in saves the original wrote: 61 new games (84 such records) and 136 saves of played games (355 records).
Saves with another number there are prepared ones. So he takes no place from the first empire, does not fall with it, and no debt reaches him.

With the start option at 0x191CB5 = 2 (the technology level of the new game: 0 pre-warp, 1 average, 2 advanced, [`advanced-start.md`](advanced-start.md)) the game offers leaders at the start (0x98489): two shuffles of the 67 records (10 and 25 random
swaps among the first 10 and the first 25 positions); empires with the pick +0x8B2 get **one** record offered (status 4) from the
first shuffle, all others **two** (the first records of the second shuffle that are still free). The ordinary start save has
none offered.

## 8. What was not found

No random departure: a leader leaves only by the 30-turn expiry of an offer, by being released as the oldest offer, by dismissal
on the screens (the same release / unassign routines), or by death with its ship or colony. No upkeep-based quitting was found.

## 9. The 54 skills (table at 0x175215)

Entry layout (18 bytes): index (+3), `mask` u32 (+4), `kind` (+8: 0 common, tested against the u32 at record +0x26; 1 officer and
2 colony, tested against the u32 at +0x2A and only for leaders of that kind), `value` s16 (+9), `divisor` (+11), `points` (+12,
the hire value adds it; skills 2 and 3 add 3 or 1 (x2 for the second) by the leader's kind), plus a text-column byte. The skill
value of an entry in level terms is `((level + 1) + divisor - 1) / divisor x value / 10` (0x94BB2). The table lists the skills in
pairs (plain / improved). **Role** is what the consumers do (section number of the page that has the formula):

| idx | word, mask | value | pts | role |
|---|---|---|---|---|
| 0 | common 0x01 | 20 | 2 | asked by the AI wish list and by the mind control rule: a leader with it at the star keeps its colonies from being taken over (0xC6052). It hunts no spies: that pass asks for 0x02 twice (*verified* oracle, 2026-12-24, #652: 0 of 6,000 turns), so the plain skill has no use of its own |
| 1 | common 0x02 | 30 | 4 | spy hunting: 3 x (level + 1) percent per turn to uncover an enemy spy ([`espionage.md`](espionage.md)) |
| 2, 3 | common 0x04, 0x08 | 20, 30 | - | commando: ground fights. Boarding and raids, and as the governor of a colony that is invaded: (level + 1) x 2 / x 3 ([`combat.md`](combat.md) 7c). **On a ship of the invading fleet two and a half times as much:** (level + 1) x 5 / x 7.5 rounded up (*verified* oracle 2026-12-24, 0xEC2FD against 0xEC2AF, five levels) |
| 4, 5 | common 0x10, 0x20 | 100, 150 | 1, 2 | diplomatic bonus: 10 x (level + 1) or 15 x (level + 1) added to the answer score of an AI that deals with the empire ([`diplomacy.md`](diplomacy.md), callee 0xE5E09) |
| 10, 11 | common 0x40, 0x80 | 600, 900 | 2, 4 | famous hero: hire discount (level + 1) x 60 / x 90 and +chance of an offer (section 3) |
| 28, 29 | common 0x100, 0x200 | 100 | 1, 2 | wealth: +10 / +15 BC gross each turn; 0x100 doubles the hire cost, 0x200 has no upkeep ([`economy.md`](economy.md)) |
| 32, 33 | common 0x400, 0x800 | 20, 30 | 2, 4 | command points: level x 2 + 2 / (level + 1) x 3 ([`economy.md`](economy.md)) |
| 36, 37 | common 0x1000, 0x2000 | 50, 75 | 2, 4 | research: (level + 1) x 5 / x 7.5 research points per turn ([`economy.md`](economy.md)) |
| 44, 45 | common 0x4000, 0x8000 | 20, 30 | 3, 6 | spy attack: (level + 1) x 2 / x 3 ([`espionage.md`](espionage.md)) |
| 48, 49 | common 0x10000, 0x20000 | 20, 30 | 2, 4 | spy defence: level x 2 / x 3 ([`espionage.md`](espionage.md)), so nothing at level 0; the screen prints (level + 1) x 2 / x 3 |
| 50, 51 | common 0x40000, 0x80000 | 100, 150 | 2, 4 | trade treaties: + (level + 1) x 10 / x 15 percent of the treaty's base value for its target, the best leader of the empire counts (0x101BA4; the port's treaty step) |
| 6, 7 | officer 0x01, 0x02 | 20, 30 | 3, 6 | engineering: combat bonus ((level + 1) x 2 / x 3) |
| 14, 15 | officer 0x04, 0x08 | 50, 75 | 3, 6 | fighters of the side: attack and defence + (level + 1) x 5 / x 7.5, the best officer counts (0x35EAE) |
| 18, 19 | officer 0x10, 0x20 | 50, 75 | 2, 4 | galactic lore: combat bonus; hiring one sets the empire's `+0xE75` |
| 20, 21 | officer 0x40, 0x80 | 50, 75 | 4, 8 | helm: combat bonus (level + 1) x 5 / x 7.5 |
| 30, 31 | officer 0x100, 0x200 | 10, 15 (div 2) | 1, 2 | navigation: a fleet with the officer moves faster: level / 4 + 1 (0x100) or level / 3 + 1 (0x200) extra speed points (0xFF799; *verified* oracle 2026-12-24, #652); the screen prints another number, (level + 2) / 2 x 1 / x 1.5 |
| 34, 35 | officer 0x400, 0x800 | 50, 75 | 3, 6 | ordnance: combat bonus |
| 40, 41 | officer 0x1000, 0x2000 | 20, 30 | 1, 2 | security: ground combat defence (level + 1) x 2 / x 3 ([`combat.md`](combat.md) 7c) |
| 52, 53 | officer 0x4000, 0x8000 | 50, 75 | 3, 6 | weapons: combat bonus |
| 8, 9 | colony 0x01, 0x02 | 100, 150 | 2, 4 | pollution: -10 % / -15 % per (level + 1) of the colony's pollution ([`economy.md`](economy.md)) |
| 12, 13 | colony 0x04, 0x08 | 100, 150 | 3, 6 | food production +(level + 1) x 2 / x 3 per farmer group |
| 16, 17 | colony 0x10, 0x20 | 100, 150 | 3, 6 | trade / tax income: +(level + 1) x 10 % / x 15 % of the colony's tax base |
| 22, 23 | colony 0x40, 0x80 | 10, 15 | 1, 2 | ship crew training: the best value per empire (0x14915) raises the crew experience of the empire's ships each turn by the skill value (step 27, at most 500 in all, [`turn-sequence.md`](turn-sequence.md) 8, *verified* on turn pairs). It counts from every colony leader whose record names the empire with status 0 or above and timer 0: not one on his way, but also one without a post and one whose offer (status 4) has run down to 0 |
| 24, 25 | colony 0x100, 0x200 | 100, 150 | 3, 6 | industry: +(level + 1) x 2 / x 3 per worker group |
| 26, 27 | colony 0x400, 0x800 | 100, 150 | 2, 4 | population growth: +(level + 1) x 10 % / x 15 % |
| 38, 39 | colony 0x1000, 0x2000 | 100, 150 | 3, 6 | research: +(level + 1) x 2 / x 3 per scientist group |
| 42, 43 | colony 0x4000, 0x8000 | 50, 75 | 4, 8 | morale in steps of 5 %: level + 1 / (level x 3 + 4) / 2 per colony; for the improved skill the screen prints (level + 1) x 7.5 % |
| 46, 47 | colony 0x10000, 0x20000 | 20, 30 | 2, 4 | **none**: the skill is shown and does nothing (*verified* oracle 2026-12-24: whole turns of three empires with such a leader at work equal those with a leader without any skill in every byte; two other skills as control do differ). Only the computer's choice of a star for an idle leader looks at it (section 11) |

(Where a row says "+(level + 1) x N" for colony skills the formula is the one of [`economy.md`](economy.md); the table's value
column is the number the routines divide by 10.) Entries with the same mask in several words are different skills: the mask is
tested against the common word for kind 0 and the special word for kinds 1 and 2.

**Travelling leaders (#652, *verified* oracle 2026-12-24):** a leader on the way (+0x37 > 0) is not loaded into a battle (0x4954A). When their ship is captured
nobody touches them: the ship keeps the leader and changes its owner, and after the travel the new owner has the skills, while employer and upkeep stay.
**Speed:** +0x6C (speed) and +0x6B (no nebula stop) are written with the order only; a navigation officer who joins, leaves or rises under way changes nothing
until the next order. **Discovery:** the window of the offer comes before the discovery of a star (0xFE63E); an accepted or put-off offer that fills the fourth place sends
the marooned hero into the pool (0x97F8D).

## 10. Verification

| What | How | Result |
|---|---|---|
| 26 checks of leader routines: counts 0x9776C / 0x977AF / 0x9773F, level 0x94951, offer chance 0x9781D, candidate 0x97C2D, pick 0x97B2D, make 0x97AD4, roll 0x97A66, experience 0x97C64 / 0x92FDA / 0x979A0, release 0x933F2, timers 0x934CF, unassign 0x944A3, die 0x941C6, limbo 0x94376, commit 0x9718F, gift 0x99223, assign 0x98CEB / 0x98DAD, cost 0x97A2D, famous bonus 0x9488F, rescue 0x97F8D, AI decision 0xD7442..0xD762E, new game 0x98489 | `check_leaders.py`: random worlds (eight player records, 67 leader records, 12 ships, 12 stars, stardate, generator state; records linked to ships / stars), whole tables, registers, effect lists and random state compared | 0 mismatches over 3 seeds x 4,000 cases; negative control (`--control`, 6 rule values changed) fails; single mutations of the lifetime, the limits, the level starts, the reserved records, the government gift and the famous values all caught |
| One live turn, AI hire / rescue / timers / experience | `live2` (start save at turn 40 with edited leader records: AI offers pending for three AIs, one hero marooned at a star claimed by an AI, a human officer at 59 experience, offers at 29 and 3 turns, a colony leader arriving, a colony leader at 149): the model's 5 + 8 recorded draws match; leader table equal to the model except (a) the two leaders hired by the AIs (an AI hire and the rescued hero) were assigned at once to a ship (status 1, travel 4: the AI assignment step, not modelled), (b) `level_changed` (+0x38) is cleared again after the end-of-turn "gains a level" notice. Expired offer: withdrawn, experience raised to 150 (level 1 -> next start); the human's hire cost (60) shown in the popup equals `officer_cost`; unaffordable / unwanted offers stayed status 4 | verified 2026-12-15 |
| One live turn, pool refresh | `live1` (start save with the stardate raised to turn 100): the model's 10 draws (5 certain rolls, 5 picks) equal the original's recorded generator calls (ranges 45, 35, 35, 35, 35) and the leader table equals the model except the human's rejected offer (status 4) | verified 2026-12-15 |

## 10. C++ port (issue #129)

The leader rules are ported to C++ (`sim`, pure integer, in the original's arithmetic and order) with the amounts in
`data/rules/classic-1.31/leaders.rules` ([`../tools/rule-tables.md`](../tools/rule-tables.md)); which skill bit does what, the record
layouts and the special record ids stay in the code. A leader is `leader record N` (0..66).

| File | Content |
|---|---|
| `sim/leader_rules.hpp`, `src/leader_rules.cpp` | `LeaderRules::from_rule_file`: typed, validated rule values (levels, limits, offer roll, hire cost, AI margin, new-game shuffles) |
| `sim/leaders.hpp`, `src/leaders.cpp` | `LeaderState` (player, leader, ship and star tables as bytes, stardate, generator) and `Leaders`: levels, offer chance / pick / make / roll, experience, release, timers, unassign, die, limbo, gift techs, commit (hire / offer), assign to colony / ship, famous bonus, hire cost, AI wants / offers / rescue, initial offers, `turn()` |

What leaves the leader code is `LeaderState::effects` (recalculate a star or an empire, gain a tech); the tech availability test is a
hook (`tech_gate`, the research port's `may_get`). In the turn loop `LeaderState::on_effect` runs each effect at the place where the
original calls its routine (0xE2AB1 the empire's colonies at one star, 0xE2D72 all its colonies, 0xE4204 the technology gain with the
design update), so a second gift, the next assignment and the following steps see the new values (*verified*: step 11 of the step
comparison, #192).

**Tests.** `tests/sim/leaders_test.cpp` replays generated cases (`leaders_cases.inc`, written by
`original/tools/leaders_unit_cases.py` from the model: 40 invented worlds, about 2,350 operations covering every function above, with the
result, generator state, all changed table bytes and effects) and has a negative control (changed rule values make the cases fail).
Data-gated: see section 4 of [`council.md`](council.md) "C++ port" (one case file and one test for all four ports).

## 11. AI assignment of idle leaders (turn step 11, issue #211)

The routine of turn step 11 (`ai_leader_turn`, 0xD7439) ends, after the offer decisions and the rescues, with one pass per
computer empire (empires from the highest down, the human skipped) over the leader records from 66 down to 0
(`ai_leader_assign`, 0xD73D4). For every leader the empire employs (+0x3A):

| Status, kind | What happens |
|---|---|
| idle (0), officer (kind 0) | **best ship** (0xD6FDA): over the ship slots from the highest down, every ship of the empire with mode 0..2 (signed byte), kind 0 and no officer (+0x74 = -1); the first one found is kept unless a later one is at least as large in each of the four bytes +0x10 (hull), +0x12, +0x16, +0x15 (unsigned; the labels read them as range, armour and computer) and has a larger word +0x72 (signed; crew experience). The officer is sent there (`leader_send_to_ship`). |
| idle (0), colony leader (kind not 0) | **best star** (0xD7171): a sum per star over the empire's active colonies (+6 = 0, slots from the highest down) at stars where the empire has no colony leader yet (star +0x42 + empire = -1), by the leader's skill word +0x2A: pollution skill (0x3) adds the colony's word +0x8 when the AI colony table's byte +4 is set; food (0xC) adds the food word +0xE7 when +0xDD is set; trade (0x30) the population +0xA; industry (0x300) the industry word +0xE9; research (0x3000) the research word +0xEB; morale (0xC000) the population again unless the government (+0x89F) / 2 is 3; growth (0xC00) the room `AI target population (colony table byte +1) - population` when positive; 0x30000 the two AI star counters (star table bytes `2 + 6 x empire` and `3 + 6 x empire`). The highest sum wins (ties: the higher star); a sum of 0 sends nobody (`leader_send_to_colony`). |
| assigned (1), officer | **better ship** (0xD7078): the same scan as for an idle officer, but only ships at the officer's ship's position (0x97287: same x and y) and starting from the officer's own ship; when another ship wins, the officer moves there. |

Travel turns (without the route table of the leaders screen, which is not set during the turn): to a ship (0x98E4B) 0 when the
leader's place word +0x35 (500.. and 1000.. codes reduced first, then read as a ship number) is a ship at the new ship's position,
otherwise 5; to a colony (0x98F42) 0 when the star is the capital's star (player +0x29 -> planet -> star) and the leader is idle,
otherwise 5. The assignment itself is the ported `assign_ship` / `assign_colony` (0x98DAD / 0x98CEB). No draws.

Verified (2026-12-17, 1.31 EN, AI lockstep of the no-contact series, `original/tools/ai_lockstep.py`): with the pass the
officer an AI hires in the turn that ends with the save `oN-t48` is on the same ship with the same travel turns as in the
original (ship and leader records equal; before, the leader stayed idle). C++: `Leaders::ai_assign` (`src/leaders_ai.cpp`),
called by the turn loop in step 11 with the AI data pass's tables of step 5; unit test in `tests/sim/leaders_test.cpp`.

## 12. The player's orders (issue #247)

What the clicks of [`leaders-screen.md`](leaders-screen.md) "Actions" do to the records. *Verified* 2026-12-19 in the running original
unless marked.

| Order | Records |
|---|---|
| hire | treasury - cost; status 0, timer 0 (`commit`, section 4) |
| pool | the ship's officer word (+0x74) or the star's slot (+0x42 + empire) = none, place -1, status **2**; leaving the screen turns every 2 into 0 |
| dismiss | release (section 5): status and employer 0xFF, post cleared; an offered leader is sent away the same way |
| assign | `assign` (section 5) with the travel turns below; the former holder of the post: status 0, place -1 |
| answer to an offer after a turn | hired as above, or status 4 with timer 0; player +0x5A1 = 0xFF |

**Travel turns** (to a ship 0x98E4B, to a colony 0x98F42) follow from the state **when the screen was opened**: a leader that was idle or
on offer then needs **0** turns to the capital's star (or a ship there), **5** anywhere else; a leader that had a post then needs the turns that
were left to go back there, 5 to any other place. So moving a leader away and back within one visit costs nothing.

Without a home world the capital's star is "none", which is also what a ship between two stars is at: by the code such a ship counts as the
capital's and a new officer needs 0 turns (static; not watched in the running original). Classic keeps that, the Remake asks for 5 turns (#2665).

**Port:** `sim::run_leader_steps`, `sim::answer_leader_offer` (`sim/leader_orders.*`), commands `LeaderOrders` and `AnswerLeaderOffer`.
