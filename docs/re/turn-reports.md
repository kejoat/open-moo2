# What the original tells the player after a turn (issue #225)

Status 2026-12-18, 1.31 English. Scope: random events, invader waves, pops lost or arrived, risings, officers lost with a
ship. Method: static reading of the routines (Ghidra) plus headless captures of the running original (section 6). *Verified*
= seen in the running original (date, conditions); everything else is *static* (read from the code, not yet seen) or
*hypothesis*. Texts are never copied here: they are named by archive and number, and described in own words. Routine
addresses are of the 1.31 EXE (own labels in [`labels.csv`](labels.csv)).

## 1. Three mechanisms and their order

After the turn routine the galaxy map's refresh runs a **probe** per human empire (0xFE63E; the part
`update_reports_done` ports is its "nothing to show" end, [`turn-sequence.md`](turn-sequence.md) section 8). It runs until the empire's
bit in the mask `reports_done` (save 0x31FC8) is set, and tries these checks in a fixed order. The first one that shows something
ends the pass; the map refreshes and the probe starts again from the top. When no check has anything, the bit is set. The order of
checks 4, 8 (with a find), 11 (two empires) and 13 was recorded in the running original in one turn (*verified* 2026-12-19, 1.31
English, crafted save); the whole order is *verified (oracle)* 2026-12-24 (#920: the probe asks the 14 checks in this order and stops at the first that has something; only when
all 14 have nothing the bit is set).

