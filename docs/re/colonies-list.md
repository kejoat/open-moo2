# The colonies list screen: rows, sorting, scrolling, texts

Status 2026-12-19 (issues #114, #251). How the 1.31 original builds its colonies list (screen id 0x14 of the screen
dispatcher), in own words with own names (`labels.csv`). Sources: static reading of the 1.31 EXE in Ghidra (a private
copy of the shared project) and headless DOSBox Staging 0.83.1 captures of the English 1.31 install (instance ids 15 and
16), compared pixel for pixel with the remake. Sibling screens: [`colony-screen.md`](colony-screen.md) (the screen a row
opens), [`galaxy-map.md`](galaxy-map.md). Pictures: [`formats/lbx-images.md`](formats/lbx-images.md); texts:
[`formats/lbx-text.md`](formats/lbx-text.md), [`formats/lbx-fonts.md`](formats/lbx-fonts.md). No game data and no game
texts here: texts are given as string-table numbers and formats are described by their fields.

**Marks:** *verified* = reproduced against a raw capture (every pixel of the region equal, see "Verification");
*static* = read in the code, not compared with a capture; *hypothesis* = a guess.

## Opening and leaving

- The list is screen 0x14. From the galaxy map it opens with a left click on the COLONIES button of the bottom bar (the
  button is part of the frame picture; the button rectangle used by the remake, x 6..81, y 428..473, is read from
  captures: the original's mouse field of the main screen was not examined) *verified* (opening and RETURN).
  On entry the screen remembers the screen it came from (the map, 0) and RETURN goes back there. A click on a row's
  name opens the colony screen of that colony (return screen = the list), RETURN there goes back to the list
  (*verified*, `colony-screen.md` "From the colony list").
- The sort order and the scroll position are screen variables, not save fields. The screen changes the game by BUY and by
  the colonists it moves ("Moving colonists").
- The screen's own variables survive the screen being left: the first visible row (`first`) stays, but goes to 0 when the tenth row would be
  empty ("Scroll position" below, *verified* 2026-12-19).

## Which colonies, in which order

- **The list** = every colony slot (in slot order) whose owner is the current player and whose byte +6 is 0 (outposts
  have +6 non-zero), at most 250 entries, the rest filled with "none". *Verified* with a save of 13 colonies of the
  current player plus one outpost of the current player (not listed).
- **Sorting** is a 250 x 250 bubble pass, so it is stable, and it **sorts the list as it is**: equal keys keep the
  order the previous sort left (the list is built in slot order and sorted once on entry, by name in the beginning, so
  after pressing "population" ties appear in name order). **The chosen order stays while the program runs**: every entry, also
  the way back from a colony or its build screen, builds the list in slot order and sorts it once by the order chosen last, with
  the numbers of that moment, so ties are then in slot order (0xC4562 calls build and sort, nothing sets the index back; *verified*
  2026-12-23, #235: after "industry" on one turn the clicks of later turns met the rows in that order). The sort index is one of 7 buttons (0 name, 1 population, 2 food,
  3 industry, 4 science, 5 producing, 6 BC), 0 at the start; hotkeys `n p f i s r b`. *Verified* for all seven orders
  (capture after each hotkey, the keys below).

| Index | Key (colony record) | Direction |
|---|---|---|
| 0 | the name text (case blind compare, `stricmp`) | ascending |
| 1 | population byte +0x0A | descending |
| 2 | food sum s16 +0xE7 | descending |
| 3 | industry sum s16 +0xE9 | descending |
| 4 | research sum s16 +0xEB | descending |
| 6 | BC sum s16 +0xED | descending |
| 5 | 1) item kind of the queue head (see below) descending, 2) the item's name (`strcmp`, case sensitive) descending, 3) turns to completion ascending | |

  Item kind of a queue code `q` (queue slot 0, s16 at +0x115): `q <= -100` (a ship record) 10000 + the ship's byte
  +0x10; `q = -15` 9999; `1 <= q <= 48` (a building) the low 16 bits of the building's base cost + 10 (the original
  reads the cost field there; hypothesis that this was meant to be a type); `q` in {-1, -4, -5, -6, -7} -1; `q` in
  {-2, -3, -10} -2; every other code 0.
