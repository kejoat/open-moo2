# What the original tells the player after a turn (issue #225)

Status 2026-12-18, 1.31 English. Scope: random events, invader waves, pops lost or arrived, risings, officers lost with a
ship. Method: static reading of the routines (Ghidra) plus headless captures of the running original (section 6). *Verified*
= seen in the running original (date, conditions); everything else is *static* (read from the code, not yet seen) or
*hypothesis*. Texts are never copied here: they are named by archive and number, and described in own words. Routine
addresses are of the 1.31 EXE (own labels in [`labels.csv`](labels.csv)).

## 1. Three mechanisms and their order

After the turn routine the galaxy map's refresh runs a **probe** per human empire (0xFE63E; the part
`update_reports_done` ports is its "nothing to show" end, [`turn-sequence.md`](turn-sequence.md) section 8). It runs once
per empire and turn (bit mask `reports_done`, save 0x31FC8) and tries these prompts in a fixed order; the first one that
shows something ends the probe pass (the map refreshes and the probe runs again until none is left):

| # | Check (routine) | What it shows | Status |
|---|---|---|---|
| 1 | invader wave (0xFE552) | a popup about the wave launched this turn (section 3) | static |
| 2 | event announcements (0xFE514 / 0x2027E, once per turn: bit mask 0x1A350E) | the GNN screens of section 2 for every slot in state 4, 5 or 6 | verified (kinds 6, 9) |
| 3 | first research choice (0xFD911) | the research box ([`research-screen.md`](research-screen.md)) | in the remake |
| 4 | pending research (0xFE2E8) | same box | in the remake |
| 5 | pending report kind of the empire (+0x155 = 3, 0xFE31F) | a screen of the diplomacy part | static |
| 6 | leader offer (0xFE251) | the hire popup ([`leaders.md`](leaders.md)) | in the remake |
| 7 | colonise questions (0xFDB01) | [`colonise-question.md`](colonise-question.md) | in the remake |
| 8 | arrival report (0xFD95A) | the star popup of an arrival | in the remake |
| 9 | leader marks (0x949A7) | a leader that lost its ship or got a new post: a notice for the officer | static, not examined |
| 10 | spy report queue (0xFE359) | the spy results of [`espionage.md`](espionage.md) (50 x 19 byte records at save 0x31C12) | static |
| 11 | diplomacy messages (0xFE408) | the audience of an AI that wants to talk | static |
| 12 | **turn summary** (0xFE0EA) | the message list of section 4 when a record qualifies | static |
| 13 | empty build queues (0xFDF93), finished outposts (0xFE02C) | the colony screen | static |

The order inside the announcements and inside the message list is the order of creation (slot number, queue order), see below.
Both mechanisms are filled **during** the turn routine; the screens run after it, so they can draw from the generator
(section 2, draws) and the saved state of a game written at the map already holds their effects on the slot table.

## 2. Random events: the GNN screens

Slots with state 4 (running, announce again), 5 (finished) or 6 (new) of the 36 event slots ([`events.md`](events.md)) are
announced in slot order 0 .. 35, each by two pages (*verified* 2026-12-18, kinds 6, 9 and 12 together in one turn: the
order was 6, 9, 12):

1. **Intro page:** a studio picture (`EVENTS.LBX` entry 1, an animation of the anchor) and one line of text, the line is
   entry `rnd(4) - 1` of the text archive `EVENTMS?` for the first announcement of the turn (entries 0 .. 3) and
   `4 + rnd(4) - 1` for the later ones (entries 4 .. 7). A click goes on.
2. **Story page:** the same studio with the story's picture on the monitor (`EVENTS.LBX` entry `kind + 2`, 36 pictures)
   and the story text at the bottom, centred. A click goes on (to the next intro page or back to the map).

