# The new-game flow: main menu, options, race selection, start of a galaxy (issue #135)

Status 2026-12-15. Method: headless DOSBox Staging 0.83.1 with the 1.31 English install (instance 13): screenshots at every
step (raw 640x480 captures), memory reads of the settings block before and after each step, template matching of the
picture entries against the captures, and the C++ screens compared pixel for pixel with the captures (see
"Verification"). Everything below is *verified* unless it says *hypothesis* or *not examined*. The flow:

```
main menu -> new game options -> race selection -> ruler name -> banner colour -> (galaxy generation)
          -> galaxy map with the home star name prompt -> galaxy map
```

The docs name no race, option or star texts (the screens take every text from the player's data); texts are referred to by
the number of the string table that holds them. All positions are screen pixels (640x480); "frame" is the frame of a
picture entry (frame 1 of the button pictures is a delta that is drawn over frame 0).

## Main menu (`MAINMENU.LBX`, base palette 5)

Draw order (verified, 307,200 / 307,200 pixels equal): entry 1 (640x480, palette part for all 256 colours), entry 0 frames
0 to 49 (the title animation: frame 0 is the only full frame, the other 49 are deltas; the menu shows the last), the six
buttons, the version text. The reference composition is `docs/tools/viewer-compositions/main-menu.txt`.

| Button | x | y | Entries (normal / highlighted / greyed) | Size |
|---|---|---|---|---|
| continue | 415 | 172 | 3 / 4 / 5 | 153 x 23 |
| load game | 415 | 195 | 6 / 7 / 8 | 153 x 22 |
| new game | 415 | 217 | 9 / 10 / 11 | 153 x 23 |
| multi player | 415 | 240 | 12 / 13 / 14 | 153 x 22 |
| hall of fame | 415 | 262 | 15 / 16 / 17 | 153 x 23 |
| quit game | 415 | 285 | 18 / 19 / 20 | 153 x 22 |

- **Greyed:** in the 1.31 install without any saved game *continue* and *load game* are greyed (entries 5, 8: these two
  pictures sit in the capture); the other four are normal. *Hypothesis:* the first two are greyed exactly when no save
  file exists; not tested with saves in this task.
- **Highlight:** the button under the pointer shows its second entry (verified for new game and multi player). Pressed
  look: not examined (the remake uses the highlighted picture).
- **Version text:** font 1, colours slot 0 = 208, slot 1 = 215, at (492, 433), the text of the edition's version.
- **Idle credits:** after a few seconds without input a credit roll starts in the lower left (x 60..290, y 315..430,
  game text). Not drawn by the remake.
- **Pointer:** the normal pointer (palette 5's cursor 1).
- New game opens the options screen; quit game ends the program. The other buttons were not clicked.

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
  **while the mouse button is held** on the button; released on it, the button acts; cancel returns to the main menu, accept
  continues. There is no other hover look (verified: hovering shows only the pointer).
- **Texts:** font 2, colour slot 0 = 121, slots 1..7 = 123 (green), no outline; row 1 at y 214, row 2 at y 359; centred on the
  value plates (101 wide, x 119..219 / 275..375 / 431..531, centres 169 / 325 / 481) by the *ink width* (advance sum minus the
  spacing after the last glyph, 2 for font 2), integer division. The strings are E strings (`ESTRINGS.LBX`), the players text is
  the number, a space and "Players".
- **Interaction:** a **left click on a picture** (the 65 x 65 area) steps to the next value; after the last comes the first
  (5 clicks bring the difficulty round, players go 5, 6, 7, 8, 2, 3 ...). Right clicks do nothing (verified for difficulty,
  players, age). A left click on a switch (its picture rectangle) toggles it. Nothing else reacts.
- **Written when:** the settings block changes **at accept** (verified: toggling a switch or clicking a picture does not touch
  the block before accept). Cancel writes nothing. *Hypothesis:* the values the screen opens with are the last ones used in
  the same run (not tested beyond a fresh start, which shows the defaults above).
- **Animation:** the difficulty picture shows two poses (a held gadget) that alternate over time: not drawn (the remake shows
  the stored pose).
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
  buttons keeps it (verified by a path through other buttons). *Hypothesis:* the first highlight of a fresh game is button 6
  (seen twice after fresh starts; another capture of an earlier session showed 3).
- **Choosing:** one click on a button (verified with the click helper = press and release) selects the race and opens the ruler
  name screen at once. The custom button opens the custom race screen: **not examined** (issue below).
- **Description lines:** two lines under the portrait (font 2, shadowed, around (50, 390)) list the race's strengths as game text
  built from the race's pick bytes. Not drawn by the remake (needs the pick text composer; the comparison ignores the
  rectangle x 50..340, y 388..420).
- **Race data:** the 13 premade races' pick bytes are `RACESTUF.LBX` entry 7 (13 records of 31 signed bytes, record = race
  number). The pick byte `k` of a race is byte `+0x89F + k` of the player record, which gives the traits the galaxy generator
  reads: low gravity k 10, high gravity k 11, aquatic k 12, large home world k 14, minerals k 15 (-1 poor, 0 abundant, 1 rich),
  artifacts k 16, no food world k 18 (checked: the race with the large-home trait has k 14 set, the aquatic one k 12).
  The home star names are `STARNAME.LBX` entry 0 (13 records, race number = record).