- **Name** of a colony: the star's name, a space and a roman numeral. The numeral is the planet's place among the star's
  planets: the number of occupied orbit slots (star +0x4A + 2s, 0xFFFF = empty) up to and including the planet's own,
  1 = I ... 5 = V. *Verified* for 10 rows (planets in orbits 0..4 with gaps give "III" for orbit 4 of a star whose first
  two slots are empty).

## Layout and pictures (all verified, Classic 640 x 480)

Picture entries of `COLSUM.LBX` (22 entries): 0 the background (640 x 480, **carries all 256 colours of the screen
palette**, applied when it is drawn; there is no base palette), 1 RETURN (85 x 26, 2 frames), 2 and 3 the scroll arrows (10 x 20
and 11 x 22), 4..10 the seven sort buttons (50, 78, 42, 63, 66, 86, 36 wide, 24 high; frame 0 normal, frame 1 the
selected one), 11..20 the ten BUY buttons (19 wide, 28..31 high), 21 a 1 x 1 picture.

Drawing order of a full pass: clear to 0, the background at (0,0) (it holds the column headings, the panels, the dimmed
BUY buttons and a starfield in the map box), then the rows, the BUY buttons that can be used, the scan text and icon
rows of the selected colony, the readout, the scroll thumb, the buttons.

| Part | Position | Notes |
|---|---|---|
| Rows | row `r` (0..9) at y = 38 + 31 r (text and icons), mouse field y = 35 + 31 r .. 65 + 31 r | |
| Pop icons | columns start x = 101 (farmers), 236 (workers), 378 (scientists); y as the row | `RACEICON.LBX` entry `race * 13 + 2 * job + 1` (28 x 28, a conquered pop `race * 13 + 12`), employed pops only, the same pop order as the colony screen; pitch = min(30, (next column start - 10 - start - 10) / count): 4 icons in the first column give 28 (115 / 4) |
| Name | box x 12, y = row y, width 89, height 23, font 2, vertically centred | see "Texts" |
| Queue text | box x 512, y = row y, width 85, height 22 | squeezed (see "Texts"): font 2 on one line, font 1 without outline on two |
| BUY button | `COLSUM.LBX` 11 + r at x 599, y = 35, 65, 96, 128, 159, 190, 221, 251, 283, 314 | drawn only for a colony whose item can be bought (below); otherwise the background shows the dimmed one |
| Scroll arrows | up (619, 15), down (619, 316) | |
| Scroll thumb | only with 10 or more colonies: x 621..626, y from `first * 271 / n + 40` to `(first + 10) * 271 / n + 40` | filled 0xE5, top and left edge 0xE6, right and bottom edge 0xE4, plus four corner dots of colour 0x50 at (621,40), (626,40), (621,311), (626,311) |
| Sort buttons | y 446, x = 89, 140, 219, 262, 326, 393, 480 | the selected one frame 1 |
| RETURN | (531, 445) frame 0 | |

