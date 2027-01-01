# The new-game flow: main menu, options, race selection, start of a galaxy (issue #135)

Status 2026-12-15. Method: headless DOSBox Staging 0.83.1 with the 1.31 English install (instance 13): screenshots at every
step (raw 640x480 captures), memory reads of the settings block before and after each step, template matching of the
picture entries against the captures, and the C++ screens compared pixel for pixel with the captures (see
"Verification"). Everything below is *verified* unless it says *hypothesis* or *not examined*. The flow:

```
main menu -> new game options -> race selection -> ruler name -> banner colour -> (galaxy generation)
          -> galaxy map with the home star name prompt -> galaxy map
```
(the remake has every step, #171 added the prompt, the fades and the accept checks)

The docs name no race, option or star texts (the screens take every text from the player's data); texts are referred to by
the number of the string table that holds them. All positions are screen pixels (640x480); "frame" is the frame of a
picture entry (frame 1 of the button pictures is a delta that is drawn over frame 0).

## Main menu (`MAINMENU.LBX`, base palette 5)

Draw order (verified, 307,200 / 307,200 pixels equal): entry 1 (640x480, palette part for all 256 colours), entry 0 frames
0 to 49 (the opening: the monitor with the buttons moves in; frame 0 is the only full frame, the other 49 are deltas; the menu shows the last), the six
buttons, the version text. The reference composition is `docs/tools/viewer-compositions/main-menu.txt`.
The file is the same in the English, German, French, Spanish and Italian 1.31 (hashes compared 2027-01-01): the words painted on the buttons are English in each.

| Button | x | y | Entries (normal / highlighted / greyed) | Size |
|---|---|---|---|---|
| continue | 415 | 172 | 3 / 4 / 5 | 153 x 23 |
| load game | 415 | 195 | 6 / 7 / 8 | 153 x 22 |
| new game | 415 | 217 | 9 / 10 / 11 | 153 x 23 |
| multi player | 415 | 240 | 12 / 13 / 14 | 153 x 22 |
| hall of fame | 415 | 262 | 15 / 16 / 17 | 153 x 23 |
| quit game | 415 | 285 | 18 / 19 / 20 | 153 x 22 |

- **Greyed:** in the 1.31 install without any saved game *continue* and *load game* are greyed (entries 5, 8: these two
  pictures sit in the capture); the other four are normal. *Load game* opens as soon as any `SAVE*.GAM` exists; *continue* asks for `SAVE10.GAM`
  and for its kind of game to be one player or several at one computer (0x80AE4). *Verified* 2026-12-24 (DOSBox, 1.31 EN): no save: both closed, only slot 1: load open, continue closed.
- **Highlight:** the button under the pointer shows its second entry (verified for new game and multi player). Held
  down it looks the same (*verified* 2026-12-23).
- **Version text:** font 1, colours slot 0 = 208, slot 1 = 215, at (492, 433), the text of the edition's version.
- **Idle credits** (issue #144, made; pixel equal at four steps, 2026-12-15; measured with 2 ms screen grabs): a credit roll starts
  **1.8 s after the menu appears** and scrolls up **2 pixels per step, one step every 0.165 s** (three BIOS timer ticks, about 6.07
  steps a second) in the window x 66..354, **y 179..422** (0xB3 to 0x1A6) over the picture (*verified* 2026-12-24; the 298 that stood here was wrong: the pictures of that day had been
  taken before a row came so far). **Each language has its own credits** (0x81B7C, #1594; *verified* in the running German and French 1.31,
  2026-12-27): archive `CREDITS`, `GERCRDTS`, `FRECRDTS`, `SPACRDTS`, `ITACRDTS`; font 3 in English, 2 in the others; letter spacing 1, German 2; names at x 194, German 224, French 234,
  Spanish and Italian 216; German has 59 rows for 57, a round lasts (243 + 14 x rows) / 2 + 12 steps. In English: the text is `CREDITS.LBX` entry 0 (a table of 115 records
  of 127 bytes; record 0 only holds the number of rows, 57): records 1..114 are **57 rows of two records** (record 2 r + 1 = left
  column, 2 r + 2 = right column; empty records are blank). Row j has its top at **y = 422 + 14 j - 2 * step** (step 0 = the roll
  just started; the first grab showed step 1). Texts: font 3 with the letter spacing set to 1, outline style 4 (all sides) in
  black; the left text at x 66, the right text at x 194; a row with both gets a leader of dots (advance 3 + 1 pixel after the left
  text's end, one dot at x while `x + 6 <= 195`). **Each text is clipped to its own top row** (the outline does not rise above it)
  and the window. Colours (palette indices, body / shade): 220 / 213, but darker for the row that comes in at the bottom and for the one that leaves at the
  top (0x81147; *verified* 2026-12-24 in the running 1.31 EN, nine pictures with the roll's place read from memory; and the program's own routine for 520 steps in the oracle, 7,352 rows, none different from this rule). At the bottom, d = 422 - top, 0 to 12: body 213 + 2 x (d / 4),
  shade 211, so 213 for the tops 422 and 420, 215 for 418 and 416, 217 for 414 and 412, 219 for 410. At the top, e = 179 - top, 1 to 13: body 217 - 2 x (e / 3), shade 212. **The roll loops** (issue #171, verified 2026-12-16 with 110 grabs one second apart and a fit of the step against the time:
  the rate is 6.06 to 6.07 steps a second): the last row has left the window with step 521, the window then stays empty and the
  roll starts again at step 0 **87.59 s after the previous start** (531.6 steps; the remake restarts after 532 steps, so the
  blank phase lasts about 1.8 s, ten passes of the menu). Whether the 1.8 s of the first start is part of the cycle is not separable: the cycle length
  (not 1.8 s plus the scroll) is what was measured. **Every return to the menu starts the roll
  anew** (*verified* 2026-12-23 after options and hall of fame: its first row comes in about 2 s after the menu is back). Frames of this roll made it look as if the title picture behind moved: that was a mismatch of the step, not an
  animation.
- Apart from the opening the credit roll is the only moving part of the menu. Between some screens the original fades
  the whole picture through the palette, see "Fades" below.
- **Pointer:** the normal pointer (palette 5's cursor 1).
- New game opens the options screen; quit game ends the program. Multi player: [`hotseat.md`](hotseat.md).

### The opening (#473, *verified* 2026-12-23)

Headless 1.31 English, instance 47, X screen grabs with times; all 49 pictures equal the remake's pixel by pixel outside the pointer.

- The menu appears without a fade, with the painting (entry 1) and without the monitor. Then the monitor moves in from the right edge: **frames 0 to 48 of entry 0,
  one per tick of the PC's timer (54.9 ms)**; 48 changes took 2.66 s. The next tick shows the finished menu (entry 2, equal to frame 49) with the state of
  the buttons, the version text and the help areas. The 1.8 s before the credits count from there.
- **Once per run of the program**, at the first menu: not after the options, the load list or the hall of fame (*verified*), nor after a game (*verified* 2026-12-24: new game out of a running one, cancel; the flag 0x192005
  is set only at program start). It also comes with `/skipintro` (*static*).
- **Skipped** by the space bar, Escape or a mouse click anywhere (*verified*; a very short click was missed once); the finished menu then shows at once. The letters
  C, L, M, H and Q skip it and do what their button does (*verified*, L, M, H and a C with the button closed again 2026-12-24; Q *static*). **N and X do nothing** (*verified*); in N's place the code asks for S (*verified*), which only
  skips.
- **Sound** (*verified* 2026-12-24, every call of the play routine recorded): `SOUND.LBX` 53 starts with picture 5; with picture 46, or when the opening is skipped, it stops and 54 plays.
- **Remake:** `MainMenuScreen::start_opening`; Classic and Remake the same but for N, which in the Remake skips the opening and starts a new game
  (#491; Classic stays as the original in every preset, as the bug-fix menu is chosen per game, after this menu). In the Remake also on a wide canvas and not with "calm pictures".
  Scripted runs with `--skip-intro` begin with the finished menu, so their ticks count from there.

## New game options (`NEWGAME.LBX` and `RACEOPT.LBX`, base palette 9)

Draw order (verified, pixel equal in 8 states, see "Verification"): `RACEOPT.LBX` 0 (the frame and grid, palette part for
colours 0..127) at (0, 0); the age picture's palette part (colours 128..255; the *shown age picture* decides it); `NEWGAME.LBX` 28
(the dialog panel, 640x480 with the panel inside) at **(15, 5)**; the five value pictures; the three switches; the two
buttons; the five value texts.

| Choice | Picture entries (value 0, 1, ...) | Top-left | Values | Settings byte written | Text (E string numbers per value) |
|---|---|---|---|---|---|
| difficulty | 4 .. 8 | (136, 124) | 5: tutor, easy, average, hard, impossible | +0xD4 = 0..4 | 545, 280, 190, 318, 328 |
| galaxy size | 9 .. 12 | (291, 124) | 4: small, medium, large, huge | +0xD6 = 0..3 | 480, 371, 360, 323 |
| galaxy age | 1 .. 3 | (446, 124) | 3: mineral rich, average, organic rich | +0xD7 = 0..2 | 377, 190, 402 |
| players | 13 .. 19 | (136, 264) | 7: 2 to 8 | +0xD5 = 2..8 | the number, a space, E string 421 |
| tech level | 20 .. 22 | (291, 264) | 3: pre-warp, average, advanced | +0xD9 = 0..2 | 429, 190, 169 |

Pictures are 65 x 65. The age pictures (entries 1..3) carry palette parts for colours 128..255 (the pictures of the other
choices use that range with whatever part is loaded: the part of the shown age picture, verified for all three).

- **Switches** (`NEWGAME.LBX` 23, 24, 25; 144 x 32 / 30 / 31; frame 0 = off, frame 1 = on, drawn over frame 0): *tactical
  combat* at (395, 264), *random events* at (395, 300), *antarans attack* at (395, 335). Defaults (fresh game): tactical
  combat **off**, random events **on**, antarans **on**. Settings bytes: tactical combat = **+0xD8 holds the inverse**
  (1 = off); random events = **+0x02** (1 = on; it was named `options_restored` in `save.md`: the byte the load takes from the
  save is the random events switch); antarans = +0xD3 (1 = on). Verified by memory diff after accept.
- **Buttons** (`NEWGAME.LBX` 26 cancel at (115, 391), 27 accept at (433, 392); 95 x 22 / 23): frame 1 (orange text) is shown
  **while the mouse button is held** on the button; let go over it, the button acts (all fields of these pages count under the pointer
  at that moment, [`input-fields.md`](input-fields.md)); a held switch shows the value it gets, and the plate with a value cycles it like
  the picture above it (*verified* 2026-12-23, English and German); cancel returns to the main menu, accept
  continues. There is no other hover look (verified: hovering shows only the pointer).
- **Texts:** font 2, colour slot 0 = 121, slots 1..7 = 123 (green), no outline; row 1 at y 214, row 2 at y 359; centred on the
  value plates (101 wide, x 119..219 / 275..375 / 431..531, centres 169 / 325 / 481) by the *ink width* (advance sum minus the
  spacing after the last glyph, 2 for font 2), integer division. The strings are E strings (`ESTRINGS.LBX`), the players text is
  the number, a space and "Players".
- **Interaction:** a **left click on a picture** (its field is 68 x 66, three columns wider and a row higher than the picture; table read again 2026-12-27) steps to the next value; after the last comes the first
  (5 clicks bring the difficulty round, players go 5, 6, 7, 8, 2, 3 ...). A right click never changes a value, it opens the
  help box ([`help-areas.md`](help-areas.md); verified for difficulty, players, age). A left click on a switch (its picture rectangle) toggles it. Nothing else reacts.
- **Written when:** the settings block changes **at accept** (verified: toggling a switch or clicking a picture does not touch
  the block before accept). Cancel writes nothing. The screen opens with the values of the block, so with those accepted last, also after Escape in the race
  list or a cancel (*verified* 2026-12-24: difficulty, size and tactical combat changed, cancelled: the old values; accepted, Escape, cancel, new game: the new ones). The block
  goes into `MOX.SET`, so the choice also outlives the program (*verified*, second start). The page has no hot key for ACCEPT (A tried).
- **Escape is CANCEL** (*verified* 2026-12-26, #1418, 1.31 English, headless): it leads to the main menu with the same fade-out of ten steps, and the changed
  difficulty was the old one when the page opened again. The field table of the page has 16 fields; the last one (5000, 5000, no picture) has the key Escape,
  none of the others has a key.
- **Animation:** none (checked 2026-12-15: 5 s at every difficulty value and 40 s at one: the picture never changes; the
  earlier note of two alternating poses was not reproduced).
- The age byte maps 0 = mineral rich, 1 = average, 2 = organic rich (verified by two reads), which the generator takes as
  `age` ([`galaxy-generator.md`](galaxy-generator.md)).

## Race selection (`RACESEL.LBX` + `RACEOPT.LBX`, base palette 9)

Reference composition `docs/tools/viewer-compositions/race-selection.txt` (verified pixel equal). Draw order: `RACEOPT.LBX`
0; the highlighted race's portrait (`RACESEL.LBX` 15 + n, 290 x 322, palette part for colours 128..255) at (54, 63); the
portrait frame (`RACESEL.LBX` 0, 300 x 333) at (48, 58); the title picture (33) at (366, 52); the 14 buttons; the two
description lines.

- **Buttons:** `RACESEL.LBX` 1 + n, n = 0..13: n 0..6 in the left column at x 351, n 7..13 in the right column at x 477,
  y = 90 + 48 * (n mod 7); 123 x 45, two frames (the highlight, which only changes the text colour, is a **delta** over frame
  0). Buttons 0..12 are the 13 premade races in the data's order (alphabetical by race name), button 13 is the custom race.
- **Highlight:** the button the pointer **entered last** is highlighted and its portrait shown; moving the pointer off the
  buttons keeps it (verified by a path through other buttons). **At first button 3** is lit, unless the pointer already stands on another one, which it often does after the click on ACCEPT
  (*verified* 2026-12-24 and 2026-12-27: clicked at (475, 403), between two buttons: 3; at (500, 403): 13). The remake looks at the pointer with the first step after the fade (`Screen::first_look`, #1654).
- **Choosing:** one click on a button (verified with the click helper = press and release) selects the race and opens the ruler
  name screen at once. The custom button opens the picture choice and the custom race screen (below).
- **Description lines** (issue #144, made; pixel equal for all 13 premade races, 2026-12-15): under the portrait, font 2 with a
  lower-right shadow (outline style 1, colour 0), glyph colour slots 0 / 1 = palette colours 120 / 124 (dark and bright green),
  the first line at **(50, 391)**, line pitch = font height + line spacing = 13, word wrap at **295** pixels (0x127 at
  0x5C190; the gap after the last letter of a line does not count: one of the German texts needs that, verified 2026-12-19). The custom button shows no text. The text
  is built from the race's 31 pick bytes and the data's own words (all in `RACESTUF.LBX`, entry numbers per language `L` = 0 English,
  1 German, 2 French, 3 Spanish, 4 Italian, 5 Polish):
  1. the stat picks **1..9 in order** (growth, food, industry, science, tax, ship defense, ship attack, ground combat, spying):
     for a value 1, 2, 3 an item = the stat's label + the amount of that value, e.g. `label` + `+25` (no space; the labels of the
     table keep their own colon or lack it, as in the data). The amounts are in our rule table (`race.stat_amount`: percent or points,
     tenths of a unit for food, industry, science and tax; a tenths amount prints without ".0");
  2. then the ability picks 10..30 that are set (name from the label table; pick 15 = rich home, value -1 = the poor home
     world's name, label 31);
  3. then the government (pick 0 / 2 = index 0..3 into the four government names).
  The items are joined with ", "; the government follows with the joining word " and " (message 24 of `KENTEXT1.LBX`, entry
  `6 * 24 + L`) when anything came before it, otherwise it stands alone. Tables: label table = `RACESTUF.LBX` entry `8 + L` (a packed
  string list without table header, index = pick number, 31 = poor home); the pick name list = entry `L` (index 37..40 =
  the four government names); the pick bytes = entry 7. The rule table `race.rules` carries the amounts.
- **Race data:** the 13 premade races' pick bytes are `RACESTUF.LBX` entry 7 (13 records of 31 signed bytes, record = race
  number). The pick byte `k` of a race is byte `+0x89F + k` of the player record, which gives the traits the galaxy generator
  reads: light gravity k 10, heavy gravity k 11, water-dweller k 12, big home k 14, minerals k 15 (-1 poor, 0 abundant, 1 rich),
  artifacts k 16, no food world k 18 (checked: the race with the large-home trait has k 14 set, the water-dweller one k 12).
  The home star names are `STARNAME.LBX` entry 0 (13 records, race number = record).

## Race picks and the custom race screen (issue #143, made; pixel equal with 4 captures, 2026-12-15)

**The 31 pick bytes of a race** (`RACESTUF.LBX` entry 7, 13 records): byte 0 = the government (2 * index of the four governments, so
0, 2, 4, 6), bytes 1..9 = nine stat groups (growth, food, industry, science, tax, ship defense, ship attack, ground combat,
spying) with 0 = normal and 1, 2, 3 = bad, good, very good; bytes 10..30 = 21 abilities (1 = has it): light gravity, heavy gravity,
water-dweller, underground, big home, rich / poor home (one byte, +1 / -1), relic home, machine-body, rock-eater,
diplomacy-malus, diplomacy-bonus, random-research, free-research, pollution-proof, trade-master, mind-reader, event-luck, all-seeing, ship-cloak, dimension-shift, war-leader. The amounts of the stat values and the costs below are in `data/rules/classic-1.31/race.rules`
(`race.stat_amount`, `race.stat_cost`, `race.government_cost`, `race.ability_cost`); their source in the data is
`RACESTUF.LBX` entry 6 (53 signed bytes + 4 padding: 9 x 3 stat costs, 4 government costs, 22 ability costs).

**Opening the screen.** The custom button of the race selection first shows the **picture choice**: the same screen with the title
`RACESEL.LBX` 29 at (367, 48), no custom button, no description lines, the custom race's portrait (`RACESEL.LBX` 28) under the
frame; a click on one of the 13 buttons picks the picture and opens the custom race screen with **that race's picks** already
taken (verified: the Human picture opens with democracy and the diplomacy-bonus ability, picks left 0, score 100 %). After the
screen's accept the ruler name and banner screens follow as for a premade race.

**Last race** (#844; verified in the running English 1.31, 2026-12-24, and read at 0x5BC74, 0x5BD97, 0x5C510): once a game was
started with a custom race the picture choice has a 14th button, `PATCH13.LBX` 1 (frame 1 = under the pointer), at the place of the custom button.
Under the pointer it shows the race's name centred on x 197 at y 42 (font 4) and its sentence below the custom portrait; a click opens the
custom race screen with its picks, name and picture. The original keeps the race in a file of 47 bytes (31 picks as amounts, the picture's race, 15 bytes of name), written when the
banner is chosen (0x5A9BA). In the sentence food of half a unit less reads "0", money "1", half a unit more "+1/2", and the poor
home is missing (static); `fix.ui.last_race_text`. Several humans get the button too, and it asks nobody whether the picture is taken: a second person can take
the race of the first one, change its picks, and both play with their own picks (*verified* 2026-12-25, hot seat: both race 5, different pick bytes; only a network game refuses, 0x5C510, read; #1046);
`fix.ui.no_last_race_button_multiplayer`. **Escape** goes back a step, also for one human (custom race screen to the race
selection, race selection to the options: seen 2026-12-24; picture choice to the race selection: read, 0x5C510, and seen 2026-12-30 with several people, without a fade, #2640). After Escape from a sheet opened through a picture the custom button of the race selection carries the last race's
label (0x5CAF8; seen). **Escape in the ruler's name box after a sheet goes back to the sheet**, with every pick and the points left as they were (*verified* 2026-12-25, #1109, 1.31 English: one weakness and one ability changed, accept, Escape; the pages are equal and so are the bytes of the
picks, 0x193694, and of the points, 0x193766); after a premade race it goes to the race selection; from the banner page it goes to the name box, which proposes a new name. The remake keeps the race in a text file of its own, `last-race.txt` beside the hall of fame; Escape goes back a step in both modes (#900, #1109, #1178).

**Layout** (palette 9 plus the colour part of `RACEOPT.LBX` 4, colours 0..159; draw order): `RACEOPT.LBX` 4 (640 x 480, the
frame) at (0, 0); `PATCH13.LBX` 0 (377 x 46, the name bar; a picture of the 1.3 patch archive) at (131, 0); the 49 option boxes
(`RACEOPT.LBX` 1 frame 0 = free to take, frame 1 = taken, `RACEOPT.LBX` 5 = not affordable, 14 x 9); the clear button
(`RACEOPT.LBX` 2, 68 x 21) at (76, 448) and the accept button (`RACEOPT.LBX` 3, 67 x 21) at (506, 448); the texts. Boxes at x 60
(stat groups 0..4), x 234 (stat groups 5..8 and the four governments) and x 422 (the 22 abilities); y = 72 + 75 * row + 13 * option
(abilities: 72 + 16 * n; governments: row 4). Headings: the pick name list's strings 4 * g (stat group g, 0..8), 36
(governments) and 41 (abilities) at (box x - 2, 50 + 75 * row), font 4 with shadow. **Option text** (font 2, shadow style 1, shadow
colour 119, black for the shaded pixels): the label at (box x + 20, y), then the leader, then the cost; the cost (a decimal number,
negative = gives picks) is right-aligned to x = 205 / 393 / 594 (by column); the leader is dots of advance 4 starting one pixel
before the label's end, one dot at x while `x + 6 <= cost x`. Text colours (palette indices) by state, shaded / body: free
145 / 149, taken 122 / 157, not affordable 137 / 145; headings 122 / 157 / 150. The name: font 4 at (258, 15), body 157. The two
counters: font 3 (shadow style 1) right-aligned to x 304 (picks left) and 453 (score, number then "%"; the percent sign sits one
pixel right of its advance), y 449; colours 122 / 157. The text strings: the pick name list = `RACESTUF.LBX` entry `L` (64 strings: 0..35
five-plus-four groups of heading and three options, 36 "governments", 37..40 the governments, 41 "special abilities", 42..63 the 22
abilities); the name field opens with the picture race's singular name (E string 645 + race number).

**Rules** (verified unless noted): picks left = 10 - the cost of everything taken; score in percent = 100 + 10 * picks left, shown
as **0 at the lowest** (picks -9 gave 10 %; deeper gave 0 %). A box is *not affordable* (empty box, dim text) when its cost is more
than the picks left (for a group option or a government: after giving back the cost of the one it would replace; for an ability its
opposite's cost, for the rock-eater also the taken food option's) and it is not taken. It looks the same when it is a penalty beyond the
limit of 10 (below), and every food option does while the rock-eater is taken (*verified* 2026-12-19, #261).
A click is **accepted regardless** of the budget (verified: picks went to -17); the original keeps the screen open with negative
picks. Stat groups and the government are choices of one: a click on another option of the group replaces it. The *clear* button takes
everything back and sets the dictatorship (picks 10, score 200 %). Pairs drop each other: rich / poor home, free-research /
random-research, machine-body / rock-eater, diplomacy-malus / -bonus (verified); low / heavy gravity (verified on the screen of the
next section but one). A second click on a taken stat option or ability drops
it (*verified*, a stat option 2026-12-24 with two options). **Accept checks and the rest** (issue #171, verified 2026-12-16): see "Custom race: checks, name and keys" below. The accept button writes the picks into the player's record, not into the settings block (0x5AE38, *static*). The two buttons have a pressed picture (frame 1), the options none
(*verified* 2026-12-23).
**Click areas** (*verified* 2026-12-19, read from the field table in memory): 10 rows from the box's top, from the box's left edge to
x 204 / 392 / 594, so there are gaps between the rows. The screen redraws only after the next
mouse event (captures right after a click showed the state before it).
The remake: `sim::CustomRace` (`sim/custom_race.hpp`, tests `tests/sim/race_test.cpp`) and `ui::CustomRaceScreen`; the premade pick
bytes of the picture are the start, the result's 31 bytes feed `sim::race_traits_from_picks` for the galaxy generator (the human's
race), the picture's race keeps the portrait and emblem.

## Custom race: checks, name and keys (issue #171, verified 2026-12-16)

Three things are refused with a **message box** (the warning box of `WARNING.LBX` 0, 331 x 191 at (154, 144), red paragraph text; a click, Enter, Escape
or F1 to F10 close it and do nothing else, a letter does nothing: *verified* 2026-12-28, #2054; the texts are messages 73, 74 and 75 of `KENTEXT.LBX`, entry `6 * n + language`); the first two refuse a **click** and
change nothing (the box shows while the screen momentarily displays the state with the click applied: the picks readout then shows the
changed number, and after the box closes the old state is back):

1. **Penalty limit** (message 74): the options that give picks back (a negative cost: in any column: stat options, the government, abilities) may
   give back **10 picks in all**. A click that would take the sum beyond 10 is refused; exactly 10 is allowed (verified: a stat penalty of
   4, one of 3 and one of 3 were taken, a fourth penalty of 3 and a penalty ability of 6 were refused). A click that does not add a penalty
   is never refused, whatever the budget (picks 23 or -9 do not matter). A refused **ability** still drops its opposite: with 8 penalty
   picks taken and the diplomacy bonus, a click on the diplomacy malus is refused and the bonus is gone afterwards (*verified* 2026-12-19).
2. **RockEaters and food** (message 73): taking the rock-eater ability **empties the food group** (a taken food bonus or penalty goes, the
   picks follow), and while it is taken a click on any food option is refused.
3. **Accept** with picks left below 0 is refused (message 75); with 0 or more it is accepted (picks left 10 and an **empty race name** are accepted too).
   Message 72 (a race already taken by another player) belongs to the network game.

**Captured 2026-12-20 (#284, 1.31 English and German, headless):** all three boxes, equal to the remake in every pixel but the pointer (penalty limit: after
the picks that give back 4, 2 and 2 a penalty ability of 6; rock-eater: ability taken, then a food option; accept: five bonus options taken, picks below 0).
Two rules explain what looked like a different dimming and different greys:
- While a box stands the screen shows the state **with the click applied**, and the original asks **every** option whether it fits under the penalty limit,
  not only the penalties: an option of cost c is closed when (penalties - c) is above 10. With a refused sum of 14 the options that cost 0 to 3 look closed
  although the picks left are 24 (in a state the player can reach otherwise the sum is at most 10, so nothing else closes).
- The box's pictures take the nearest colours of the screen palette, and the palette still holds the **portrait colours** of the picture choice from colour 128 up
  (the frame's colours 0..159 on top): the box's pure greys come from there (read from the screen palette of the running original; RACESEL.LBX 15 + race).
The lights chase round the frame; the step of a capture is found by trying all seven (`box=N` in the test's case line).

**Name field** (the bar at the top, font 4 at (258, 15)): a click on it starts editing (the text keeps its place, the typed characters are
appended; there is no select-all); a click anywhere else ends editing (typed keys then do nothing). **Enter ends it, too,** and does nothing else, wherever the
pointer is; the letters are the keys of the page again, and the next Enter is the usual click at the pointer. **Escape ends it and gives the name back that
stood there before the click;** the next Escape goes back to the race selection (*verified* 2026-12-26, English 1.31, headless: Enter with the pointer on the
field, on an empty place and on a pick, then a letter, `C` and Enter; Escape twice). A character is added while the
count is below 14 and the advance sum **including the new character** is at most **152** pixels (verified: ten of the widest letter fit,
nine of them plus five narrow letters fit; 14 narrow letters fit, a 15th does not). Backspace deletes. **Keys when the field is not being
edited:** `C` clears (like the clear button), `A` accepts (with the same checks), Escape goes back to the race selection; the other letters, the digits and Enter do nothing
(*verified* 2026-12-24, every key pressed once).

**What the name is for** (*verified* 2026-12-24, English 1.31, headless, six new games): on accept the name goes into the empire's record (+0x15, 15 bytes with the
end mark) and into `LASTRACE.RAC` at 0x20, exactly as it stands in the field: left as shown it is the picture's race, an **empty** name stays empty,
two blanks stay two blanks, a blank at the end stays. **At most 14 characters** are taken, also when the width has room for more. Taken were small and capital
letters, a digit, blank and `- . ' !`. The name then stands in the race statistics (all capitals), over the history graph and in the planet list of the
colony screen; report, audience, council, fleet panel and hall of fame print the name of the record too (their own documents). *Not examined:* those
five with a typed name, and a game of several humans. The bytes behind the end mark keep the rest of the longer name; the remake writes zeros there.
The remake hands the name on per human (`NewGameChoices::custom_name`, `NewGameStateInput::custom_race_names`, #801); it writes no `LASTRACE.RAC`.

The remake: `sim::CustomRace::click_*` return the refusal, `ui::CustomRaceScreen` shows the box (`ui::draw_warning_box`) and edits the name.

## Race picks chosen again (technology #62, issue #261, verified 2026-12-19)

An empire that gets technology #62 may add to its race **once**. For a human the screen opens among the windows after the turn
([`turn-reports.md`](turn-reports.md) section 1, check 5: player byte +0x155 = 3 and +0x8DD = 0), after the choice of the next research
field and before a leader's offer. Routines 0x5B0AA (the frame) and 0x5B649 (the screen); an AI takes its second block at once
([`turn-sequence.md`](turn-sequence.md) step 16).

**The picks in a player record** are not the values of the race table: a stat pick holds its **amount** (growth -50, 50, 100; food
-1, 2, 4 halves; ...; rule table `newgame.pick_remap`, entry 3 x pick + value). The block at +0x89F (31 bytes) is in use, a second
one at +0x8BE takes the new choice. Opening the screen copies the first block into the second, the government without its advanced
form (`& 0xE`); ACCEPT writes the choice into the second block and sets +0x8DD ("chose again"). The government in use does not
change. **The next turn** (step 4) copies the 30 picks into the first block and sets +0x8DE.

**The screen** is the sheet of the custom race screen with these differences:

- Picks left = 10 - costs **+ 4**, the score follows (100 % + 10 % a pick, lowest 0). The name bar stays empty.
- A notice box (messages 77 and 78 of `KENTEXT.LBX` in one text, CLOSE) explains it first, over the sheet.
- The clear button is only a picture. There is **no way back**: no cancel, no key; ACCEPT without a change is a choice, too.
- **Open options.** With S = the picks left when the screen opened (it does not follow later clicks):
  a stat option is open when it is a bonus at or above the owned option, or the owned penalty itself, and its price less the owned
  option's is at most S (the original looks the owned price up with the choice of the trait **before** it in the list, the government for the first one: *verified* 2026-12-24, #653,
  [`original-bugs.md`](original-bugs.md) V184); an ability when its price is at most S and it is a bonus the empire does not have or a penalty it has.
  Never: the government, the four home world abilities, an owned bonus ability. Everything else looks closed and takes no click.
  A lower bonus than the owned one opens while a higher one is taken.
- **Looks** as on the custom race screen with the picks left here; a closed option always looks closed. All four boxes of the governments
  are the empty ones, their texts are bright when affordable.
- **A second click** on a taken option drops it: a bonus falls back to the **owned** option (the penalty comes back, too); the owned
  penalty is bought off by a click on it. An owned penalty **ability** ignores a click; it goes when its opposite is taken, stays away
  when the opposite is dropped again, and a click then takes it back.
- The messages are the same (73, 74, 75). A food click beside the rock-eater is refused and still brings the **owned** food option back,
  which then counts beside the rock-eater (verified: picks 8 to 4; kept as the original has it).

*Verified* 2026-12-19 in 1.31 English and German (headless instance 94; three saves with the technology poked: none of the race's
penalties / five picks of both signs): 25 pictures (15 English, 10 German) equal in every pixel but the pointer, the whole player record
equal after ACCEPT and the picks of every empire equal after the next turn (three choices). Static only: an advanced government and a human in a network game.

The remake: `sim::PicksAgain` (`sim/picks_again.hpp`; `picks_again_possible` = the choice is one that clicks can reach), the order
`ChoosePicksAgain` ([`../design/commands.md`](../design/commands.md)), `ui::PicksAgainScreen`, opened by `race_picks_window`.

## Ruler name and banner colour (issue #142, made in the remake)

Both screens use `RACEOPT.LBX` 0 as the background (palette 9 plus its colour part for 0..127). Verified 2026-12-15 (headless
instance 13, 1.31 English): the remake's screens are pixel equal with 10 captures (3 races, cursor on and off, long text).

- **Ruler name dialog.** Draw order: the background; `INBOX.LBX` 0 (288 x 151; its palette part has the 32 colours 0..31) at
  **(177, 125)**; `INBOX.LBX` 1 (98 x 28, the accept button, 2 frames, only frame 0 is shown: **no pressed look**, verified) at
  **(273, 225)**; the title; the name; the text cursor. **The dialog colours are matched, not loaded:** the picture's 32 palette
  colours are *not* put into the screen palette (that would repaint the background); every pixel of the picture takes the
  index of the **nearest colour of the current screen palette** (squared distance of the 6-bit values, lowest index wins ties;
  verified for the dialog, the button and the text, with three different races). The screen palette is palette 9 with the colour
  part of `RACEOPT.LBX` 0 (0..127) and the **portrait colour part of the chosen race** (`RACESEL.LBX` 15 + race, 128..255), which
  stays loaded from the race screen; so the dialog's look depends on the race (a race 0 capture does not fit a race 9 palette).
- **Texts.** Title = message 26 of the message archive `KENTEXT1.LBX` (entry `6 * 26 + language`), font 4, drawn at
  `x = 320 - width / 2` (the advance sum incl. the spacing after the last glyph), y 147; colour slots 0, 1, 2 = the nearest
  screen colours of the dialog colours 10, 26 and 20. Name: font 3 at **(221, 186)**, slot 0 = the nearest colour of the 6-bit
  colour (1, 0, 0), slot 1 = the nearest of dialog colour 20. Cursor: an 8 x 1 line at `(221 + width, 196)` in that colour, blinking
  at the speed of the computer, so without a period of its own ([`animation-speeds.md`](animation-speeds.md); the remake: half a second on and off).
- **Input.** The field opens with the race's default ruler name (below). A key adds a character while the **text width before it
  is below 103 pixels** (font 3 advance sum; verified at the boundary: a text of width 102 took one more character, 103 did not;
  so about 14 characters of average width, 7 of the widest). **Backspace as the first key empties the field**, later it deletes the last character.
  Enter accepts. **Blanks at both ends go (0x13303E), and an empty name means the proposed one** (0x5D2BB, both in the player record). A click **on the
  field**, 211,179 to 313,205, accepts, while the player types and after. **A click beside it ends the typing** (also a press on the button let go beside it): letters and Enter do nothing any
  more. The accept button accepts when the mouse button is let go on it. **Escape goes back at once, without a fade: to the race selection after a ready-made race, to the race sheet after a race of one's own, whose picks are all still there** (*verified* 2026-12-25; the box is called at 0x5C799 for a
  ready-made race and by the loop round 0x5D2BB inside 0x5A3BC for one's own, #1109). Escape on the banner page leads back to this box with a newly proposed name (*verified* 2026-12-25). A right click opens help record 675 and the
  typing goes on afterwards; CTRL + Backspace empties the field at any time (*verified* 2026-12-26 here, in the home star's prompt and in the name of a save). All *verified* 2026-12-24 (0x91F14; the home star's prompt is the same routine, its field
  is 165,200 to 246,226). Classic does all this; in the Remake a click on the field sets the cursor, one beside it changes nothing, and Backspace takes one letter (#955), with CTRL all of them (#1398); cursor, marking and pasting there: [`../design/text-fields.md`](../design/text-fields.md). Both take letters (shift = upper case), digits and the space; other characters were not examined.
- **Default ruler names:** `RACENAME.LBX` has 104 records of 20 bytes = 8 names per race (record = 8 * race + k). Four fresh starts
  gave k = 1, 7, 5 and 6 for different races, and the program draws `rnd(8)` with the game's generator when the box opens (0x5D2BB, *static*; the remake draws with the seed).
- **Banner colour screen.** Draw order: the background; `RACESEL.LBX` 32 (534 x 341, with a colour part for 128..255) at **(55, 67)**;
  the eight banners = the race's emblem in 8 colours, `RACESEL.LBX` entry `34 + 8 * race + colour` (13 races x 8 = 104 pictures),
  top-left corners x 96 / 220 / 344 / 467, y 145 (colours 0..3: red, yellow, green, grey) and y 281 (colours 4..7: blue, brown,
  purple, orange); the pictures differ by one pixel in size (84, 83, 84, 85 wide / 85, 84, 85, 86). Nothing changes under the pointer
  and nothing when the button is pressed; the banner under the pointer when the mouse button is let go picks the colour and starts the galaxy. The
  chosen banner is the colour of the player's home star name on the start map (verified for green and brown).
- **After a custom race** (*verified* 2026-12-19, #235, both screens pixel equal) the picture and the 160 colours of the custom race screen (`RACEOPT.LBX` 4)
  stay, with `RACEOPT.LBX` 6 (640 x 50) at (0, 430) over its buttons and numbers: the ruler name dialog and the banner panel stand over that, not over
  `RACEOPT.LBX` 0 as for a premade race.
- The galaxy map then opens with the home star name prompt, see "Home star name prompt" below.

## Fades between screens (issue #171, verified 2026-12-16)

Measured with X screen grabs of the headless run (a new picture every change, timestamps) and the palette arithmetic of each grab
(6-bit value times k / 10, rounded down, compared over 191,000 colour values: 0 differ for every step of two fades).

- **Shape:** the whole picture fades through the palette: the **fade-out** shows the old picture with the 6-bit palette values
  multiplied by 9 / 10, 8 / 10, ... 0 / 10 (ten steps, rounded down), each step lasts **two frames of the 70 Hz screen = 28.6 ms**;
  the screen stays black while the next screen loads (0.1 s to 0.4 s, no fixed time); the **fade-in** (where there is one) shows the
  new picture at 1 / 10 ... 10 / 10, the same step length. Pointer movement and input during a fade were not examined (the remake ignores
  input during a fade).
- **Where** (grabs of every step of the flow): main menu to options: fade-out only; options cancel to the main menu: fade-out only;
  options accept to race selection: fade-out and **fade-in**; banner colour to the galaxy map: fade-out only (the map then shows at once;
  the black time is the galaxy generation); **no fade** between race selection and the ruler name dialog, the picture choice and the custom race
  screen, the custom race screen and the ruler name dialog, the ruler name dialog and the banner screen, and when the home star name
  prompt opens over the map.
- Main menu to the hall of fame and back: fade-out only, both ways; *continue* in the main menu to the galaxy map: fade-out and **fade-in**
  (*verified* 2026-12-23). A game from the load list goes the same way (*verified* 2026-12-26: 0.27 s out, 0.2 s black, 0.29 s in; the remake does it so).
- **Race selection fades in without the portrait:** the picture shows the frame, buttons and the description lines of the highlighted
  race, the portrait window is empty (the palette part of the portrait is already loaded); the portrait is drawn right after the fade.
- The remake: `Transition::fading(out, in)` and `ScreenStack::fade_level()` (10 = normal; 9 .. 0 out; 1 .. 10 in; one step 1.714 screen
  ticks), `Surface::rgb_palette(level)` for the presentation and the snapshots; the data test takes `fade=N`.

## Home star name prompt (issue #171, verified 2026-12-16, pixel equal)

**A saved game of the first turn** asks again (*verified* 2026-12-19, #235): loading a save of stardate 3500.0 opens the prompt over its map with the star's
present name; the remake does the same (`app::ask_loaded_home_star_name`).

The prompt is the ruler name dialog's pictures drawn over the galaxy map at a different place, and a popup: the map (its black
hole animation and fleet blinking) **stands still** while it is open, and the star's own label on the map does **not** change while
typing (it keeps the race's home name until accept).

- **Layout** (draw order: the map, then): `INBOX.LBX` 0 (288 x 151) at **(131, 146)**, `INBOX.LBX` 1 (the accept button; frame 1, lit, while it is held: *verified* 2026-12-24) at
  **(227, 246)**; the dialog pictures need no remapping on the map's screen palette (its colours 1..31 already are the dialog's grey ramp;
  a nearest-colour search maps every colour to itself); the title = H string 257 (`HESTRNGS.LBX` entry 0, our language's
  number), font 4, centred at x 274 (the advance sum including the last spacing, integer division), y 168; the field text font 3 at
  **(175, 207)**; the blinking cursor an 8 x 1 line at `(175 + width, 217)`. **Text colours are fixed palette indices** (verified pixel equal
  against two captures, 2026-12-16; not the ruler dialog's matched colours): title = ramp colour 12 (the shade, slot 0), 24 (slot 1) and
  19 (slots 2..7); the field text and the cursor = 12 (shade) and 24 (body).
- **The field opens with the race's home star name** (the data's `STARNAME.LBX` entry 0, race = record), cursor behind it.
- **Keys:** a character is added while the text width before it is **at most 112 pixels** (font 3 advance sum) and the text has fewer
  than **14 characters** (verified at the boundary with `w` (advance 14): nine fit; seven `w` plus three `j` fit (113 pixels) and a
  fourth `j` does not; 14 `i` fit, a 15th does not). Typing must be slow in the headless run (one key every 150 ms): faster bursts
  lose keys. Backspace deletes. The ruler name dialog's limit (width below 103) is not the same rule.
- The remake: `ui::HomeStarPromptScreen` pushed by the new-game map at its first tick; accept renames the player's own home star on the
  map.
- **Enter, Escape, empty name (verified 2026-12-16, issue #181, original 1.31 English, headless):** Enter (or the accept button) with a
  name closes the prompt and renames the label. Enter with an **empty name or one of spaces only** (three Backspaces, two spaces,
  Enter) closes the prompt and the home star **keeps its old name** (label unchanged). **Escape** closes the prompt without renaming
  (a typed character is discarded). The remake does the same (`HomeStarPromptScreen`, unit test). A click outside the dialog: see "Ruler name dialog".

## Starting the galaxy

After the banner the game seeds the generator (see [`galaxy-generator.md`](galaxy-generator.md) "Order of the random draws"):
settings block (difficulty, size, age, players, tech level and the switches) + the players' races + the galaxy seed. The AI
empires' races are drawn by the game from its start-up random stream **after the leader set-up draws**; the draw, the race
customisation of the hard levels, banners, ruler names and the start fleets are in [`new-game-sim.md`](new-game-sim.md) (the
remake runs the same draws, `sim::new_game_start`, and takes the home world traits of every player from the resulting pick bytes).

The galaxy map then opens with the **home star name prompt** (text field with the race's home name, ACCEPT at about (277, 259))
over the map; after accept the map shows the stardate and the panel readouts. At the start only the player's own home star shows
its name (in the empire's colour, banner 0 = red); every other star is unnamed; nothing else is explored. A small fleet icon
sits at the home star in the empire's colour (the start fleet, drawn with the fleet icons of the map, pixel equal in two captures;
the number of ships is not modelled), and the black holes animate.

**Black hole animation** (issue #144, verified with grabs of one and of three holes): the pictures `BUFFER0.LBX` 184 + step
have **16 frames, every frame a whole picture** (drawn instead of the one before, not as a delta); the frame counter runs 0..15
and wraps, one step every 0.1117 s (about 9.1 a second: every second timer tick), and **each black hole runs one frame ahead of the
one before it in the star table** (three holes showed counters n, n + 1, n + 2 for the stars 9, 31, 43). The animation stands
still while the home star name prompt is open. The remake: `MapViewport::black_hole_frame` (screen clock: 91 frames per 600
ticks), the draw adds the hole's ordinal.

**Verification of the start map** (headless instance 13, seed poked into the original's seed variable before the new game):

| Seed | Settings | Races (human first) | Result |
|---|---|---|---|
| 0x13572468 | medium, average age, 5 players, tutor, pre-set race 5 | 5, 9, 0, 2, 3 | 304,976 pixels equal, 2,224 ignored (pointer, panel readouts, black hole, fleet icon), 0 differ |
| 0x2468ACE0 | large, organic rich, 2 players, hard, race 9 | 9, 1 | 304,094 equal, 3,106 ignored (the same kinds, three black holes, three nebulae drawn equal), 0 differ |

The new-game galaxy view is `sim::new_game_galaxy_view`; the C++ generator draws the same stars, names, black holes and nebulae
as the original for both runs.

## Verification (data-gated test `tests/ui/new_game_data_test.cpp`)

`OPENMOO2_NEWGAME_CASES` names a local file with one capture per line; 14 captures from 2026-12-15 (1.31 English, headless
DOSBox Staging) are pixel equal (0 differ; only the pointer, the credit roll and the panel readouts of the map are ignored; the
description lines, the black holes and the fleet icon are compared since #144): main menu
(normal, hover over new game, hover over multi player), options (default; difficulty 1; difficulty 0 with 2 players; cancel
pressed; difficulty 4 + huge + organic rich + 8 players + pre-warp + tactical on + random events off + antarans off; difficulty
4 + small + mineral rich + the same others), race selection (3 highlights: 6, 9, 0), and the two start maps above.

**Added 2026-12-16 (issue #171, 1.31 English, pixel equal, 0 differ; pointer, panel readouts and black holes ignored):** the home star
prompt over both start maps (seeds as above; the field shows the race's home name, with and without the cursor), the options screen
fading out at levels 0, 1, 3, 6, 9 and 10 (the CANCEL button's hover highlight ignored) and the race selection fading in (levels 2, 6, 10,
without the portrait). The warning boxes were compared on 2026-12-20 (#284, above); the name field's click area is 151 x 15 at (248, 15) ([`input-fields.md`](input-fields.md)).

## Open points

- The fade for the very first appearance of the menu after the intro.