| # | Check (routine) | What it shows | Original | Remake |
|---|---|---|---|---|
| 1 | invader wave (0xFE552) | a popup about the wave launched this turn (section 3) | verified | yes |
| 2 | event announcements (0xFE514 / 0x2027E, once per turn: bit mask 0x1A350E) | the GNN screens of section 2 for every slot in state 4, 5 or 6 | verified (kinds 6, 9) | a text box |
| 3 | first research choice (0xFD911): after stardate 3500.0, no target field, field 0 known | the advisor dialog ([`research-screen.md`](research-screen.md) section 8) | verified | yes (#257) |
| 4 | finished research (0xFE2E8, player +0x30) | the scene of the finished field ([`breakthrough-scene.md`](breakthrough-scene.md)), then the advisor dialog; +0x30 is cleared after the choice | verified | yes (#257) |
| 5 | technology #62 known (+0x155 = 3) and not used (+0x8DD = 0, 0xFE31F) | the race picks are chosen again ([`new-game.md`](new-game.md) "Race picks chosen again") | verified | yes (#261) |
| 6 | leader offer (0xFE251, +0x5A1) | the hire popup ([`leaders-screen.md`](leaders-screen.md) "Hire popup") | verified | yes (#247) |
| 7 | colonise questions (0xFDB01) | [`colonise-question.md`](colonise-question.md) | verified | yes |
| 8 | arrival report (0xFD95A), last star first | the star popup of an arrival and the box of what was found there ([`colonise-question.md`](colonise-question.md) "The star report") | verified | yes (#257) |
| 9 | new level of a leader (0x949A7, leader +0x38) | the popup of [section 8](#8-leader-spy-and-conquered-people-notices-269): portrait, skills, full name and one sentence; the same popup tells of a leader found at a star | verified | yes (#269) |
| 10 | spy report queue (0xFE359) | the spy results of [`espionage.md`](espionage.md) (50 x 19 byte records at save 0x31C12): own theft = the laboratory scene, the others a notice box (section 8) | verified | yes (#269) |
| 11 | messages of other empires (0xFE408), lowest empire first | the audience scene with a statement or a request ([`diplomacy-audience.md`](diplomacy-audience.md) "Statements", "An empire asks") | verified | yes (#257, #270) |
| 12 | **turn summary** (0xFE0EA) | the message list of section 4 when a record qualifies | verified | yes (#225) |
| 13 | empty build queues (0xFDF93), last colony first | the colony screen of every colony that is no outpost and has nothing to build | verified | yes (#257) |
| 14 | conquered people (0xFE02C), colony +0x12F = 4 and a pop with bit 0x400 | the colony screen of the last such colony, which asks about the people (#264) | verified | yes (#269) |

**One window alone is enough:** every check leaves the bit 0 until its window was seen, so a window opens after a quiet turn too, and
again after loading a game that was saved before it was seen (*verified* 2026-12-19 for the leader offer by the first picture after
loading; the summary is the exception, section 4). In the remake `sim::update_reports_done` decides about the bit
at the end of the turn and `arm_research_prompt` / `arm_loaded_reports` ask the map for the windows; `turn_prompt` holds the order.
Seeing a window is the order `ReadReport` ([`../design/commands.md`](../design/commands.md)). A colony that still has an empty queue
when its screen is closed does not open a second time in a row.

**Draws of the windows** (*verified* 2026-12-19, #269: every call of the generator recorded with its caller while the windows were open;
1.31 English). They happen after the turn routine, in the order of the windows, so the seed of the next turn depends on them:

| # | Window | Draws | In the remake they belong to |
|---|---|---|---|
| 1 | invader wave | `rnd(10)`, `rnd(4)` (section 3) | the collection of the reports at the end of the turn |
| 2 | event announcements | `rnd(4)` per opening line, `rnd(4)` for a story with variants (section 2) | the same |
| 3, 4 | scene of a finished field, advisor dialog | **none**: the dissolve of the text draws, but puts the state back | - |
| 6 | leader offer | none with a capitol; an empire without one draws `rnd(1)`, `rnd(2)` .. `rnd(n)` for its n colonies when the popup opens (0xC5FB0, *verified* 2026-12-24, #291: every call recorded) | the order `AnswerLeaderOffer` |
| 9, 10, 14 | leader notice, spy report, colony with conquered people | **none that stay**: every way from these windows to the generator was followed 2026-12-24 (#920): the frame that grows, the dissolve of the scene and the colony's landscape, each saves the state and puts it back (*read*; recorded for a stolen technology and for the colony screen) | - |
| 11 | statement of an empire | `rnd(3)`, `rnd(w)`, `rnd(w)`; the last one is the wording shown ([`diplomacy-audience.md`](diplomacy-audience.md) "Statements") | the order `ReadReport` of the message |
| 11 | request of an empire | `rnd(3)` and one wording each for the message, the greeting and the question, one more for a reply ("An empire asks" there) | the order `AnswerEmpire` |
| 12 | turn summary | none | - |
| 15 | arrival report of a star (also with a find), colonise question (planet choice, confirmation, preselected question) | **none** (*verified* 2026-12-20, 1.31 English, animations on: every call of the generator recorded; the state is the same before, while the window stands over several passes and after it is closed; the same with the animations switch off, settings byte at file 0x34) | - |
| 13 | colony screen of a colony that builds nothing | the screen sets the generator to a private seed for its landscape and puts the saved state back when it is left: **no net draw** (*verified* 2026-12-20: the screen of check 13 itself, in a save whose colony had an empty queue, and the one that opens on a new colony; seed equal before and after) | - |
| - | the map itself, a quiet turn | none after the last step of the turn | - |

Proof: two games of 26 turns in all, played in the original with a save after every turn (6 statements, 3 finished fields, 2 rejected leader offers, a turn
summary in every turn of the second game). The remake ends each turn from the save before it and gives the orders of the windows: the
seed, the date and every player, colony, planet, star, ship and leader record are equal to the original's save (`tests/app/turn_draws_data_test.cpp`,
`OPENMOO2_TURN_DRAW_CASES`). Windows 7, 8 and 13 were recorded later (table: none).

**The owner marks of the stars** (star +0x14) are written once more when the free map comes back after the last window (0x8A84B, and when a game is loaded): step 41 may have changed whom the
player has met, and a star shows only the colonies of empires that were met (*verified* in the same games by the saves after a turn with first contacts, and 2026-12-29 by the marks read at every window: until then the
old ones stand, [`galaxy-map.md`](galaxy-map.md) "Behind the windows of a turn"). The remake writes them at the end of `run_turn`, so its saves are the same, and remembers the old ones for Classic's map.

**After the last window** (the probe finds nothing more) the ships completed in the turn leave for their relocation star and the empire is calculated again with them (0xFE793, called by 0xFE86B; *verified* 2026-12-25,
#968: [`fleets-screen.md`](fleets-screen.md) "Orders"). Until then the map behind the windows shows the command points without them.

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

**When a click counts** (page loop 0x20400; *verified* 2026-12-23 in the running 1.31 with 169 clicks of a known length, #425): the pages wait for
no sound, no animation and no fixed time. The loop makes one picture of the studio per two clock ticks (110 ms). In each pass it forgets every press it
has not handled yet, looks **once** whether the left button is down, and draws. So a click between two looks is lost, and the pages seem to ignore the
player:

| button held | pages turned |
|---|---|
| 30 ms | 15 of 42 (36 %) |
| 60 ms | 24 of 44 (55 %) |
| 90 ms | 33 of 41 (80 %) |
| 120 ms | 42 of 42 |

A press that was seen turns the page when the button is let go, however long it is held; the studio goes on moving meanwhile. Enter turns the page;
Escape, Tab, the space bar and the right button do nothing. *Classic* does the same (`NewsScreen::set_original_clicks`); the *Remake* turns the page
at once with every click and key. In the recorded game that led to the question six clicks of 90 ms and one Escape were lost in a row; that so many
fell between the looks is put down to a slow emulator (*hypothesis*).

Text archive: entry = `4 x (kind + 2) + variant` (152 entries, a placeholder text for variants that do not exist);
the archive letter follows the language of the data (E, F, G, I, S, P). 

**Look of the pages** (*verified* 2026-12-19, #259: eight captures equal but for the row named below): palette `EVENTS.LBX` 0; the studio runs at 9.1
pictures a second, its first picture is shown once and then the other 30 go round until the news are over (*verified* 2026-12-29, #2407: a page left alone for 42 s,
24 captures with pictures of the whole animation; its header names the last picture as the one to go on with, which with flag 0x20 means from the beginning,
[`formats/lbx-images.md`](formats/lbx-images.md) "Frames and animation"; the first and the last picture are equal); the story's picture stands at (320, 14) and brings its own colours; text in font 4, colour slots
0xF8, 0xFE, 0xFD with a black outline, centred on x 331 in 550 pixels; top row = 445 - h / 2 with h = 17 x rows - 1, less 4 above 18, plus 14 above 60 (one to four rows *verified* 2026-12-19, #272, German data). The
first picture of every page but the first one shows the studio alone (*static*). From the second page on the original does not redraw the pixel row above the text: the top
outline is missing there and the row of the first page stays, until a page whose text begins higher draws over it, and then only as far to the right as that text reaches (row 436 of the
captures compared 2026-12-27: equal on the pages 0 to 2 of a broadcast, drawn over on the third; behind a ranking it is left over from x 509 on). Classic does the same (`draw_news_rest`, #1653), the Remake draws the
outline on every page. Music: track 0x76.

**Fades** (*verified* 2026-12-19, #235, screen grabs with times): the map fades out in the ten steps of new-game.md "Fades", the studio then shows at once; after
the last page the studio fades out and the map **in** (then the next report opens). No fade between the pages, none with the news switch off.

**The settings' news switch** (byte +9, 0x191BE5; *verified* 2026-12-19): off = no studio, every story in the titled box over the map (title `JIMTEXT.LBX`
message 0x1D), and the `rnd(4)` of the opening line is **not drawn**: from the same save the generator is exactly one step behind (seed compared). With the animations
off the studio stands on its first picture.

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
| 6 treasury gift | 32 (*verified* 2026-12-18) | n1 = target (amount), leader_empire = subject (no story uses it) |
| 7 earthquake | 36 (a >= 1: a million colonists, b buildings), 37 (a < 1: buildings only) | colony = target, n2 = b, n1 = a (variant 37: n1 = b) |
| 8 ship explosion | 40, 41 (a != -1: an officer died) | leader_record = a (variant 41) |
| 9 hyperspace flux | 46 (s 5: ended), 47 (s 6: new; *verified* 2026-12-18) | none |
| 10 industrial accident | 48 | star = star of `planet(target)` |
| 11 mineral depletion | 52 | star = star of `planet(target)`, n1 = richness of that planet (the new value); 11 also leader_empire = subject (no story uses it) |
| 12 mineral deposit | 56 | the same |
| 13 mutiny | (60; never created) | none |
| 14 pirates | 64 (s 6), 66 (s 5); s 4 shows nothing | star = target (a star number) |
| 15 pirate raid | 68 | star = target, n1 = a (amount) |
| 16 plague | 72 (s 6), 73 (s 4), 74 (s 5) | colony = target, n1 = a |
| 17 population boom | 76 (s 6), 78 (s 5); s 4 shows nothing | colony = target |
| 18 research breakthrough | 80 | field = target |
| 19 .. 23 monsters (amoeba, crystal, dragon, eel, hydra) | base + 0 (s 6: the target is cleared), + 1 (s 5 and a != -1), + 2 (s 5 and a = -1), + 3 (s 4 and target != -1: it attacked the star; the target is cleared except for kind 19). **The hydra (23) asks for state 3 where the others ask for 5, so its end is never told**, though both texts are in the data of all five languages (*file*, 2026-12-25); repair `fix.events.monster_end_told` (#998) | star = star of `planet(target)` (variant 3 only) |
| 24 supernova | 104 (s 6), 105 (s 4), 106 (s 5, a < 1: averted), 107 (s 5: it happened) | star = target, n1 = timer (years), n2 = a (research still needed) |
| 25 space anomaly | 110 (s 5), 111 (s 6) | star = target |
| 26 warp beast, 27 warp funnel | 114 / 118 (s 5), 115 / 119 (s 6) | none |
| 28 wormhole | 120 | n1 = target, star = a |
| 29 empire destroyed | 124 + `rnd(4) - 1` | none (the subject) |
| 30 domination tally | 128 + min(a, 3) | n1 = target |
| 31 ranking roll | 132 + a, a = 0 .. 3, followed by a list of the empires ("The ranking" below) | n1 = 0 (no story uses it) |
| 32 Orion visited | 136 + `rnd(4) - 1` | leader_empire = subject (no story uses it: they name the race, 0x85 or 0x8F + 0x90) |
| 33 final victory over the invaders of the end game | 140 + `rnd(4) - 1` | none |
| 34 surrender | 144 + `rnd(4) - 1` | second = target |
| 35 rebel assimilation | 148 + `rnd(4) - 1` (the archive holds placeholders) | leader_empire = target |

**Values no story uses** (*file*, 2026-12-27, #1564: the codes of all stories in the five languages): no story holds 0x88, and those of kind 31 hold no code at all. So the remake does not hand
out the values marked above, and no story is missing for it.

The other kinds with a story (the slot's `state` decides) show nothing in the states not listed. The subject of every story is the
slot's own subject byte; no kind replaces it (the monsters' "destroyed by" and the comet's "struck" texts name the subject, *verified* 2026-12-18 with subject 3).

**The ranking** (kind 31, built by 0x21B6D; #1232). Behind the headline stand the best **six** empires, three in a line, each as place, full stop, race word; best first, of
equals the lower empire number first. **Every living empire is ranked, also one the player has not met**; the player's own is left out like any other when it is not among the six. The value a says what counts:

| a | Value of an empire |
|---|---|
| 0 production | the cost of all buildings of its colonies whose state byte +6 is 0 (0xE2671, the same sum as the second history graph) |
| 1 population | word +0xA6 |
| 2 technology | the known technology cost +0x224 |
| 3 fleet | for every ship in mode 0 or 1 its size class + 1 (0x2223D) |

*Verified* 2026-12-25 in the running original (1.31 English, headless, a save of eight empires with the slot written in, a = 1): order, a tie (20 people each, the lower number first), five of the six not met, the
places. The other three values are *read* from the code only. Look: the headline is centred as every story, the names are left-aligned at x 175, 300 and 425
of the screen (pixel-equal in the remake, 2026-12-26; the calls name 120 and a step of 125), one line height apart; the page counts as three rows for its top. In the box without the studio the first column stands at 10 instead of 120 (*read*).
A name wider than its column (125) runs into the next one in the original, and one in the third column that passes the text's right edge goes on in the next line at the left (seen with a made-up name; not in the remake); the Remake cuts it with a full stop, Classic does as the original. The message log (Remake) has the same names in one line.

**Draws** (*verified (oracle)* 2026-12-24, #920: 4,000 made-up events of all kinds, stories, values and draws as in the table): the builder draws `rnd(4)` for the kinds with a random variant (29, 32 .. 35) **before** the intro
line's `rnd(4)`; every announcement draws the intro line's `rnd(4)`. They happen after the turn routine and are visible in
the recordings as "after step 51" ([`turn-sequence.md`](turn-sequence.md) section 3).
**Side effects:** the builder writes nothing into the slots but the target (+3) of the monster kinds above; the last value (+7) it only reads (kinds 2 and 7; *read* in 0x21371, 2026-12-27, #1564).
For the kinds 15 and 19 .. 23 that value is -1 (0 in a slot never used) in all 8,139 saves looked at. The marker 1 that `collect_news` turns into 0, and an amount above 16 bits for kind 15, exist
only with the repairs `fix.events.monster_news` and `fix.events.pirate_loot`. And, at the end of the announcements, a routine
(0x201F9) clears the slot table every 20 stardates when no slot is free.
**Sound:** the news have one piece of music of their own (118); it starts when the studio opens and the background music comes back afterwards (*verified* 2026-12-24, [`game-audio.md`](game-audio.md)).

## 3. Invader wave (0xFE552)

The first thing a player sees after the turn in which a wave was launched (stardate - 1 equals the stardate of the last launch, save
0x3288D, [`rule-tables.md`](rule-tables.md)), once per empire: the probe takes the invader ship in flight (owner 8, mode 1) with the
most trip turns left and its destination star. Only when that star has a colony of the viewer (colonised mask, star +0x38) it draws
`rnd(10)`; at 4 or less their **room** appears, in every other case the **film**. *Verified* 2026-12-19 in the running original with
five edited saves (a wave launched at stardate 35001 for the home star, five generator states): two rooms, three films, the same as
the remake draws from the same states.

- **Room** (0x14AAC): `ANTAROOM.LBX` entry 0 = palette, entry 1 = a 640x480 animation of 55 pictures that are drawn over each other, one
  every two ticks of the 18.2 Hz clock; after the last one it goes on with picture 25. At the bottom stands one line of `ANTARMSG.LBX`:
  entry language x 8 + block + `rnd(4)` - 1, block 0 when the wave was launched before stardate 35000, otherwise 4. Font 4, colours
  `FA FE FF FB FC FD FE FF`, centred at x 330 in a box 550 wide, the last row of the line at the fixed height y 455, rows above it
  when the line wraps. A click of the left button closes it when the button is let go (*verified* 2026-12-29, held for 2.5 s; the right one does nothing, #2406), or Enter, no other key (*verified* 2026-12-27, 1.31 English, headless: Space, a letter, Up, Escape, F3 do nothing).
- **Film** (0xC65E3): the clip `ANATKFIN` (288x208) unscaled in the middle of the screen (176, 136) inside a window frame over the galaxy map
  (`MAINPUPS.LBX` 0x53 at the centre + (3, 1)); the map keeps its colours. The other event films of [`videos.md`](videos.md) go through
  the same window (*read*: the frame's routine 0xC63BB has five callers, the five films).

## 4. The message queue and the turn summary

**Queue:** 100 records of 18 bytes split between the human and AI empires (capacity 100 / empire count each, save 0x3211E,
[`formats/save.md`](formats/save.md)), add routine 0xEF629 (one empire) / 0xEF6BE (all empires). Record: byte 0 kind,
byte 1 priority (always 0 in practice; a full queue gives up its lowest priority only for a higher one), then bytes of the kind
(2 .. 9; the rest is 0). The text of a record is built by 0xEEC98 from the **R strings** (`RSTRING?`, packed block): the message formats
are R strings 70 .. 149 in a fixed order (own names: `rmsg_N`, N = the R string number).

**When the list opens by itself** (0xFE0EA; *verified (oracle)* 2026-12-24, #920: 6,000 random records, the main switch, the second switch and the current player varied): when a record qualifies: kinds 4, 5 and 7 always (5 is never sent, see the table; the remake has no rule of its own for it); kind 0 with subtype 4
(shortage) and 9 (rising) always, the other subtypes only while the switch at settings +0xC (0x191BE8) is 0, subtypes 6 .. 8 never;
kinds 8 and 16 never; kind 9 when the first word is not -1 and the victim byte is set; kind 17 when the first empire differs from the
viewer and the switch is 0; the others while the switch is 0. The shown mask (save 0x3283E, one bit per empire) is set when the list
opens and is saved. A loaded game of one human opens no window of the turn before, whatever the mask says (*verified* 2026-12-19, and 2026-12-28 with the masks cleared). With several humans at one computer the mask decides: after loading the summary opens for the human
who sits down when it was not shown to him, and does not when it was (*verified* 2026-12-28, English 1.31, the same save with both masks).

**Producers** (every row compared with recorded turns of the original where "records" says so: 1471 turns, 2952 records equal byte by
byte except the bytes the original leaves unset, where the saved queue holds stack contents and the remake writes 0: two of kind 9 without
a ship, everything behind +5 of kind 15 (routine 0x101768) and behind +6 of kind 14 (0xE72EC). No text reads them.
`tests/sim/turn_steps_test.cpp`, 2026-12-19):

| Kind (+3 subtype) | R string | Meaning (own words) | Producer in the turn | Fields |
|---|---|---|---|---|
| 0 / 0 | 81 | building scrapped for money, or a finished "new colony in this system" item without a free planet | colony step (22), the first small step | +2 planet, +4 building (16 bit), +6 BC |
| 0 / 1 | 82 (+ 83 .. 89 for ship, refit, spy, android, freighters; 90, 91 next in queue) | production finished | colony step | +2 planet, +4 item, +6 next item, +8 = 1 for a refit (*verified* 2026-12-24: the record of a finished refit in a save of 1.31, and R 84 in its list; #933), +9 the queue goes on |
| 0 / 2, 3 | 92, 93 | the last conquered pops of a race annihilated / assimilated | colony step | +2 planet, +4 race |
| 0 / 4 | 94 .. 96 | starvation: food and / or industry short | colony step | +2 planet, +4 food, +5 industry |
| **0 / 5** | **97, 98, 99, 100, 101** | **settlers arrived** (singular / plural), **all killed by a blockade**, **killed by the population limit** (singular / plural) | pop transports (step 33, 0xFF212) | +2 planet, +4 arrived, +5 killed by limit, +6 blockade (bit of the star's mask); the Remake also writes +7, which the original does not read: why they are lost, 1 = a closed star, 2 = no colony of theirs there (`fix.ui.settlers_lost`, #1301) |
| 0 / 6, 7, 8 | 102, 103, 104 | plague, boom, comet continue | event messages (step 48, 0xEF827), to the colony's owner | +2 planet |
| **0 / 9** | **105 .. 110** | **rising**: own rebels liberated the colony (losses in the fight) or died; a foreign rebel force liberated one of your colonies; you suppressed rebels | ground pass (step 38, 0xED260), once for the colony's owner and once for the rebel empire | +2 planet, +4 rebel empire, +5 rebels, +6 their losses |
| 0 / 10, 11 | 111, 112 | an android build found no room / replaced a pop | colony step | +2 planet, +4 race of the replaced pop |
| 1, 2, 5, 12, 13 | 71, 72, 74, 120, 121 | alliance, war, ship lost out of supply range, two more | **no routine of 1.31 sends them** (*read*: all calls of both add routines; none among the 2,952 recorded records) | |
| 4 | 73 | treasury below 50 BC with a negative income | player economy (step 31) | +2 treasury, +4 income |
| 6 | 75, 76 | ship scrapped for money at a star / in flight | money recovery of the colony step | +2 star, +4 BC, +6 ship |
| 7 | 79 (80) | colony or outpost (R 77 / 78) lost, cause word (R 146 .. 149), the leader died too | colony destruction (0xDCDAC), all steps that destroy colonies | +2 planet, +4 cause, +6 leader or -1, +8 outpost |
| 8 | 113 | the hyperspace flux goes on | event messages, all empires | |
| **9** | **114 .. 116, 142 .. 145** | **ship lost in flight** (warp beast; its byte 1, the weight that decides which record a full list drops, is never set and holds what the stack held, *verified (oracle)* 2026-12-25): the beast lurks (no ship), ate your ship (names the star), or ate a ship of a race; the **officer trailer**: killed, escaped to the pool, escaped to another ship of the group | ship loss routine 0x100618 (event kind 26) | +2 ship (0xFFFF none, then +4 / +5 are not set), +4 star, +5 leader record, +6 fate 0 / 1 / 2, +7 the victim's own message |
| 10, 11 | 117; 118, 119 | spies sent against a race lost; defending spies lost | espionage (step 4) | +2 race; +2 count |
| 14 | 122, 123, reason 139 .. 141, 142 | ships (and leaders) lost in a retreat | ship movement | +2 star, +3 reason, +4 ships, +6 leaders |
| 15 | 126, 127 (124, 125) | a spy was caught: the leader's part only for his own empire; whether someone else was framed | espionage | +2, +3 empires, +4 leader, +5 the empire told in full |
| 16 | 128 | an anomaly still rages at a star | event messages, all empires | +2 star |
| 17 | 129 .. 133 | a treaty between two empires changed since the last turn | diplomacy turn start (0x1FEF5), to everyone who knows one of the two, but only when the current player does (*verified (oracle)* 2026-12-24: a war of 2 and 3, empire 4 knows 2; with a current player who knows neither nobody is told, else 4, 3, 2 and the current player) | +2 text 0 .. 3, +3, +4 empires |
| 18, 19 | 134, 135 | a monster was born / has left | monster step, all empires | +2 star |
| 20 | 136 | technologies found in ancient artifacts | first small step | +2 star, +3, +4 technologies |
| 21 | 137 | a joke: only at stardate 3502.4 when the computer's date is 1 April (kept in both modes; a recording takes that turn as it was, #941) | event messages, all empires | |
| 22 | 138 | a leader dismissed for lack of money | money recovery | +2 leader |
| 23 | none | Remake only, in a campaign (#2326): the war that a locked treaty had held back after the reader refused their own election; the original and older versions print nothing for it | diplomacy attitude drift (step 10) | +2 the other empire |

Quirks: the text for an expired peace never appears, because its test (0x4DD2B) compares the address of the counter instead of the counter with 0, so a peace does not
end there either (*read* again 2026-12-24; the routine equals the model in the oracle, [`diplomacy.md`](diplomacy.md));
an artifact find of two technologies of which the second finds nothing left sends no record at all, though the first technology is gained (*verified (oracle)*
2026-12-24, #920: with one technology to be had 16 of 60 finds rolled two and sent nothing, 44 sent the record; repair in the Remake: `fix.ui.artifact_technologies`, #2279).

Order inside the turn: records are appended when their step runs (step 22 colony step before 33 before 38 before 48), so the list
shows the colony step's records first.

### The list window (verified 2026-12-19, pixel by pixel)

Over the galaxy map: `TURNSUM.LBX` entry 0 at (84, 51), the arrows (entries 1, 2) at (441, 95) and (441, 353), CLOSE (entry 3) at (242, 374).
A row is a diamond (the character `^` of font 4) at x 105 and the text from x 118, wrapped at 320 pixels, lines 17 apart. The first row
of a page starts at y 103. A row is as high as its printed lines x 17 rounded down to whole tens (10, 30, 50, 60 ...), then 8 pixels
follow; a row that would end below y 373 opens the next page. One row is bright (colours `6E 75 74 73 74 74 75 76`, the others
`6E 72 71 71 71 72 72 73`): first the first one, then the one the pointer touched last; it stays bright when the pointer leaves the list.
The arrows turn whole pages. A click on a row of kind 0 opens the screen of that colony, and the list comes back on the same page
afterwards; on the other kinds nothing happens. CLOSE, ESC and a click outside the window close the list.
CLOSE and the arrows are lit while they are held; an arrow without a page in its direction is switched off and does not light up.
Everything acts on the release, the rows (fields from x 92 to 399) and the map around the window too (*verified* 2026-12-23).

## 5. What the remake shows

| Case | Original | Remake |
|---|---|---|
| order after the turn | as in section 1 | as in section 1 |
| offer of a leader to join | probe chain 6 | shown after the news, before the colonise questions and the research box (#247) |
| event announcements | GNN screens, 2 pages per event, draws `rnd(4)`; with the switch off a titled box per story | the same (`sim::collect_news`, `ui::NewsScreen`, `ui::TitledBoxScreen`, #259, #235); a story with a placeholder whose value is unknown is left out with a warning; a colony that went with its star in the same turn is named by its planet in the Remake (`sim::gone_planet`, #2005), in Classic the earthquake and the comet name no place and the change of the climate is left out (what the original prints there is not known); the original draws only with the switch on, the Remake always, so the switch does not change the game (#939). **Several empires that leave in one turn:** slots 29 and 34 hold one each, so the original (and Classic) tells the one written last: of the beaten the lowest number, because the elimination goes from the highest to the lowest (*static*, 2026-12-26). The Remake adds a story for each of the others, read from the effects of the turn (`sim::empires_ended`, `sim::add_empire_ends`), without a draw (#1437). Not those that join the elected empire when a ruling of the council is refused: the council's screen tells of the refusal |
| invader wave | room or film, `rnd(10)` and `rnd(4)` | the same (`sim::invader_notice`, `ui::InvaderRoomScreen`, `ui::EventClipScreen`); without a sound output (`--mute`) no film, like all films |
| films of battles (guardian beaten, planet destroyed, monster bombing a colony; [`videos.md`](videos.md)) | after the battle report of the battle (or after the destroy choice): the film, then for the guardian the box with the technologies gained; a monster bombing is followed by a bombing report box | the film (key or left click ends it) and the guardian's box (`event_film`, `ui::ScreenChain`, #260), *verified* live in Classic and Remake, with English and German data; the bombing report box after a monster is section 9 (#278) |
| all records of section 4 | queue and list | the same records; the queue is written into the saved game like the original's (`save/message_queue.hpp`), the list is `ui::TurnSummaryScreen` |
| switches of section 4 (settings +0: the list never opens by itself, +0xC: fewer records open it) | yes | the same, on the settings page of the GAME menu (#236); the information screen lists every record (#237) |
| map behind the windows | without the picture of the TURN button that the main screen draws over the frame, except behind the spies' notices | the same (`GalaxyMapScreen::set_turn_picture`, #235) |

The turn creates a record as an effect `message` (`empire, kind, priority, bytes 2 .. 9`); the front end adds the 1 April record and stores
all of them in the save's queue.

## 6. Captures of the original (2026-12-18, 1.31 EN, headless instance 78)

Method: copy of a start-of-game save with event slots written into the slot table (state 1, kind 6 with an amount; kinds 6, 9 and 12
together), TURN, snapshots after each click (the first click after a screen change is sometimes lost).
Results: the intro page appears first with a line of the archive; a click shows the story with the picture of the event on
the monitor; with three events the second intro page uses the "elsewhere" lines (entries 4 .. 7); the order is the slot order;
a last click returns to the galaxy map with the date advanced. The kind 6 story names the amount and "your" for the human
(placeholder pair 0x8F, 0x90); kind 9 shows variant 3 (new) with the monitor picture of entry 11.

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
same stories, same order, in all five saves compared. An injected pirate slot (kind 14, state 6, a star as target) with the strength 0 makes the original's program end during the
turn: it divides by the first strength (slot word +7; *verified (oracle)* 2026-12-24, 0x20D0B; with a strength above 0 it goes on). A game never gets there, it makes no
pirates below 5; the remake shows the story of the ended pirates.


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
  The box is a notice box whose text is 15 pixels a line, less 1; the title has the colours of a notice's title (dark to light), the rest
  those of its text; title and first line start 11 and 42 pixels below the box top; the result is centred in the widest line, not in
  the box. *Verified* 2026-12-19 (#262): the whole window equals three English captures and a German one over the galaxy map in every pixel,
  the German one too. The sim hook is `TurnHooks::battle_summary` (`CombatSummary`, filled in `Combat::strategic_combat`
  where the end message is made; `BattleEnv::auto_battle_done`).
- **Sides that are no empires** (0x40CC3, *verified* 2026-12-19 for the invaders and the guardian): the report names them with words of the
  program. The remake takes the same words from the player's data: E strings 659 (9), 173, 246, 272, 281, 324 (10 .. 14) and, for the
  invaders (8), the middle one of the three words of E 0x1FF in English (the race name E 658 has one letter more than the
  original's word). In the other languages the original prints its English words too
  (*verified* 2026-12-19 with German data, #262, #272); the remake takes them from the English table (`ESTRINGS.LBX`), which the data of
  every language hold; the fix `fix.ui.battle_report_names` (recommended) prints the translated names E 658 ff. The extra star has no name in a save; both notices take it from the last word of H string 0x68 (the original: a word
  of its program, the same in English and German).
- When nobody is attacked: monsters and invaders that already stand at a star (mode 0) do not attack at the end of a turn, ships that
  arrive do. A dragon that arrives at a colony first asks for money (a dialog with its picture, 500 BC in the test); refusing starts the
  attack. *verified* 2026-12-19. The dialog: [`turn-sequence.md`](turn-sequence.md) section 9 (#262).
- Order at the human's end: target dialogs -> popup -> (fight) -> report -> the other reports of the turn. The box 0x3FDAA is what
  shows the report; it has no further visible output (*hypothesis*: the same routine only clears the screen after it).

## 8. Leader, spy and conquered-people notices (#269)

Checks 9, 10 and 14 of section 1. *Verified* = seen in the running original 2026-12-19 (1.31 English, crafted saves, headless instance); the picture cases are
`leader-notice`, `science` and `notice-box` lines of the turn-window cases.

**Check 9, a leader's new level** (0x949A7; the table of section 1 called it "leader marks"). The marked leader is the lowest record of the empire with status 0
(in the pool), or status 1 with a place (on a ship or at a colony), whose byte +0x38 (`level_changed`, [`leaders.md`](leaders.md)) is not 0; the byte is cleared
after the popup (0xC8209). The popup has three modes (word 0x17B1C8): 0 new level (E string 1), 1 a leader found at a star who joins (E 0x248), 2 a leader found at a
star for whom there is no room (E 0x249). All three show the same box, `MAINPUPS.LBX` entry 0x33 (309 x 223, the hire popup without the button row), centred on the
screen: the portrait at (13, 55), the skill lines of the hire popup (their values 6 pixels further right, as after a turn), the full name in the top row and the
sentence in the lower one with the leader's rank name. A click or a key closes it. *Verified*: mode 0 for a colony leader and for a ship officer. Modes 1 and 2
are described below (*verified* 2026-12-20; the popup stands over the arrival report of the star).

**Check 10, the spy reports** (0xFE359, list at save 0x31C10, [`formats/save.md`](formats/save.md)). Every record is told twice by the turn (once for each side
of a deed, 0xFD846). A record is shown to the empire in its +1 (s16) once and marked with 0xFFFF; the list is emptied at the start of the next turn. Fields:
+0 kind (1 told to the spy's empire, 2 to the victim), +3 0 theft / 1 sabotage; kind 1: +4 the empire that is blamed (s8, -1 none), +5 the victim; kind 2: +4 the
empire that the report names as the culprit (s16, it may be a framed one); +6 the technology (u16) of a theft or the planet of a sabotage, +7 the building. The text
is built by 0xFD69F from R strings 169 .. 173: 169 own theft (only used as a box when the scene cannot be shown), 170 own sabotage, 171 the blamed empire (appended to
the sabotage text), 172 a theft from the viewer, 173 a sabotage at the viewer; their arguments are the names of the race, the technology (a name of the technology list
after the 83 research fields: number + 83), the building (list index 295 + number) and the planet. *Verified*: an own theft is **not** a box but the laboratory scene
of [`breakthrough-scene.md`](breakthrough-scene.md) with the stolen technology and the caption `BILLTEXT.LBX` message 2 (code 0x83 the technology, 0x87 the race of
the victim); the others are the notice box over the galaxy map. No random number is drawn for them that stays (the scene's dissolve restores the state).

**Check 14, conquered people** (0xFE02C; the table called it "finished outposts"). The last colony of the empire with colony byte +0x12F = 4 (nobody was asked) and
a pop with bit 0x400 gets its colony screen, which opens with the question about the people ([`colony-screen.md`](colony-screen.md), #264; governments that kill
nobody are not asked, their people become citizens at once). *Verified* that the screen opens. A colony whose question stays open when the player leaves its
screen is not shown a second time in a row (as with the empty queues of check 13).

**A leader found at a star** (modes 1 and 2; *verified* 2026-12-20, #269): the box is the same as the level notice, over the arrival report of the star: the
leader of status 5 (waiting) at the star joins (employer = the player, no place, status 0; the star's special byte is cleared) when the report opens and the box
tells it ("you find X, who joins you ...", E 0x248), or, when the empire already has the most leaders of that kind (four ship officers in the case captured), he stays
and the box says there is no room (E 0x249). Two cases of the reference suite (`pending-269c.txt` of `ui-turn-windows`) equal the captures but for the pointer
and the three known pixels. The card prints the skill values as every other screen does: the two common skills without a
percent sign ("+30" in one capture) are so by their format ([`leaders-screen.md`](leaders-screen.md) "Skill lines").

**Harness artefact, not a game rule:** the first window that opens right after a game is loaded is closed at once by the click that pressed LOAD (the window's
loop treats the leftover click as its own). That is why the original "showed no window for a spy record but marked it as read" (the first record of the crafted
save, #269 point 2) and why the leader box of a find at the first star never stayed: in both cases a window had flashed up and shut. With a plain arrival report
ahead (a second star with an arrival mark, as in the cases) the box stays. So there is **no rule** that hides a spy record: the remake's box for it is right.

**Not captured (*hypothesis*):** the second
picture of a stolen technology's scene (its animation clock continues from the first scene).

## 9. The results box after a bombing of a human's colony (#278)

*Verified* 2026-12-20 in the running original (1.31 English and German, headless; prepared saves of a monster and of empires' fleets at a human colony).
Routine 0xB4D02 (our name `colony_bombing_screen`) copies the bombing record, builds the text with 0xB494B (`bombing_results_box`) and shows it in the
general message popup (`TEXTBOX.LBX` frame with CLOSE; the heading is E string 498).

- **When:** the sim calls it where the original does (`ColonyAttack`, the monster / side 8 branch and the computer attacker's branch): the defender is a
  human and the record says something was hit (+0x41). A human attacker gets the colony popup instead. For a monster (side 10) it follows the film of the
  devoured colony; for an empire's fleet it follows the combat report of an auto-resolved battle, or the attack popup when no report is written (a fight that is no auto-resolve battle writes no
  report) and comes **before** the other windows of the turn: the turn summary, or an audience of an empire that asks for one. It does not come for
  a computer empire's colony. Hook: `TurnHooks::colony_bombed` (the record, the colony and the attacker); the app's question kind `bombed`.
- **A line wider than 339 pixels goes on in the next row** and the box grows by it (the text is one paragraph, 0xA5EBF; *verified* 2026-12-30 with German data, where the line about biological weapons does, #1871).
- **Lines**, one under the other, left aligned at x 150: (1) E 51 `planet bombed by attacker`; then, each only if its number is not 0, the
  pops killed (record +0xC, E 29, the plural is not handled: "1 million" / "1 Millionen"), infantry (+8, E 24), tanks (+0xA, E 17), pops killed by biological
  weapons (+0x3F, E 27, when the flag at +5 is set); then one line E 55 `X destroyed` for every building of the record (+0xE + kind, kind order, tech name
  295 + kind) while fewer than 15 lines stand; at last E 55 with the planet's name when the colony is gone (+0x42). The text for "more destroyed" (E 378) is in
  the code but its test cannot be true (the loop stops at 15 lines), so it never shows. (In Italian the original has own strings; the remake uses the player's E 55.)
- **Names:** the planet as everywhere (star name and numeral), the attacker the race of an empire or, for monsters, the player's own
  word (E 324 for the amoeba, translated in German data): unlike the combat report the box does **not** use English words in German data (*verified*).
  The invaders (side 8) and the guardian (9) have E 658 and 659, the monsters 10 .. 14 E 173, 246, 272, 281 and 324, all in the player's language (0x784A0 with the name
  table the program fills at its start; the places in the table *verified (oracle)* 2026-12-24, #920, their text numbers *read*).
- **Look:** the notice frame like the combat report's (box height = 15 pixels a line - 1 + 85, centred), heading in font 5 centred (origin 11 below the box top,
  true black outline after a film), lines in font 3 from 42 below the top. The interior's three-row pattern follows the **screen row** (y mod 3), not
  the box's top: with 3 and 5 lines both rules agree, with 4 lines (box top 168) only the screen row matches the original.
  The outline of the heading is the nearest black of the screen's colours but the first: true black after a film, else a nearly black one of the map, which depends on
  what the windows before left there (*verified* 2026-12-24 after an attack by the invaders: 000C00; #564). The remake takes black after a monster's film and searches otherwise.
- **Closing:** Enter, Escape and the left button anywhere close it; a letter key and the space bar do not (*verified*). (A right click was not tried.)
- Cases of the reference suite (`pending-278.txt` of `ui-turn-windows`): monster, 1 pop; monster, infantry + building; empire with biological weapons;
  empire with colony destroyed; empire with an audience after it; German monster case.