**Scroll position.** `first` is derived from a slider value (0 = bottom): with `n` >= 10 colonies the list opens at
`first = n - 10`, so the **end of the sorted list is shown, thumb at the bottom** (verified: 13 colonies show the
4th to the 13th); with fewer than 10, `first = 0`. **The slider is never set back while the program runs**: the list opens again where it was left,
and the box with the colonies on the colony screen (six rows) shares it, each counting the rows below its window, cut to what its own length allows;
a list that fits its window sets it back to the end (*verified* 2026-12-19, #264). The up arrow does `first = max(first - 1, 0)`, the down arrow
`first + 1` while another colony follows the last visible row; the hotkeys are `+` (up) and `-` (down), *verified* with
captures (two `+` at the top change nothing, one `-` gives `first = 1`, the thumb moves with it), and clicks on the arrows
do the same (*verified* 2026-12-19). Choosing a sort order sets `first = 0` (verified).

**Clicks and dragging** (#275, *verified* 2026-12-19): while the left button is held over the field (621, 40), 6 x 272, the value is
`(311 - y) * n / 271` rows below the window, so `first = n - 10 - value`, kept within 0 .. n - 10: the thumb's **lower end** follows the
pointer, one row at a time, and a click anywhere on the bar jumps there. No row reacts meanwhile. The box with the colonies on the colony
screen works the same way (field (449, 75), 15 x 165, height 164, six rows), and so does the list of ships to refit
([`build-screen.md`](build-screen.md)). The other kind of bar: [`planets-list.md`](planets-list.md) "Scroll bar".

Which colony is *selected* (below) is independent of `first`.

## Selected colony

A variable holds the **selected colony** (`selected`). On entry (0xC4562) it is the row at which the window began when a list with colonies was left last. The first time
since the program started that is the first of the sorted list, which a list scrolled to its end does not show; when a window from there would pass the end of the
list, it is the first of all, too. That holds every time the screen opens, also when the build screen or a colony's screen closes (*verified* 2026-12-27 with 13 colonies,
selected colony and window read from memory, #1754): **the first line in sight is lit, not the colony one comes from**. Then the pointer counts at once: when it rests on a
row, that one is lit. Classic does the same; the Remake comes back with the colony that was visited.
Moving the pointer over a row's name, pop icons, queue text or BUY button selects that row's colony (*verified*).

| Click in row `r` | Field | What happens |
|---|---|---|
| name | x 12..101, y 35 + 31 r .. 65 + 31 r | opens the colony screen; with colonists in hand: sends them there, they keep their job |
| pop icon | the three job columns x 101..234, 236..376, 378..510, y 34 + 31 r .. 64 + 31 r | picks colonists up; with colonists in hand: puts them down in this job |
| queue text | x 512..597, y as the name | opens the build screen (screen 0x19); colonists in hand go back |
| BUY | the place of the row's button, whether it is drawn or not (from x 599, y 35, 65, 96, 128, 159, 190, 221, 251, 283, 314) | buys ([`build-queue.md`](build-queue.md)) |

All ten rows react, also when the list is scrolled or sorted (*verified*). The fields are *verified* again 2026-12-29 from the table in the running game (#2424): in a job column the line of
pixels between two rows belongs to the lower one, for pointing and for clicks, and between the columns (x 235, 377, 511, 598) nothing is pointed at. The Remake takes a whole row there.

**Right click: help boxes** (*verified*). The screen sets a list of 22 help areas (records 513..533 and 500, the last area is the
whole screen): [`help-areas.md`](help-areas.md), also for the look of the box.

**Never reached in the original** (*static*, tried live): the routine that shows a planet summary (picture and description
at (229,135)) on a right click of a name, because the help region takes the click first, and the star fields of the small
map, which react to neither hover nor click. Its food, industry and research per colonist are the colony's bytes +0xDD to +0xDF, which hold the
planet, buildings and technologies, but no race; the Remake counts the viewer's race with `fix.ui.planet_numbers` (#1705). Classic does the same as the original; the Remake offers both
([`../design/comfort-features.md`](../design/comfort-features.md)).

## Moving colonists (*verified* unless marked)

- **Pick up** as on the colony screen ([`colony-jobs.md`](colony-jobs.md)): the colonist under the pointer and the identical
  ones after it. They leave the row; the pointer carries their icons, 20 pixels apart, at (pointer x + 5 + 20 i, y - 10), and
  a 5 x 5 arrow (`COLONY2.LBX` 52). The colony and the empire's readout are recalculated at once. Natives get a notice instead; androids are
  picked up and refused where they shall change their job ([`colony-jobs.md`](colony-jobs.md)).
- **Put down** in a job cell of the same colony = the job change of the colony screen; in another row = sending
  ([`colony-jobs.md`](colony-jobs.md) "Sending colonists to another colony").
- **Line on the small map** while colonists are in hand and the pointer is over another star's colony: from star to star,
  the colours 0xE8 0xE9 0xEA 0xEB 0xEA 0xE9 run along it. The original's table has two more entries that it never sets
  (two bytes of the stack); the remake repeats the six.
- **Under a box** the icons in hand stay drawn when it is a question and the colonists were put on a job cell; not when they were put on a name, and under no refusal, with or without a title,
  also one that follows a question (*verified* 2026-12-28, prepared saves, #2126). Under a question the lines are drawn once more over them: where they were put down on people of the line, these cover
  them; the arrow of the hand stays there with them (*verified* 2026-12-28, five questions; a sixth had none, the mouse had not been drawn there yet). Classic does the same, in the Remake they lie on top.
- **Under the box about the departure** (*verified* 2026-12-27, four cases, #1755): the rows are new already, but the empire's six figures are the old ones until the box is
  closed (0xB9E94 adds the empire up only then), and colonists put on a job cell still hang where they were let go. On a job cell the original does not clear the screen: it draws the new lines over the
  old ones, so a line whose icons moved together shows both, and so do the production icons and the growth (*verified* in a recorded game; Classic does the same, the Remake draws the new ones alone). After a question (a journey, no room) the screen
  was drawn anew: new figures, no icons. The line on the small map stays in both cases. Classic does the same; in the Remake all is new at once.
- **The refusals seen** (*verified* 2026-12-28, English 1.31, #2102, twelve prepared saves, window and saved game equal): the own star blockaded, closed by event 25 or the plague (both the notice without a
  reason), 25 on their way, no freighters, freighters for one of two, the last colonist, conquered people. No refusal: the goal closed, with the plague, or blockaded (a line more in the report).
- **Leaving with colonists in hand** (*verified* by saves, 2026-12-23, #235): RETURN, Escape and a click on a building
  entry put the colonists back to work, but **do not calculate the colony again** (0xB9A8C only sets the "employed" bits). The
  colony's stored sums and the empire's (food, research, income) stay without their work until the next calculation; a
  save made before that holds them. **The end of the turn uses them, too** (growth and starvation come before the first calculation; the
  recorded turns that began with such sums are equal). **So people starve who have enough to eat** (*verified (oracle)* 2026-12-24, #920): a colony of 24 with all
  colonists taken in hand and put back has the growth -1077 instead of +73 and loses one of them in the turn; calculated anew it loses nobody. A race that lives half on
  industry gets -327, one that needs no food nothing. The build screen of the colony calculates it anew in every pass (0xB2542 calls 0xBB1A6; *verified* 2026-12-23: five
  workers put back, the build screen opened and left, TURN: no starvation), and so does another order for the colony. The option `fix.ui.list_put_back` calculates at
  once (recommended); preset "None" leaves the sums as the original does.
- Hovering a pop icon without colonists in hand tints the icon with a pulse of about 0.3 s per step (blend class 2).

## Texts

All texts are formatted with printf-style formats of the E string table (`ESTRINGS.LBX`, entry 0, string numbers
below; the formats come from the player's data) and printed by the **paragraph printer**: [`formats/lbx-fonts.md`](formats/lbx-fonts.md)
"Control codes", plus the codes found here: **code 27 followed by a digit** selects colour set 0, 1 or 2 for the text
that follows; **code 26 followed by a digit** is an alignment switch (0 = left, 1 = right: the following text of the line
ends at the right edge of the box). Lines break at spaces and at newline codes. A line is laid out by pen position:
a glyph fits when `pen + glyph width <= width`; after it the pen moves by `width + horizontal spacing`.

**Colour sets** (palette indices, from the EXE's colour tables, slots 0..2, the rest 0): set 0 `F5 FD FC`; set 0 of the
*selected* colony `F4 85 84`; set 1 (highlight) `E4 E5 E5`; set 2 (special, used for "bad" values and the blockade)
`EC EE ED`, selected `EC EF EE`. Fonts: font 2 (height 12, horizontal spacing 2, vertical 1) for names, queue texts and
the readout, font 1 (9, 1, 2) for the scan text; shadow style 1, outline colour 0x50 (black). Line feed = font
height + vertical spacing.

**Squeeze printer** (the printer of the names and queue texts): the paragraph is laid out; while it is **taller than
the box** it first reduces the horizontal spacing down to 2, then takes the next smaller font **with the outline switched
off**, and repeats (the original also shrinks the space width down to a per-font limit; not modelled: it only
matters when narrower spaces would make a line fit). The result is drawn at the box's x and y; the **vertically
centred** variant (names) adds `(box height - paragraph height) / 2` (integer) to y. The paragraph height is
`line feed * (lines - 1) + glyph height` (verified: two lines of font 1 in the 23-high name box start 1 pixel below the
top, one line of font 2 starts 5 below). The colour set of a switch stays on the following lines (the blockade line
of a name is red as well). Verified: one line of font 2 in the
22-high queue box is drawn as it is, two lines of font 2 (26 high) become two lines of font 1 (pitch 11, x unchanged, no outline).

| Text | Source |
|---|---|
| Name | format 0x51 (three string slots): slot 1 empty or, for a **blockaded** colony (star byte +0x2A has the current player's bit), code 27 + 2; slot 2 the name; slot 3 empty or string 0x86 (a newline and a word). A colony with a running event shows under its name, in the place of the blockade, a hyphen and the event's short word, red for a bad and blue for a good one (*verified* 2026-12-24, #920: kinds 2, 16, 17, 24 and 25 together; the first that applies in the order 2, 16, 17, 25, 14, 24) |
| Queue text | name = the item's name: building ids 1..48 = **tech name table entry 295 + id** (`TECHNAME.LBX` entry 0 = English; entries 0..82 are the technology names, 83..294 the application names, 295.. the 49 building names); special items by code -2 -3 -4 -5 -6 -7 -8 -10 -11 -12 -13 -15 -16 -17 = E strings 0x21D, 0x142, 0xB0, 0xB2, 0xB1, 0x1EC, 0x1BD, 0x88, 0x21E, 0xE6, 0xFA, 0x12D, 0x10F, 0x195 (-1, -9 and 0 empty); ship items (-100 and below) the ship record's name, a ship in **refit** (its record has mode 4) E 0x1BD, a blank and the ship's name (#273, *verified* in English and German; two lines, so in font 1); designs (-50 .. -99) the name at player +0x326 + 99 (-50 - q). Turns `t` as below. With **byte +0x129 clear**: `t` in 1..9999: format 0x27 (name, t), else format 0x46 (name). With it **set**: `t` valid: format 0x5C (colour set 1, colour set 0, name, t), else 0x5D (set 1, set 0, name). An empty queue slot (-1) shows nothing unless +0x129 is set; then the word is printed in **font 1 with its outline and in colour set 0, the colour switches have no effect** (captured; the reason is not known, the remake special-cases it) |
| Scan text (selected colony, box at the left of the bottom bar, x 13, y 354, width 80, max height 88, font 1) | format 0x4A with: red = set 2 when the growth is negative else empty, size word, climate word, gravity word, mineral word, population (+0x0A), maximum population, red again, growth, set 0. Words are E strings: size (planet +5) 683, 480, 371, 360, 323; climate (colony +0xE2, planet type) 539, 719, 720, 721, 722, 399, 501, 184, 723, 303; gravity (planet +6) 687, 688, 689; mineral (planet +0xA) 684, 423, 685, 450, 686. Growth = sum of the ten s16 at colony +0xC8. Maximum population = the planet's limit for the viewer's race (`economy.md`) |
| Readout (x 520, y 354, width 104, font 2, line feed 13, no squeeze) | six lines, each "alignment 0, label, alignment 1, value": reserve (player s32 +0x32, format 0x76), net income (s16 +0xB2, 0x6A; the code puts set 2 in front of a negative value, but the line and those below it keep their colour, seen at -10 on 2026-12-19; printed with a sign), population (+0xA6, 0x72), freighters (+0x38, 0x67), food (+0xB0, 0x66, with a sign), research (+0xAC, 0x75). The right-aligned value ends one pixel right of the box (x + width + 1) |
| Sort hotkeys | string numbers 0x180, 0x1B4... give `n p f i s r b` for the seven buttons (the letters of the English table) |

## Turns and BUY

- **Turns** to complete the queue head: `cost` = the item's cost (as the economy's product cost, `economy.md`; an s16),
  `progress` = s16 +0x125, `net` = s16 +0xE9 minus byte +0xF0. If `progress < cost`: no net industry (`net < 1`) means
  "never" (10000), else `ceil((cost - progress) / net)`, at least 1; otherwise 1. A colony whose u16 +0x12C (BC paid
  this turn) is non-zero shows 1. The text shows the count for 1..9999 only. So also for a building bought cheaper than
  it costs now (the building it replaces was sold since), which the turn does not finish; with
  `fix.colony.bought_item_locked` the remake counts `progress` + the paid production against the cost instead (#2027).
  Remake only: the list tells counts of 10000 and more (possible with a rules mod) and sorts a colony that gets
  nowhere behind them (#2205). With `fix.ui.build_time` a colony at a production blackout shows no turns, also with a
  bought item (#2204).
- **BUY** is usable when the item is buyable (codes -38, -37, -3, -2 and -1 are not), the cost to buy is above 0 and
  not more than the treasury, +0x12C is 0 and the star has no blockade bit of the viewer (*verified* 2026-12-24, #920: with 5,000 BC the rows of trade goods, housing, an empty queue and of the
  blockaded star have a field without a button). A colony whose +0x12C is non-zero
  shows the **locked frame** of the button picture (frame 1, a blue glow), *verified*; a usable one shows frame 0, *verified*. **Cost to buy** with `p` = progress, `c` = cost:
  `c <= p` costs 0; `p >= c / 2`: 2 (c - p); else 2 (c - c/2) plus 5 (c/2 - p) for `p >= c/10`, or 5 (c/2 - c/10) plus
  10 (c/10 - p) below that. Verified with a colony whose item cost 60 and progress 45 (cost to buy 30, treasury 62).

## Bottom bar

- **Icon rows** (selected colony): the same slots as the colony screen's production rows
  ([`colony-screen.md`](colony-screen.md) "Production rows"), drawn with the small pictures `COLONY2.LBX` 27 + n (n the
  big picture's number: 0..3 units, 4..7 tens, 8..11 / 12..15 shipped-in) at x = 106 + pitch * slot, y = 349 + 18 * kind
  (kinds in the order food, industry, research, BC), pitch = min(20, (366 - 106 - 6) / count) with the same counting.
  *Verified* (all four rows of a colony with 3 food, 11 industry, 15 research, 12 BC).
- **Shortage**: the icons for food that is missing are the import icons drawn with an outline of colour 0xED, not tinted.
  The scan text stays in its normal colour with a negative growth (60 captures, *verified*).
- **Morale faces**: a fifth row at y 422 from x 106, `COLONY2.LBX` 43 (good) and 44 (bad), one per 10 percent (colony byte +7,
  steps of 5). Nothing for the governments 6 and 7, which have no morale. *Verified*.
- **Event of the colony**: the text of E string 0x55 with the colony's list name in the row below the faces. *Verified*.
- **A colony that grows no food** shows E string 0x183 in its farmers cell, centred, instead of icons. *Verified*.
- **Map box** (380, 349, 128 x 91), *verified* pixel for pixel: a star at galaxy position (x, y) is drawn at
  `380 + (x * 1000 / scale) * 10 / (506000 / 128) - 1`, `349 + (y * 1000 / scale) * 10 / (400000 / 91) - 1` (all integer
  divisions) with the 3 x 3 picture `GSTAR.LBX` 23 + owner colour; 31 = no owner, unknown or a brown star, 32 = a black
  hole. The selected colony's star name is centred at x 444, y 431 in font 1 with an outline of colour 0x50.

## Boxes of the list

- **Title box** (`ui::TitledBoxScreen`, *verified*): the frame of the notice box at x 130 (x 84 over the galaxy map, top
  `(400 - height) / 2 + 21`, at least 5), the title centred in font 5 (smaller when it does not fit; its slots are black,
  ramp 0, ramp 2 three times, ramp 1 three times), the text in font 3 at (+20, +42). Report and refusals of a transport
  use it.
- **Fill of every notice box** (*verified*, replaces the earlier estimate): the three rows of the pattern are the entries
  2, 3 and 4 of the palette of `TEXTBOX.LBX` 0, mapped to the screen palette like the picture itself.

## Verification (2026-12-15)

Headless DOSBox Staging, English 1.31 install, the sample save at stardate 3500.1 edited to 13 colonies of the current
player plus one outpost (local only). The remake's list (`ui::ColoniesListScreen`, `--colonies`) against the raw
capture of the opened list: **every pixel equal** in the background with scroll thumb and buttons, all ten rows (pop
icons, names, queue texts, two-line squeezed text), the scan text, the four icon rows and the readout; the only
differing pixels are the mouse pointer (it is in the capture) and the map box (stars not drawn). The same holds for a
second save with a usable and a bought BUY button, two blockaded names, eight pops in one column (squeezed), autobuild
texts, a negative growth and a design item, and after each sort hotkey `p f i s r b n`, the scroll keys and a hover
(13 captures in all; the data-gated test `tests/ui/colonies_list_data_test.cpp` replays them).

**2026-12-19 (#251), all with our program and the same clicks:** 16 list cases without a differing pixel (morale, events,
no-farming text, blockade, scrolled and sorted lists, the map box), the states with colonists in hand, questions, refusals
and reports equal except for the pointer and the moment of the running line, three orders with every byte of the save equal.
Our own saves only: a colony whose stored production is out of date (an edited save) is recalculated by the original when
it was the target of a refused transport, not by the remake.

## Open points

- Which reason for a refusal comes first is *verified (oracle)* 2026-12-24 (#920, 0xFEE4C): another
  owner, the own star blockaded, blacked out, the plague, an outpost, the last colonist, conquered people, freighters, 25 transports.
- The space-width squeeze, the original's mouse field of the COLONIES button.

## Code labels (own names, `labels.csv`)

colonies_list_run 0xc4562, colonies_list_draw 0xc3d34, colonies_list_row_draw 0xc3111, colonies_list_empire_draw
0xc26f4, colonies_list_row_pops_draw 0xc28a8, colonies_list_row_pop_fields 0xc2b72, colonies_list_fields_add 0xc2e4d,
colonies_list_update 0xc3996, colonies_list_scroll_sync 0xc2685, colonies_list_thumb_draw 0xc2539,
colonies_list_compare 0xc386b, colonies_list_sort 0xc3947, colonies_list_build 0xc58d1, colonies_count 0xc5560,
colonies_list_input 0xc3f30, colonies_list_pop_input 0xc4169, colonies_list_scroll_up 0xc42b4,
colonies_list_scroll_down 0xc4302, colonies_list_evaluate 0xc4343, colonies_list_scan_draw 0xc3b3c,
colony_turns_to_produce 0xe0fa4, colony_turns_shown 0xbdc93 (with the bought rule), colony_cost_to_buy_item 0xe1002,
colony_can_afford_buy 0xe10ea, colony_can_buy 0xbefa8, selection_name 0xb2ffa (name of a queue item),
queue_option_string 0xafc6d, building_name 0xbb40d, planet_name_build 0x77e1f, paragraph_print_squeezed 0x102fd8,
paragraph_formatted_print 0x103d53, paragraph_command 0x1043b0, tech_names_load 0x5df0a, planet_summary_draw 0xc0e1d; data: `colonies_list_rows` (the ten shown colony slots) 0x198534, `colonies_list_first`
0x17b15a, `colonies_list_slider` 0x17b15c, `colonies_list_sort_index` 0x17b104, `selected_colony` 0x17aab7.
DOSBox linear address = data VA + 0x21e000.
