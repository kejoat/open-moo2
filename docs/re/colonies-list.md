# The colonies list screen: rows, sorting, scrolling, texts

Status 2026-12-15 (issue #114). How the 1.31 original builds its colonies list (screen id 0x14 of the screen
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
  (*static*, `colony-screen.md` "From the colony list").
- The screen reads the colony table only; it changes nothing (the sort order and the scroll position are screen
  variables, not save fields).
- The screen's own variables survive the screen being left: the first visible row (`first`) is only reset when the
  list has fewer than 10 colonies (*static*; the remake starts every opening at the end of the list, which is what a
  fresh game shows).

## Which colonies, in which order

- **The list** = every colony slot (in slot order) whose owner is the current player and whose byte +6 is 0 (outposts
  have +6 non-zero), at most 250 entries, the rest filled with "none". *Verified* with a save of 13 colonies of the
  current player plus one outpost of the current player (not listed).
- **Sorting** is a 250 x 250 bubble pass, so it is stable, and it **sorts the list as it is**: equal keys keep the
  order the previous sort left (the list is built in slot order and sorted by name once on entry, so after pressing
  "population" ties appear in name order). The sort index is one of 7 buttons (0 name, 1 population, 2 food,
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
4th to the 13th); with fewer than 10, `first = 0`. The up arrow does `first = max(first - 1, 0)`, the down arrow
`first + 1` while another colony follows the last visible row; the hotkeys are `+` (up) and `-` (down), *verified* with
captures (two `+` at the top change nothing, one `-` gives `first = 1`, the thumb moves with it). Mouse clicks on the
arrows were not captured (the harness' clicks on them did not register); the remake treats them like the keys
(hypothesis). Choosing a sort order sets `first = 0` (verified). A drag on the thumb is the generic scroll field of the UI
library (not examined). Which colony is *selected* (below) is independent of `first`.

## Selected colony

A variable holds the **selected colony** (`selected`). On entry it is the first colony of the sorted list
(*verified*: the scan text and the map box showed the colony that is not visible with the list scrolled to its end).
Moving the pointer over a row's name, pop icons, queue text or BUY button selects that row's colony (static; verified
for the name text turning bright). A left click on the name opens its colony screen; a click on the queue text opens the
build queue popup (screen 0x19), a click on a pop icon starts moving that colonist (a "cluster" cursor), a click on a
usable BUY button buys the item, and a right click on a row shows the planet summary (picture + description) in the box at
the left of the bottom bar until the next event. The remake offers BUY (the buy command, [`build-queue.md`](build-queue.md),
[`../design/commands.md`](../design/commands.md); without the original's notice and confirmation boxes yet); the other
actions are not offered yet.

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
| Name | format 0x51 (three string slots): slot 1 empty or, for a **blockaded** colony (star byte +0x2A has the current player's bit), code 27 + 2; slot 2 the name; slot 3 empty or string 0x86 (a newline and a word). Not modelled: a colony with an active event shows the event's text instead (static) |
| Queue text | name = the item's name: building ids 1..48 = **tech name table entry 295 + id** (`TECHNAME.LBX` entry 0 = English; entries 0..82 are the technology names, 83..294 the application names, 295.. the 49 building names); special items by code -2 -3 -4 -5 -6 -7 -8 -10 -11 -12 -13 -15 -16 -17 = E strings 0x21D, 0x142, 0xB0, 0xB2, 0xB1, 0x1EC, 0x1BD, 0x88, 0x21E, 0xE6, 0xFA, 0x12D, 0x10F, 0x195 (-1, -9 and 0 empty); ship items (-100 and below) the ship record's name, designs (-50 .. -99) the name at player +0x326 + 99 (-50 - q). Turns `t` as below. With **byte +0x129 clear**: `t` in 1..9999: format 0x27 (name, t), else format 0x46 (name). With it **set**: `t` valid: format 0x5C (colour set 1, colour set 0, name, t), else 0x5D (set 1, set 0, name). An empty queue slot (-1) shows nothing unless +0x129 is set; then the word is printed in **font 1 with its outline and in colour set 0, the colour switches have no effect** (captured; the reason is not known, the remake special-cases it) |
| Scan text (selected colony, box at the left of the bottom bar, x 13, y 354, width 80, max height 88, font 1) | format 0x4A with: red = set 2 when the growth is negative else empty, size word, climate word, gravity word, mineral word, population (+0x0A), maximum population, red again, growth, set 0. Words are E strings: size (planet +5) 683, 480, 371, 360, 323; climate (colony +0xE2, planet type) 539, 719, 720, 721, 722, 399, 501, 184, 723, 303; gravity (planet +6) 687, 688, 689; mineral (planet +0xA) 684, 423, 685, 450, 686. Growth = sum of the ten s16 at colony +0xC8. Maximum population = the planet's limit for the viewer's race (`economy.md`) |
| Readout (x 520, y 354, width 104, font 2, line feed 13, no squeeze) | six lines, each "alignment 0, label, alignment 1, value": reserve (player s32 +0x32, format 0x76), net income (s16 +0xB2, 0x6A; the value is preceded by set 2 when negative, printed with a sign), population (+0xA6, 0x72), freighters (+0x38, 0x67), food (+0xB0, 0x66, with a sign), research (+0xAC, 0x75). The right-aligned value ends one pixel right of the box (x + width + 1) |
| Sort hotkeys | string numbers 0x180, 0x1B4... give `n p f i s r b` for the seven buttons (the letters of the English table) |

## Turns and BUY

- **Turns** to complete the queue head: `cost` = the item's cost (as the economy's product cost, `economy.md`; an s16),
  `progress` = s16 +0x125, `net` = s16 +0xE9 minus byte +0xF0. If `progress < cost`: no net industry (`net < 1`) means
  "never" (10000), else `ceil((cost - progress) / net)`, at least 1; otherwise 1. A colony whose u16 +0x12C (BC paid
  this turn) is non-zero shows 1. The text shows the count for 1..9999 only.
- **BUY** is usable when the item is buyable (codes -38, -37, -3, -2 and -1 are not), the cost to buy is above 0 and
  not more than the treasury, +0x12C is 0 and the star has no blockade bit of the viewer (static). A colony whose +0x12C is non-zero
  shows the **locked frame** of the button picture (frame 1, a blue glow), *verified*; a usable one shows frame 0, *verified*. **Cost to buy** with `p` = progress, `c` = cost:
  `c <= p` costs 0; `p >= c / 2`: 2 (c - p); else 2 (c - c/2) plus 5 (c/2 - p) for `p >= c/10`, or 5 (c/2 - c/10) plus
  10 (c/10 - p) below that. Verified with a colony whose item cost 60 and progress 45 (cost to buy 30, treasury 62).

## Bottom bar

- **Icon rows** (selected colony): the same slots as the colony screen's production rows
  ([`colony-screen.md`](colony-screen.md) "Production rows"), drawn with the small pictures `COLONY2.LBX` 27 + n (n the
  big picture's number: 0..3 units, 4..7 tens, 8..11 / 12..15 shipped-in) at x = 106 + pitch * slot, y = 349 + 18 * kind
  (kinds in the order food, industry, research, BC), pitch = min(20, (366 - 106 - 6) / count) with the same counting.
  *Verified* (all four rows of a colony with 3 food, 11 industry, 15 research, 12 BC).
- **Morale faces**: a fifth row at y 421 (x from 106, limit 366), the small faces `COLONY2.LBX` 43..45 (static, not drawn).
- **Map box**: a scaled star map in the box (380, 349, 128 x 91) of the bottom bar with the selected colony's star name
  centred at its bottom; the stars are small pictures (`GSTAR.LBX` 23..31, by owner) placed by the galaxy scale. **Not
  drawn by the remake yet**: the background's own starfield shows there (the only differing pixels of the screen).

## Verification (2026-12-15)

Headless DOSBox Staging, English 1.31 install, the sample save at stardate 3500.1 edited to 13 colonies of the current
player plus one outpost (local only). The remake's list (`ui::ColoniesListScreen`, `--colonies`) against the raw
capture of the opened list: **every pixel equal** in the background with scroll thumb and buttons, all ten rows (pop
icons, names, queue texts, two-line squeezed text), the scan text, the four icon rows and the readout; the only
differing pixels are the mouse pointer (it is in the capture) and the map box (stars not drawn). The same holds for a
second save with a usable and a bought BUY button, two blockaded names, eight pops in one column (squeezed), autobuild
texts, a negative growth and a design item, and after each sort hotkey `p f i s r b n`, the scroll keys and a hover
(13 captures in all; the data-gated test `tests/ui/colonies_list_data_test.cpp` replays them).

## Open points

Not examined or not drawn: the planet summary (right click), the colonist-move cursor, the colony event text, the
star map box, morale faces, hovering a pop icon (highlights it), the space-width squeeze, mouse clicks on the scroll
arrows and sort buttons (keys are verified), dragging the scroll thumb, the original's
mouse field of the COLONIES button, a list with a colony of another race or conquered pops (the conquered picture is
used as in the colony screen).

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