Text archive: entry = `4 x (kind + 2) + variant` (152 entries, a placeholder text for variants that do not exist);
the archive letter follows the language of the data (E, F, G, I, S, P). With the option byte at settings +9 (0x191BE5) not
equal to 1 the story is shown in a plain text box instead (hypothesis: that switch is the news animation switch).

Placeholders in the stories (codes 0x80 .. 0x92, [`formats/lbx-text.md`](formats/lbx-text.md)). The story builder hands the
placeholder decoder these values (*static*, read from both routines 2026-12-18; the checks against the running original are in
section 6): each code reads one of them:

| Code | Value | Source in the builder |
|---|---|---|
| 0x80 | colony name (planet name with its number in the system) | colony slot `colony` |
| 0x81 / 0x82 | number 1 / number 2 (signed 16 bit) | `n1` / `n2` |
| 0x83 / 0x84 | plural ending of `n1` / `n2`: appended when the number is above 1 or zero, English data only | `n1` / `n2` |
| 0x85 | race word of the subject | `subject` |
| 0x86 | name of a research field (the first 83 names of the technology list) | `field` |
| 0x87 | name of the research field numbered by `n1` | `n1` |
| 0x88 | emperor name of an empire | `leader_empire` |
| 0x89 | name of a leader record | `leader_record` |
| 0x8A | race word of the second empire | `second` |
| 0x8B | star name | `star` |
| 0x8C | richness class word numbered by `n1` (0 .. 4) | `n1` |
| 0x8D / 0x8E | names of two technologies (applications; list index 83 + number) | `tech1` / `tech2` |
| 0x8F + 0x90 | " the " and the race word of the subject; for the human "" and "your" | `subject` |
| 0x91 + 0x92 | the same for the second empire | `second` |

At the start of the text the word after the code gets a capital letter ("Your"). Values the kind does not set hold stale
register contents in the original; the stories never use them. The remake shows a story only when every code it contains has a
value, otherwise it logs a warning and leaves the story out.

Per kind (state s of the slot; "a", "b", "timer", "target" are the slot fields, signed 16 bit, the subject byte is signed;
`planet(t)` means the planet record numbered by the target; *static* unless noted; the number 1 / 2 are the placeholders'
numbers):

| Kind | Entries (variant: when) | Values handed to the stories |
|---|---|---|
| 0 tech gift | 8 (one technology), 9 (a != 0: two) | tech1 = target, tech2 = a |
| 1 climate change | 12 | colony = colony of `planet(target)` |
| 2 comet | 16 (s 6), 17 (s 4 and a != 0: percent destroyed), 18 (s 5 and a < 1: destroyed), 19 (s 5, a >= 1: struck) | colony = target, n1 = timer (years), n2 = (b - a) x 100 / b (an unguarded division) |
| 2 comet (3: struck) | 90, 80 | the subject's race word and the colony: equal |
| 3 virus | 20 | field = a, n1 = target (research points lost) |
| 4, 5 | 24, 28 | second = target |
| 6 treasury gift | 32 (*verified* 2026-12-18) | n1 = target (amount) |
| 7 earthquake | 36 (a >= 1: a million colonists, b buildings), 37 (a < 1: buildings only) | colony = target, n2 = b, n1 = a (variant 37: n1 = b) |
| 8 ship explosion | 40, 41 (a != -1: an officer died) | leader_record = a (variant 41) |
| 9 hyperspace flux | 46 (s 5: ended), 47 (s 6: new; *verified* 2026-12-18) | none |
| 10 industrial accident | 48 | star = star of `planet(target)` |
| 11 mineral depletion | 52 | star = star of `planet(target)`, n1 = richness of that planet (the new value) |
| 12 mineral deposit | 56 | the same |
| 13 mutiny | (60; never created) | none |
| 14 pirates | 64 (s 6), 66 (s 5); s 4 shows nothing | star = target (a star number) |
| 15 pirate raid | 68 | star = target, n1 = a (amount) |
| 16 plague | 72 (s 6), 73 (s 4), 74 (s 5) | colony = target, n1 = a |
| 17 population boom | 76 (s 6), 78 (s 5); s 4 shows nothing | colony = target |
| 18 research breakthrough | 80 | field = target |
| 19 .. 23 monsters (amoeba, crystal, dragon, eel, hydra) | base + 0 (s 6: the target is cleared), + 1 (s 5 and a != -1), + 2 (s 5 and a = -1), + 3 (s 4 and target != -1: it attacked the star; the target is cleared except for kind 19) | star = star of `planet(target)` (variant 3 only) |
| 24 supernova | 104 (s 6), 105 (s 4), 106 (s 5, a < 1: averted), 107 (s 5: it happened) | star = target, n1 = timer (years), n2 = a (research still needed) |
| 25 space anomaly | 110 (s 5), 111 (s 6) | star = target |
| 26 warp beast, 27 warp funnel | 114 / 118 (s 5), 115 / 119 (s 6) | none |
| 28 wormhole | 120 | n1 = target, star = a |
| 29 empire destroyed | 124 + `rnd(4) - 1` | none (the subject) |
| 30 domination tally | 128 + min(a, 3) | n1 = target |
| 31 ranking roll | 132 + a, followed by a ranking list of the empires (up to six lines: production, population, a stat word, fleet strength) | n1 = 0 |
| 32 Orion visited | 136 + `rnd(4) - 1` | leader_empire = subject |
| 33 final victory over the invaders of the end game | 140 + `rnd(4) - 1` | none |
| 34 surrender | 144 + `rnd(4) - 1` | second = target |
| 35 rebel assimilation | 148 + `rnd(4) - 1` (the archive holds placeholders) | leader_empire = target |