## Ruler name and banner colour (not made in the remake)

- **Ruler name:** a dialog (about 288 x 154 at x 178, y 125) over `RACEOPT.LBX` 0 with the prompt text, a text field
  holding the race's default ruler name with a text cursor, and an ACCEPT button at about (322, 238). The background is
  `RACEOPT.LBX` 0 with palette 9 (**pixel equal outside the dialog**, 256,800 pixels equal, 0 differ). The dialog picture is
  `INBOX.LBX` 0 (288 x 151, two frames) at x 177, y 125 by 98 % of its pixels, but its colours do not equal any palette we
  tried (its own palette part, which would also change the background, is evidently not applied as is): **open**.
- **Default ruler names:** `RACENAME.LBX` has 104 records of 20 bytes = 8 names per race (record = 8 * race + k); the
  default name is one of the eight (two races showed k = 1 and k = 7: *hypothesis:* drawn at random).
- **Banner colour:** a panel (`RACESEL.LBX` 32, 534 x 341) with a heading and eight banners in two rows of four (red, yellow,
  green, grey / blue, brown, purple, orange by their colours); a click on one picks it. The first banner is at about (137, 190).
  Positions and palette not examined further.
- The remake takes the first banner colour and the race's first default ruler name until these two screens are made.

## Starting the galaxy

After the banner the game seeds the generator (see [`galaxy-generator.md`](galaxy-generator.md) "Order of the random draws"):
settings block (difficulty, size, age, players, tech level and the switches) + the players' races + the galaxy seed. The AI
empires' races are drawn by the game from its start-up random stream **after the leader set-up draws**; the draw, the race
customisation of the hard levels, banners, ruler names and the start fleets are in [`new-game-sim.md`](new-game-sim.md) (the
remake runs the same draws, `sim::new_game_start`, and takes the home world traits of every player from the resulting pick bytes).

The galaxy map then opens with the **home star name prompt** (text field with the race's home name, ACCEPT at about (277, 259))
over the map; after accept the map shows the stardate and the panel readouts. At the start only the player's own home star shows
its name (in the empire's colour, banner 0 = red); every other star is unnamed; nothing else is explored. A small fleet icon
sits at the home star (the start ships, [`new-game-sim.md`](new-game-sim.md)), and the black holes animate.

**Verification of the start map** (headless instance 13, seed poked into the original's seed variable before the new game):

| Seed | Settings | Races (human first) | Result |
|---|---|---|---|
| 0x13572468 | medium, average age, 5 players, tutor, pre-set race 5 | 5, 9, 0, 2, 3 | 304,976 pixels equal, 2,224 ignored (pointer, panel readouts, black hole, fleet icon), 0 differ |
| 0x2468ACE0 | large, organic rich, 2 players, hard, race 9 | 9, 1 | 304,094 equal, 3,106 ignored (the same kinds, three black holes, three nebulae drawn equal), 0 differ |

The new-game galaxy view is `sim::new_game_galaxy_view`; the C++ generator draws the same stars, names, black holes and nebulae
as the original for both runs.

## Verification (data-gated test `tests/ui/new_game_data_test.cpp`)

`OPENMOO2_NEWGAME_CASES` names a local file with one capture per line; 14 captures from 2026-12-15 (1.31 English, headless
DOSBox Staging) are pixel equal (0 differ; only the pointer, the credit roll and the description lines are ignored): main menu
(normal, hover over new game, hover over multi player), options (default; difficulty 1; difficulty 0 with 2 players; cancel
pressed; difficulty 4 + huge + organic rich + 8 players + pre-warp + tactical on + random events off + antarans off; difficulty
4 + small + mineral rich + the same others), race selection (3 highlights: 6, 9, 0), and the two start maps above.

## Open points

- Ruler name and banner screens (above), the custom race screen, the race description lines, the idle credits, the title
  animation, the difficulty picture animation, the menu's pressed look, what enables continue / load game, whether the options
  screen keeps its last values between games (and in which file), the first highlight of the race screen.
  (The AI races' draw and the initial fleets are done: [`new-game-sim.md`](new-game-sim.md).)
- Keyboard use (Escape, Enter, hot keys) of these screens was not examined; the remake adds none.