The other kinds with a story (the slot's `state` decides) show nothing in the states not listed. The subject of every story is the
slot's own subject byte; no kind replaces it (the monsters' "destroyed by" and the comet's "struck" texts name the subject, *verified* 2026-12-18 with subject 3).

**Draws** (static): the builder draws `rnd(4)` for the kinds with a random variant (29, 32 .. 35) **before** the intro
line's `rnd(4)`; every announcement draws the intro line's `rnd(4)`. They happen after the turn routine and are visible in
the recordings as "after step 51" ([`turn-sequence.md`](turn-sequence.md) section 3).
**Side effects:** the builder edits the slots (monster kinds above) and, at the end of the announcements, a routine
(0x201F9) clears the slot table every 20 stardates when no slot is free.
**Sound:** the news music (`STREAM.LBX`, three tracks, one at random) starts when the screens open (hypothesis).

## 3. Invader wave (0xFE552, static)

The turn after a wave was deployed (stardate - 1 equals the stardate of the last deployment, [`rule-tables.md`](rule-tables.md))
and once per empire: the probe finds the invader ship in flight (owner 8, mode 1) with the most trip turns left and its
destination star. If the star has a colony of the empire (colonised mask) and `rnd(10) >= 5` it shows a popup that names the
star ("the wave heads for you"), otherwise a general warning popup (two routines, 0x14AAC and 0xC65E3). The `rnd(10)` is a
draw of the original at that point.

## 4. The message queue and the turn summary

**Queue:** 100 records of 18 bytes split between the human and AI empires (capacity 100 / empire count each, save 0x3211E,
[`formats/save.md`](formats/save.md)), add routine 0xEF629 (one empire) / 0xEF6BE (all empires). Record: byte 0 kind,
byte 1 priority (a full queue replaces the lowest priority), then kind specific bytes (+2 .. +7). The text of a record is
built by 0xEEC98 from the **R strings** (`RSTRING?`, packed block): the message formats are R strings 70 .. 149 in a fixed order
(own names: `rmsg_N`, N = the R string number). The turn summary screen (screen 0x28, `TURNSUM.LBX`: background, two button
pictures, a 3 entry sheet) lists the records of the empire. The same list is a page of the information screen
([`info-screen.md`](info-screen.md) "Turn summary"), where it can be read at any time; there a click on a record of kind 0 opens the colony.
**When it opens by itself** (0xFE0EA, static): when a record qualifies: kinds 4, 5 and 7 always; kind 0 with subtype 4 (shortage)
and 9 (rising) always, subtypes 0 .. 3 and 5 only while the switch at settings +0xC (0x191BE8) is 0, subtypes 6 .. 8 never;
kind 9 when the first word is not -1 and the victim byte is set; kind 17 when the empire byte differs from the viewer and the
switch is 0. Otherwise the list is only reachable with the INFO button of the map.

| Kind (+3 subtype) | R string | Meaning (own words) | Producer in the turn | Fields |
|---|---|---|---|---|
| 0 / 0 | 81 | building scrapped for money | colony step (22) | +4 building, +6 BC |
| 0 / 1 | 82 (+ 83 .. 89 for ship, refit, spy, android, freighters; 90, 91 next in queue) | production finished | colony step | +4 item |
| 0 / 2, 3 | 92, 93 | the last conquered pops of a race annihilated / assimilated | colony step | +4 race, +5 |
| 0 / 4 | 94 .. 96 | starvation: food and / or industry short | colony step | +4 food, +5 industry |
| **0 / 5** | **97, 98, 99, 100, 101** | **settlers arrived** (singular / plural), **all killed by a blockade**, **killed by the population limit** (singular / plural) | pop transports (step 33, 0xFF212) | +2 colony, +4 arrived, +5 killed by limit, +6 blockade (bit of the star's mask) |
| 0 / 6, 7, 8 | 102, 103, 104 | plague, boom, comet continue | event messages (step 48, 0xEF827) | +2 colony |
| **0 / 9** | **105 .. 110** | **rising**: own rebels liberated the colony (losses in the fight) or died; a foreign rebel force liberated one of your colonies; you suppressed rebels | ground pass (step 38, 0xED260), once for the colony's owner and once for the rebel empire | +4 rebel empire, +5 rebels, +6 their losses |
| 0 / 10, 11 | 111, 112 | an android build blocked / replaced a pop | colony step | |
| 1, 2 | 71, 72 | two empires allied / at war | diplomacy | +2, +4 empires |
| 4 | 73 | treasury low: amount and income | player economy (step 31) | +2, +4 |
| 5 | 74 | ship lost out of supply range | supply recall (29) | ship, star, leader trailer |
| 6 | 75, 76 | ship scrapped | | |
| 7 | 79 (80) | colony or outpost lost, cause word (R 146 .. 149), "killed" trailer | colony destruction (0xDCDAC) | +2 planet, +4 cause, +6 leader |
| **9** | **114 .. 116, 143 .. 145** | **ship lost in flight** (warp beast of the event kind 26): the beast lurks (no ship), ate your ship (names the star), or ate a ship of a race; the **officer trailer**: killed, escaped to the pool, escaped to another ship of the group | ship loss routine 0x100618 (event kind 26) | +2 ship (0xFFFF none), +4 star, +5 leader record, +6 fate 0 / 1 / 2, +7 the victim's own message |
| 3 | - | prints nothing | - | - |
| 8, 10 .. 22 | 113, 117 .. 142 | hyperspace flux, spies, mines, retreat losses, treaty changes, monsters, artifacts, dismissed leader, other | other steps (not examined) | [`info-screen.md`](info-screen.md) "Turn summary" |

Order inside the turn: records are appended when their step runs (step 22 colony step before 33 before 38 before 48), so the list
shows the colony step's records first. The same message goes to every empire queue (the all-empires add), the victim's own
variant has the flag byte +7 set.

Pop losses by blockade, rebels and ship losses are the cases of this issue; the "lost transports" of the issue title are the settlers
killed in transit (kind 0 / 5).

## 5. What the remake shows

| Case | Original | Remake (after #225) |
|---|---|---|
| research box, colonise question, arrival report, leader offer | probe chain 3 .. 8 | shown (the order 3, 7, 8 is kept; 6 is not run after a turn) |
| event announcements | GNN screens, 2 pages per event, draws `rnd(4)` | **the story of every announced slot as a notice box** over the map, slot order, text entry and draws as in section 2 (`sim::collect_news`, `app/turn_reports.cpp`); no studio, no intro page (its line is chosen and drawn, not shown), no picture, no music; placeholders filled: colony, star, two numbers with plural endings, race of the subject and the second empire with "the" / "your"; the other codes (research field, leaders, technologies, richness) are dropped |
| invader wave popup | yes | not shown (the popup's text is not decoded); the `rnd(10)` draw is not made |
| settlers arrived / killed / blockaded | message record 0 / 5 | record made by step 33 (effect `message`), shown as a box |
| rising | message record 0 / 9 (two records) | the record for both empires with the original's text choice, shown as a box |
| ship (and officer) lost to the warp beast | message record 9 | record for every empire (victim flag), the victim's box names the star and the officer's fate |
| turn summary screen | list of the records | no window after the turn: one box per message that opens the summary (section 4); the list is a page of the information screen (#237) and knows every kind; the remake's turn does not produce records of the other kinds yet |

The records are an effect `message` of the turn (`empire, kind, priority, bytes 2..7`), not part of the saved game: the original's
queue lives in the save, the remake keeps the records of the last turn for the information screen and does not save them.

## 6. Captures of the original (2026-12-18, 1.31 EN, headless instance 78)

Method: copy of a start-of-game save with event slots written into the slot table (state 1, kind 6 with an amount; kinds 6, 9 and 12
together), TURN, snapshots after each click (the first click after a screen change is sometimes lost).
Results: the intro page appears first with a line of the archive; a click shows the story with the picture of the event on
the monitor; with three events the second intro page uses the "elsewhere" lines (entries 4 .. 7); the order is the slot order;
a last click returns to the galaxy map with the date advanced. The kind 6 story names the amount and "your" for the human
(placeholder pair 0x8F, 0x90); kind 9 shows variant 3 (new) with the monitor picture of entry 11.

### The turn summary screen (verified 2026-12-18)

Provoked by a save whose treasury is negative (-50 BC): the turn scraps two buildings of the home colony and the summary opens by
itself. Layout (640x480 capture): the window is the 380 x 350 picture `TURNSUM.LBX` entry 0 at (85, 50) with the title in the top bar;
the rows are green text with a diamond bullet at x = 118, the text of a row wraps after about 313 pixels, lines 17 pixels apart and
4 more pixels between two rows (first row at y = 103); a scroll arrow (entries 1 and 2, 11 x 15, two frames each) at the right
edge of the window top and bottom, and a CLOSE button (entry 3, 65 x 19) centred at the bottom. The first record of the list was the
building listed first by the colony step; a second record of the same kind followed. The remake does not draw this screen yet
(open: #225 follow-up); the boxes of section 5 carry the same texts.

### Story placeholders checked against the running original (verified 2026-12-18)

Method: copies of a start-of-game save with one to six event slots written into the slot table (state 6, subject an AI empire,
targets chosen from the save: the human's colony 2 on its home planet 88, stars, a leader record), TURN, a snapshot after each
click of the news pages; the same copy run in the remake (`--input-script`), compared word for word. The turn's own event step
rewrites some slots before the news is built (it set the earthquake's numbers, the virus loss, the plague's state and the
supernova's outcome), so the numbers shown are the step's, equal in both programs.

| Kind (variant shown) | Codes | Result |
|---|---|---|
| 0 tech gift (0) | 8D | the technology named by application 10 is the name at list index 83 + 10: equal |
| 2 comet (3: struck) | 90, 80 | the subject's race word and the colony: equal |
| 3 virus | 86, 81 | field = a (name at list index a), the loss number as the step left it: equal |
| 7 earthquake (0) | 80, 81, 82 | colony printed with its first-place word ("... Prime", not "I"); numbers equal |
| 8 ship explosion (1) | 85, 89 | the officer named by leader record a: equal |
| 11 mineral depletion | 8B, 8C | star of the planet, the richness word of the new class: equal |
| 15 pirate raid | 8B, 81, 8F | star = target (a star number), amount = a: equal |
| 16 plague (2, after the step) | 80, 8F | equal |
| 18 research breakthrough | 90, 86 | field name, race of the subject: equal |
| 20 monster (1: destroyed) | 8F, 90 | the subject's empire (the slot subject, 3), not a: equal |
| 24 supernova (2, after the step) | 8B | star = target (a star number): equal |
| 28 wormhole | 81, 8F, 8B | number = target, star = a (not "a = ship count"): equal |

The story text puts the word " the " (with its leading space) behind the story's own space, so the picture shows two spaces
("for  the ..."): the original does not trim it. A kind that the original does not announce after the step (the injected comet
and monster slots in state 4 or 5, the supernova and others when the step ended them) is not announced by the remake either:
same stories, same order, in all five saves compared. An injected pirate slot (kind 14, state 6, a star as target) makes the original's program end during the turn (no
game creates such a slot this way; not investigated); the remake shows the story of the ended pirates there.


## 7. A human defender: the attack popup and the combat report (#226)

Static (decompiled routines of the per-battle caller, the popup, the report builder) and *verified* in the running original
2026-12-18 (edited save with hostile computer fleets at human stars, Tactical Combat off, both target dialogs closed).

- **Popup** (warning box, `WARNING.LBX` 0, the red-lit picture, any click closes): shown **before** the fight whenever the human is
  the *defender* of a battle that really happens (single player; the battle's early-out "no ships and no colony" comes first), for
  every kind of fight and whether or not the human has ships there. One line from E strings: attacker side (a player: "%s fleet" with
  the race, E 0x3A; sides 8..14 E 0x1FF, 0x202, 0x9F..0xA3, other 0xA4), defender (a player: E 0x46 with the race; otherwise E 0xA5),
  and the place: with a colony the format E 0x30 (planet name), without E 0x31 (star name). The sim hook is `TurnHooks::battle_attacked`
  (`BattleEnv::attacked`, called from `BattleSearch::dispatch`).
- **Report** (notice box frame with CLOSE): after an **auto-resolve** battle with a human on either side (never after a tactical one,
  which has its own screens): title = KENTEXT1 message 18 + place, two side names (races), column headings (messages 19 / 20),
  one row per hull class 0..5 with records on either side (plural class name = tech name 551 + class; counts at start and killed,
  a dash for 0), a row for a base record (hull class above 5, singular name 542 + class, defender columns), a row per colony
  defence present at the start (bits 1, 2, 8, 4 in that order = buildings 26, 27, 47, 42, name 295 + id; killed = bit gone at the
  end), then two blank lines and the result (messages 21 attacker, 22 defender, 23 nobody won). The layout is the original's text
  codes (x 35 / 255 for the names, 0 and +25 / 227 and +21 for the headings, 18 / 80 / name 120 / 250 / 312 for the rows, line pitch 15).
  Pixel positions of every text equal the captured box (title, names, headings, two rows, result); frame pattern colours and the CLOSE
  button were compared by eye only. The sim hook is `TurnHooks::battle_summary` (`CombatSummary`, filled in `Combat::strategic_combat`
  where the end message is made; `BattleEnv::auto_battle_done`).
- **Not shown** (logged as a warning, nothing guessed): a report whose side is a non-player (the original prints literals of its
  program, not in the player's data) and both notices at the extra star (its name is such a literal too).
- Order at the human's end: target dialogs -> popup -> (fight) -> report -> the other reports of the turn. The box 0x3FDAA is what
  shows the report; it has no further visible output (*hypothesis*: the same routine only clears the screen after it).
