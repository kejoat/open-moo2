# The colony screen: opening, layers, positions, pictures, save fields

Status 2026-12-15 (issue #75). How the 1.31 original builds its colony screen, in own words with own names
(`labels.csv`). Sources: static reading of the 1.31 EXE in Ghidra (a private copy of the shared project) and headless
DOSBox Staging 0.83.1 captures of the English 1.31 install. Pictures: [`formats/lbx-images.md`](formats/lbx-images.md);
save fields: [`formats/save.md`](formats/save.md); generator: [`rng.md`](rng.md); sibling screen:
[`galaxy-map.md`](galaxy-map.md). No game data and no game texts here (text-table entries are given as numbers only).

**Marks:** *verified* = reproduced pixel for pixel against raw captures by a throw-away Python compositor (it decodes
the LBX pictures with `original/tools/lbxgfx.py`, places them as described here and compares every pixel whose picture
value is a colour, i.e. below 0xF0; blend pixels 0xF0..0xFF were left out there, the remake's blend tables are checked
separately, see "Remake").
*static* = read in the code, not compared with a capture. *hypothesis* = a guess from the code.

## Opening and leaving the screen

- Screen id **1** of the screen dispatcher (`screen_dispatch`; the galaxy map is 0, the colony list 0x14, the build
  queue popup 0x19, the landing screen 0x21). The dispatcher calls `colony_screen_run` and then remembers 1 as the
  previous screen. The screen reads two words, `screen_args` (star number) and its neighbour (orbit 0..4); the star
  and orbit give the planet (`planet_index(star, orbit)`), the planet's colony index (u16 at planet +0) gives the colony
  (`open_colony_index`, -1 = no colony yet).
- **From the galaxy map (verified in the running game):** click a star: the *star system popup* opens (orbits of the
  star, one icon per planet); click the icon of one of your own colonised planets: `colony_screen_open(colony)` runs.
  With switch 6 of the GAME menu (byte 0x191be3) a click on a star that is no black hole opens the colony the player looked at last there at
  once ([`game-menu.md`](game-menu.md) "The switches", *verified* 2026-12-19); the popup is the default. The map's keys F5 and F6 (next and previous star with an own
  colony, [`galaxy-map.md`](galaxy-map.md)) go the same way (*read*). `colony_screen_open` refuses with a message popup when the colony is not the current player's or
  when colony byte +6 is non-zero, that is for an **outpost** (message H 0xD9 with the planet's name; *verified* 2026-12-27, 1.31 English, headless: the planet of an own outpost clicked in the star box, the box
  stays open under the notice; Classic does the same, #1648); otherwise it sets the current screen to 1, the
  return screen to 0 (galaxy map), `screen_args` = planet byte +2 (star), `screen_args + 2` = planet byte +3 (orbit).
- **From the colony list (screen 0x14), verified:** a click on a row (colony list row) stores that colony's star and
  orbit, sets the current screen to 1 and remembers 0x14 as the return screen. **RETURN** then goes back to the list;
  from the map it goes back to the map, where the star's box is open again (verified
  2026-12-19, twice; the remake opens the colony screen over the box).
- **State of the drawing generator:** on entry the game's one random generator state (`rng_state`, 0x1b1e34, see
  `rng.md`) is saved, then set to the **colony index**; the screen's decoration (building grid, roads, vegetation) is
  drawn with `rng_rnd` from that seed, and on exit the saved state is restored. So the picture of a colony is a pure
  function of its save data and the game's state is unchanged while the screen is shown (verified: the same colony
  gives the same picture in every capture; the galaxy-map doc has the same property).
- **Mode bytes (static):** `has_colony` = 1 when the planet has a colony. `display_mode` 0 = colony with the system
  panel at the top left, 2 = planet without a colony (only the backdrop and the panel; the screen returns at once when
  the planet has no colony), 1 = a small galaxy-map box instead of the system panel (used by other callers).
- **Leaving (static):** restores the current player number, stops the screen's input and help lists, and for a real
  colony runs a queue clean-up: the production queue is compacted, and when queue slot 0 (colony +0x115) is empty
  (0xFFFF) it is set to 0xFFFE (the "trade goods" item). The screen can therefore **change a save** by only opening it
  (*verified* 2026-12-16, [`build-queue.md`](build-queue.md); the remake does the same for the viewer's own colony).

## Setup and palette

1. The current player number is switched to the colony's owner while the screen runs (the current-player variable, so an AI colony
   shown for a scan draws with that empire's colours).
2. Pictures loaded before the first draw (all cached, static): the build/transport animation sets, two 0xE30-byte
   scratch bitmaps for building and ship pictures, the officer picture of the star's officer, the road table, the
   10 galaxy-map icon pictures (`GSTAR.LBX` 23..31), the seven button pictures (`COLPUPS.LBX` 1, 2, 4, 7, 8, 9, 0x15).
3. **Palette:** `palette_load(1, 0, 255)`: palette 1 of `FONTS.LBX` (**entry 2**; the galaxy map uses palette 0 =
   entry 1), then the palette part of the backdrop picture (colours 0..79, applied when the picture is drawn) on top.
   The stars picture contributes only colour 0 (black). *Verified:* with this palette the backdrop matches the
   captures (see below). A glass remap table is rebuilt after the palette change (static).
4. Fade: the screen fades the old palette out before showing itself unless the previous screen was the build queue
   (0x19) or the landing screen (0x21) (a flag can force it); fade in runs in steps of 10 % (static).
5. A palette colour cycle (a handful of colours around index 0x10..0x19, static) runs every pass (the glow of the
   buttons / the pulsing outline; not examined).

## Layers in drawing order

The screen is redrawn **every main-loop pass**. A pass is either *full* (first pass after entering, after a popup,
after a colonist move; steps 1..9) or *light* (only the animated parts: steps 8 and 9 and everything from 10 on). The
page is copied to the screen after a full pass. All coordinates are screen pixels of the 640 x 480 canvas.

| # | What | Pictures | Position / clip | Status |
|---|---|---|---|---|
| 1 | clear the screen to colour 0 | | (0,0)-(639,479) | static |
| 2 | **stars** | `COLONY2.LBX` 49, 640x480 | (0,0), no clip | verified |
| 3 | **backdrop landscape** (sky transparent above y 180) | `PLANETS.LBX` `type*3 + scenery`: planet type 0..9 = byte +8 of the planet = colony byte +0xE2; scenery 0..2 = planet byte +9; 30 entries, 640x480, palette part 0..79 | (0,0), no clip | verified (types 8/scenery 2 and 5/0) |
| 4 | **roads** | `COLROADS.LBX` (156 entries, 640x480, partly blend pixels) | (0,0), whole screen clip | numbering verified, placement static |
| 5 | **top panel background** (only for a real colony): darken the rectangle (0,0)-(639,150) to 50 % (blend class 0; the area routine leaves out the right column but not the last row), then draw the panel frame at (0,0) | `COLPUPS.LBX` 5 normally, **6 when a colonist is unemployed** (job flag bit missing, see pop fields) | (0,0) | verified (both) |
| 6 | **system panel** (mode 0/2): the star's five orbit slots as a list at the left of the top panel: planet icons (`COLSYSDI.LBX`), texts | see "System panel" | left of the panel | verified |
| 7 | **building grid** back to front, then satellites (below) | `BLDG0..4.LBX`, `COLONY.LBX` | see below | verified |
| 8 | **buildings** again every pass (animated buildings) | same | same | static |
| 9 | page copy, refresh stencil | | | |
| 10 | per pass, in this order (all on top of the page, redrawn every pass): military, officer, production icons, pop icons, morale/government, title and population text, current production panel, scanned-system panel, scan info | see "Readouts" | | see below |
| 11 | fake buttons, visible fields (button pictures), the colonist-move cursor when the colonist mode is on | `COLPUPS.LBX` 1, 2, 4, 0x15 | see "Buttons" | verified (CHANGE, RETURN, LEADERS) |

Roads (4) are drawn before the panel darkening (5) and the buildings (7): everything of the top panel, the buildings
and the satellites cover them.

**Clipping.** The backdrop layers and the panel are drawn unclipped. Buildings, vegetation and satellites set the
whole-screen window (0,0)-(639,479) first (clip-rectangle calls); the production picture sets its own window
(517,17)-(639,158) (see below). The picture blitter's clip rules are those of
[`formats/lbx-images.md`](formats/lbx-images.md) "Drawing and clipping".

## The building grid (verified)

**Grid.** The colony ground is a **6 x 6 grid of cells** `cell[a][b]` (a = outer index with stride 6, b = inner;
`bldg_grid`, 36 dwords at 0x17aafd). 0 = empty, otherwise a *picture id* (a building id 1..48, or one of the four
"house" ids below, or 8). The screen builds it from the save each time it opens (`colony_bldg_grid_build`, mode 0):

1. Seed the generator with the colony index (see above).
2. Clear the grid and the satellite list (10 x u16, 0xFFFF = none).
3. For every building id `i` = 0..48 in order with the colony flag byte `colony[0x136 + i] != 0`:
   - if the building's catalogue type (byte +6 of the catalogue entry `i`, entries of 0x13 bytes at 0x176b45) is **7**,
     it is a **satellite**: append `i` to the satellite list unless it is *replaced* (id 40 is hidden when ids 8 or 41
     are present: flag bytes +0x13E or +0x15F; id 8 is hidden when id 41 is present: +0x15F);
   - otherwise insert it into the grid (below) and count it (`k`).
4. Then `colony[0xA] / 3 + 1` **houses** are inserted the same way (id -3), while `k < 36`.
5. Bubble-sort the grid: up to 6 passes; in every pass, for every cell `(a,b)` with `a + 1 < 6` and `b + 1 < 6`, compare
   its catalogue type with the type of `(a+1,b+1)`, then `(a+1,b)`, then `(a,b+1)` (in that order) and swap when the
   first is larger and both cells are non-empty; stop when a pass swaps nothing.
6. **Jitter of the houses (static + verified by the result):** for `c` = 0..7, look for the house id `[3, 0xE, 0x28,
   0x29][c % 4]` with `find(id)` (below). If it exists at `(a,b)`: for `ds` = 1, 0, -1 and `dc` = 1, 0, -1 (until one
   swap happened): target `t = clamp(a - ds, 0, 5)`, **the target cell is `(t, t)`** (the original uses the row
   twice, the column offset `dc` only counts iterations); if the target cell is non-empty, `rnd(3) == 1` swaps it
   with `(a,b)`, otherwise (or when that draw is not 1) one more `rnd(3) == 1` swaps it.
7. Building id 9 (found with `find(9)`): if it exists at `(a,b)` and `cell[1][1]` is non-empty, swap them.
8. Build the road list, then the vegetation list (below); restore the generator.

**Insert** (`colony_bldg_grid_insert`, id, k): `idx = (number of house cells in the grid + colony index) mod 4`. If
`k >= 36` use the *replacement slot*. Otherwise count the empty cells in row-major order; for the `n`-th empty cell
(`n` = 1, 2, ...) choose it when `rnd(n) == 1` (so every empty cell is equally likely). If no cell was found, or the
column is -1 and the id is not -3, use the replacement slot. Place: id >= 0 -> `cell = id`; id -3 (house) ->
`cell = [3, 0xE, 0x28, 0x29][(idx + 1) mod 4]`; id -1 -> 8. **Replacement slot:** the first house cell wins
(score 0), otherwise the cell whose building has the smallest catalogue cost (u32 at catalogue +0, start 1000, strictly
smaller wins, row-major).
**find(id)** (`colony_bldg_find`): scan row-major; at a cell equal to `id` return it (the search stops there). At an
empty cell count it (`n`) and draw `rnd(n)`; when 1 remember the cell (a candidate that is only returned when the id
does not exist: then the result is "not found"). So the search **consumes generator steps** for every empty cell passed
before the match; an emulation must do the same.

**Drawing.** Cells are visited in the fixed *back-to-front* order of the table at 0xba7cc (36 pairs `(a,b)`:
(5,5), (5,4), (4,5), (5,3), (3,5), (4,4), (5,2), (2,5), (4,3), (3,4), (5,1), (1,5), (4,2), (2,4), (3,3), (5,0), (0,5),
(4,1), (1,4), (2,3), (3,2), (4,0), (0,4), (3,1), (1,3), (2,2), (3,0), (0,3), (2,1), (1,2), (2,0), (0,2), (1,1), (1,0),
(0,1), (0,0)). For each cell: first the vegetation of the cell, then, when the cell is non-empty, the building picture.
**Picture of a cell:** `idv = id - 1`; archive `BLDG<idv / 10>.LBX`; entry
`frame(a,b) + (idv mod 10) * 36` where `frame(a,b) = b * 6 + a` for even `b` and `b * 6 + 5 - a` for odd `b`. Every
entry is a **640 x 480 translucent sprite that already contains its place on the screen**, drawn at **(0,0)**; so the
screen position of a building follows only from its cell (the 36 per-cell sprites of one building are pre-rendered
for the 36 places). The id -> picture map covers ids 1..50 (BLDG0..4, 10 buildings per file); BLDG5 has 9 more
buildings of 36 entries. The 36 slot anchor points (centres used for vegetation, mouse boxes) are a table of
36 x (s32 x, s32 y) at 0x17afac: row 0 (a=0) from (316,430) to (53,333), last cell (5,5) = (320,288).
*Verified:* the start colony (2 buildings + 3 houses, pop 8) and a variant save with 28 buildings, 3 houses and 4
satellites (grid in the test log: all 36 cells matched): every pixel of every building picture that is a colour and
visible (not covered by a later sprite or a blend pixel) equals the capture: 7,933 / 7,933 and 58,616 / 58,616 pixels.

## Satellites

The satellite list (10 x u16, one per colony satellite-type building present and not replaced) is drawn after the
buildings: entry `s` at **x = 0x127 + (s even ? +1 : -1) * s * 0x32 = 295 + (-1)^s * 50 s, y = 162** (top-left, so
the first at (295,162) on the colony's centre line, the next one 50 px left, then 100 px right ...), picture
`COLONY.LBX 9 + anim`, 57 x 70, with `anim` from the building id: 41 -> 0, 8 -> 1, 40 -> 2, 14 -> 3, 3 -> 7 (other
ids have none; a dark pulsing version replaces the picture while the mouse scans the satellite, *verified* 2026-12-24). *Verified:*
id 40 -> `COLONY.LBX` 11 at (295,162), 239 / 239 colour pixels equal; variant A (ids 3, 8, 40, 41 all present: 40 and 8 are hidden, the list is [3, 41]) -> entry 16 at (295,162) 391 / 391 and entry 9 at (245,162) 820 / 820.

## Decoration: roads and vegetation (verified #196)

Built right after the building grid with the same generator (seeded with the colony index): first the roads, then the plants.

- **Roads** (`COLROADS.LBX`, 156 entries). Corner nodes `(a,b)` of the 7 x 7 grid have two segment families that are ever set
  in 1.31 (the "link the buildings" step is empty and nothing sets the other two): family 0 = entry `6a + b` (a 0..6, b 0..5),
  family 1 = entry `42 + 7a + b` (a 0..5, b 0..6). For every cell `(a,b)` row-major with a building: `rnd(2)` = 1 sets
  family 0 at node (a,b), else family 1 at (a,b); then `rnd(2)` != 1 sets family 0 at (a+1,b); then `rnd(2)` != 1 sets
  family 1 at (a,b+1). Empty cells draw nothing (their bridge handling never fires). *Verified:* the flags equal the original's
  memory (11 set segments on the start colony), pictures equal on three saves. Drawing: the 49 nodes in the order of a fixed table in the
  code (`kRoadDrawOrder`, 49 pairs (a, b): the anti-diagonals of a + b falling, a rising), family 0 before 1, each entry a full-screen
  picture at (0,0), after the backdrop and before the panel. **The table has a slip (found 2026-12-17, #208):** the sum-9 diagonal reads
  (3,6) (4,3) (5,4) (6,3) instead of (3,6) (4,5) (5,4) (6,3), so node (4,5) (entry 75 of family 1, entry 29 of family 0) is **never drawn**
  although its flag may be set, and node (4,3) is drawn **twice** (once early, once with the sum-7 diagonal). The remake draws by the
  table as it is (translucent road pixels of node (4,3) are blended twice).
- **Plants** (`COLVEGGI.LBX`, 104 entries = 13 families x 8 sizes). For every **empty** cell row-major: `r = rnd(7)`; the cell
  gets plants when `r - 2 < roads around the cell` (the four edge segments of the cell: (a,b) both families, (a,b+1) family 0,
  (a+1,b) family 1), or when it has none and `rnd(buildings + 2)` (a draw whose result does not matter; buildings = ids
  1..48 of the colony) was made; otherwise nothing. Then for k = 0, 1: `rnd(3) == 1` places a plant: entry =
  `family * 8 + max(0, rnd(8) - 1 - (a + b) / 2)` (the `rnd(8)` first, then the family: planet type 0: `rnd(2)` 1 -> 5 else 9;
  1, 2: `rnd(2)` 1 -> 6 else 4; 3: 8; 4: 4; 5: `rnd(4)` 1 -> 7, 2 -> 9, 3 -> 11, else 4; 6: 10; 7: 1; 8, 9: `rnd(4)` 1 -> 12,
  2 -> 3, 3 -> 0, else 2); the point is the cell centre (mean of corner (a,b) and corner (a+1,b+1), corner table below) plus
  `rnd(width) - width / 2` in x and `rnd(height) - height / 4` in y. The picture is drawn **bottom-centred** (left = x - width / 2,
  top = y - height). Drawing: right before the cell's building, **twice** while no building is under the pointer: first with the
  translucent shadows, then once more skipping the translucent values, so a shadow darkens the ground but not the other
  plant of the cell. *Verified* pixel for pixel on three saves (all plants of the start colony and of a 28-building colony).
- **Corner table** (7 x 7 points x, y; 0x17ae24): row a = 0: (316,492) (225,461) (153,428) (96,401) (50,379) (10,361) (-21,348);
  a = 6: (666,351) (586,336) (517,324) (459,313) (409,304) (360,295) (320,288); the remake's `colony_layout.cpp` holds all 49.

## Readouts of the top panel (positions verified unless marked)

Frame: `COLPUPS.LBX` 5 / 6 at (0,0) (the panel covers (0,0)-(639,149)). The panel shows four **production rows** at the
left, three **population rows** and a morale row at the centre and the production panel at the right.

| Readout | Position | Pictures | Save fields (colony record, unless noted) |
|---|---|---|---|
| **Title**, **population line**, the second line at the left | x 320 / right edge 638 / x 0 | see "Texts and readouts" | |
| **Population numbers** | | | `whole = sum(growth store[0..9]) / 1000 + working colonists`, `part = sum mod 1000`, `growth = sum(growth[0..9])` (s16 x 10 at +0xB4 and +0xC8; the working ones are counted, so colonists in the player's hand are missing from the number) |
| **Production rows**: BC, food, industry, research | rows at y = **32, 64, 94, 124**, icons from x = **128**, pitch **20**, squeezed (see below) | `COLONY2.LBX`: unit icons 0 (food), 1 (industry), 2 (research), 3 (BC); tens icons 4 + kind (BC ten = 7); the dim "shipped in" pictures 8 + kind (units) and 12 + kind (tens); 16 x 23 | per kind `k`: gross output `g` = s16 at +0xE7 + 2k, upkeep byte `u` = +0xEF + k, net value `n` = s16 at +0xF3 + 2k; colony +0x08 = pollution `P` (s16) |
| (layout of a row) | | | see "Production rows" below |
| **Government icon** | (310,32) | `COLONY2.LBX` 19 + government (player +0x89F), 24 x 24 | player +0x89F (4 in the test save -> entry 23, verified 473 / 473 pixels) |
| **Morale faces** | row y 35, from x 340, step min(30, 160 / faces), up to 20 | `COLONY2.LBX` 16 good / 17 bad | colony +0x07 (s8): faces = abs(value / 2); none for government >= 6 (verified for +7, +30, -8) |
| **Population rows**: farmers, workers, scientists | row y = **62 + 30 job**, x = **310 + 30 i** (step shrinks when the row would pass x 510) | `RACEICON.LBX` entry **`race * 13 + 2 * job + 1`**, 28 x 28; `race` = player byte +0x25 of the pop's owner; a conquered pop uses `race * 13 + 12` | colony pop records `pop[k]` = dword at +0x0C + 4k, k < population (+0x0A): bits 0..3 race nibble, **bits 7..8 job** (0 farmer, 1 worker, 2 scientist), **bit 9 "employed"** (0x200), bit 10 conquered; an unemployed pop (bit 9 clear) is not drawn in a row and switches the panel frame to `COLPUPS.LBX` 6. **Verified:** the 8 pops of the test colony (`0x200` x4, `0x280` x2, `0x300` x2) at (310 + 30 i, 62 / 92 / 122), 336 / 336, 296 / 296, 261 / 261 pixels |
| **Military icons**, bottom left | x = 30 * slot, y = 479 - picture height; see "Texts and readouts" | `RACEICON.LBX` `race * 13 + 7 / 8` infantry, `+ 9 / 10` vehicles | counts s16 at colony +0x130 and +0x132; player +0x1A7 / +0x12F = 3 picks the second picture |
| **Officer panel**, right | (544,351) frame, (550,357) portrait | `COLPUPS.LBX` 0x16 (87 x 101), `OFFICER.LBX` 0xD2 + leader byte +0x31 | star byte +0x42 + player = officer (leader index, 0xFF none); leader byte +0x37 = turns until he arrives. His name is printed centred at x 586 without a limit (0xBD26C, *static*); it always fits: the widest name of a colony leader has 66 pixels in any of the five languages, the dark backing 73 (*measured* in the data, 2026-12-30, #1871) |
| **Current production panel**, right | see "Texts and readouts" | | `queue[0]` = s16 at colony +0x115, progress +0x125, automatic building +0x129, bought +0x12C |
| **Buttons** | CHANGE (519,123) `COLPUPS.LBX` 1 (62 x 22); BUY (590,123) `COLPUPS.LBX` 2 (38 x 22, drawn only while the item can be bought and paid for: the rule of the colonies list; the frame picture holds the dim one, *verified*); **RETURN (556,459)** `COLPUPS.LBX` 4 (73 x 20); **LEADERS (556,427)** `COLPUPS.LBX` 0x15 (73 x 20, only when no officer is assigned: otherwise the officer panel box (550,357)-(623,445) is the field) | frame 0 normal, frame 1 pressed | CHANGE and BUY exist only for a real colony; verified |
| **Mouse fields** | pop and production rows: (310,32)-(510,61) morale, (128,32)-(301,61) BC, (128,62)-(301,91) food, (128,92)-(301,121) industry, (128,122)-(301,151) research (each opens its box, see "Boxes"); the title row (0,0)-(639,19) while conquered people are killed; the garrison; a click on a pop icon picks that colonist up and a click on a job row drops it there ([`colony-jobs.md`](colony-jobs.md), the command `MoveColonists`); building and satellite hit boxes from the 7 x 7 corner table | | |

## Texts and readouts (verified 2026-12-19, #244)

Every text has outline style 1 in colour 0x50. Colour sets (slots 0, 1, 2): regular F5 FD FC; highlight E4 E5 E5; flashing red
EC EE ED / EC EF EE; by empire colour 0..7: EC EE ED, B7 BB B9, E8 EA E9, 53 66 64, F5 FB F9, 9A 9C 9B, F0 F2 F1, 9A 9C 9B.
The screen's clock counts 1/100 s: "flashing" = the two reds change every 30 ticks. E = number in the E strings.

| Text or picture | Place, font | Rule |
|---|---|---|
| title | font 4, letter spacing 2, centred at x 320, y 0 | E 0x61 (kind word, planet name); kind word by colony +0x0B: 0 -> E 0x258, 1 -> 0x259, 0xFF none, others 0x25A. Colony +0x12F = 0: E 0xB5 (planet name), flashing |
| second line | font 4, spacing 2, (0,0) | blockaded (star +0x2A bit of the viewer) E 0xCA flashing, else plague (event 16 here) E 0x19F flashing, else population boom (event 17) E 0x1AA regular |
| population line | font 2, last pixel at x 638, y 3 | E 0x1A8 with the three numbers below |
| planet name | | star name + numeral of the planet's place among the occupied orbits; the numeral "I" is replaced by H string 0xA0 |
| garrison | icons at 30 px steps from x 0, standing on line 478 | `step = max(1, 260 / (infantry + vehicles))`; step < 30: one icon per kind, the number (E 0x7C, font 3) one slot further, three slots per kind; else one icon each. A kind without units takes no slot |
| officer | portrait (550,357); line centred at x 586, y 433, font 2 | still on his way: E 0x11D (turns); else the name on a darkened box (550,433)-(622,442). No officer: LEADERS button |
| no farming | font 3 centred in (310,67), 200 x 28, squeezed | E 0x183 over the farmer row when colony +0xE0 = 0 |
| item name | font 1 centred in x 522..633 from y 38, squeezed into 112 x 141 | building: its name; ship: its name, "E 0x1BD name" for a refit; design slots: the design's name; other codes: the build screen's words |
| automatic building | font 1 highlight, centred at x 578, y 28 | E 0xBD when +0x129 is set |
| turns | font 0, last pixel at x 624, y 103 | E 0x20 (turns, as in the colonies list, 10000 = never) |
| item picture | clipped to (517,17)-(639,158) | building: the sprite of grid cell (5,5) without its translucent values, centred at x 579, last row 105 (-3 housing: id 14); satellite: `COLONY.LBX` 9 + anim centred at (578,78); androids (-4..-6): `RACEICON.LBX` 0xA9, spy `race * 13 + 11`, both centred at (578,77); transports and colony ships: stock ship pictures 47 / 45 centred at (578,57), freighters 48 at (578,77); ships: the design's picture at (578,77), from the block of the banner colour (player +0x26) of the empire that built the ship (ship +0x5D), block 8 when that is no empire (0xBDEF8 -> 0xBAAC5 -> 0x58697, as on the build screen; *verified* 2026-12-24 with empire 1 of colour 7 and with empire 0 of colour 4, #931). Trade goods and an empty slot: nothing |
| progress bar | `COLONY.LBX` 18 at (606,43) frame `50 done / s`, then 17 frame `50 - 50 left / s` (last frame 49) at y `43 + 64 left / s - 64 cost / s + 10 - 10 (s - done) / s` | `s = max(cost, 1000)`, `left = cost - done`, done = cost once bought |

**Colonists** (`RACEICON.LBX`): conquered ones `race * 13 + 12` (before everything else), natives (empire nibble 9) 0xAA, androids (nibble
8) 0xA9, others `race * 13 + 2 job` + 1 when working. A row is ordered by: ordinary people, natives, androids; not conquered before conquered; empire number;
then the order of the population list (*verified* with five kinds in one colony).

**What is under the pointer.** Font 3 centred at x 319, y 467, on a darkened box 10 px wider at both sides, y 463..478. Colonist: E 0x4C
(conquered E 0x256, race name or E 0xB3 android / 0x255 native, nothing, job E 0x123 / 0x22D / 0x1C7; the Italian data: job, race,
conquered). Garrison: E 0x0E (count, unit name = entry 457 / 458 of the technology name list). Buildings and satellites: their name;
the four house ids E 0x142, the ruin (id 8 in the grid) E 0x1C4. Hit test: the colonist fields (30 px high, the first picture whose slot
ends at or right of the pointer as in [`colony-jobs.md`](colony-jobs.md), up to x 509), the garrison, the satellites' 57 x 70 boxes, then the grid cells from the front: the box x +-20,
y -30..+10 around the cell's middle or the cell's ground. The thing itself is drawn darkened (its pixels through blend class 2) in every
other 30 ticks, over the normal picture (a ground pad counts twice, #253). *Verified:* buildings, houses and both garrison kinds; satellites and colonists 2026-12-24 (#920: two
pictures take turns while the pointer rests on them, one without it).

**Carried colonists** (static frame, the cluster *seen* live): once a colonist is picked up the send button `COLPUPS.LBX` 9 (209 x 32) appears
at (307,159); at the pointer hang `COLONY2.LBX` 0x34 and, at (x + 5 + 20 k, y - 10), the idle colonists in the order of the population list. Idle
colonists in a loaded save show the panel frame 6 and the button, but nothing at the pointer (*verified*, variant B).

## Production rows (verified 2026-12-15, #94)

The row routine (`colony_production_row_draw`, one call per kind, args: start x 128, limit 301, pitch 20, frame 0) reads
`g`, `u`, `n` of its kind `k` (above), `P` and, for the food and industry rows, the industry values (`u1` = +0xF0, `n1` =
+0xF5 = the industry used up by the upkeep, see `economy.md` step 9). Counts are tens and units (`x / 10`, `x % 10`,
C division, a negative count draws nothing). **Slots** are drawn left to right, one icon or one empty slot each:

1. **Spent part** (icons of kind `k`, tens then units): `s = g` when the low byte of `n` (as a signed byte) is not
   negative and not (`k` = 1 and `u1 > 0`); else `s = g - |n|` (`k` != 1) or `max(0, g - u1)` (`k` = 1). So a food row
   with a surplus shows the output minus the kept part, a row with no recorded split shows its total. Only the low byte
   counts: a surplus of 129 to 256 reads as none, and the row draws the whole output and the surplus again (V209 in
   [`original-bugs.md`](original-bugs.md), `fix.popup.colony_numbers`).
2. **Extra icons** when `k` = 1: `P` as pollution icons (the "shipped in" picture of industry, entry 9 / 13 for tens);
   when `k` = 0: `|n1|` as industry icons (race with industry upkeep). When there are any: one empty slot after them.
3. **One empty slot, always.**
4. **Net part** `|n|` (not for industry): if `n > 0` (food shipped in): the shipped-in pictures of kind `k`, then
   `max(0, u - (n + g))` shortage icons (the shipped-in picture with a one pixel outline of colour 0xED in a 30 x 30
   bitmap, picture at (1,1); *verified* 2026-12-24, #920: two colonies whose empire has too little food, every pixel equal to the remake's); otherwise `|n|` ordinary icons of kind `k`.

**Squeeze:** `pitch = min(20, max(1, 167 / count))` with 167 = 301 - 128 - 20 / 3 and `count` = all tens and units of the
four counts (incl. the net and shortage ones) + 1 when `n != 0` (not industry) + 1 when there are extra icons; the empty
slot that is always drawn is not counted. The same function squeezes the population rows (start 310, limit 510, pitch
30: `min(30, 190 / count)`, 8 icons give 23, verified).

*Verified against three captures (colonies of pop 15, 3, 4):* surplus with a ten icon (16 made, 15 eaten, 1 kept: ten icon + 5 units,
gap, 1 unit), industry 16 with pollution 1 (ten icon + 6 units + one pollution icon), shipped-in food (2 or 3 bright
icons, gap, one dim icon) and the BC row (3, gap, ten + 2); all pixels of the rows equal. A food deficit without shipping
(`n` = 0) is only the output as bright icons. The industry-icons-in-the-food-row rule comes from the code and from the
save values of a colony with industry upkeep, not from a capture.

## System panel (verified 2026-12-19, #244)

The left part of the top panel shows the five orbit slots of the star (star bytes +0x4A + 2s, 0xFFFF = empty), one line per slot,
24 px apart from y 24. In every line: the mark `COLSYSDI.LBX` 65 centred at (9, line + 12), also for an empty orbit; the body centred at
(22, line + 14): planets 11 + 5 x climate + size (climate of a colony: its byte +0xE2, else the planet's byte +8), gas giant 62, asteroids 63;
the text from (35, line + 7), font 1, wrapped at 82 px. The colony's own line has the 6-frame mark 64 (a frame per 50 ticks of 1/100 s) on top.

Text: free planet E 0x2C (size, climate, gravity, minerals, nothing); colony E 0x29 (owner's race, gravity, minerals, E 0x08 with population and
maximum) in the owner's empire colour; gas giant / asteroids E 0x46 with E 0x132 / 0xBA. Size words E 0x1F6, 0x25C..0x25F; gravity E 0x169, none, 0x25B;
minerals E 0x222, 0x1A7, none, 0x1C2, 0x223; the climate words are those of the planets list (the routine also fetches ten
abbreviations and never uses them).

## Verification (2026-12-15)

Captures: headless DOSBox Staging instances 11 and 12 (English 1.31 install), the sample save at stardate 3500.1
(36 stars) and two edited copies (local only): **A** colony 2 with 28 buildings + 4 satellite ids + 3 houses; **B**
the colony's planet turned into type 5 / scenery 0, 3 buildings and one pop made unemployed (job flag bit cleared).

| Check | Result |
|---|---|
| palette base = `FONTS.LBX` entry 2 (+ stars colour 0 + backdrop part 0..79) | 96.9 % of the backdrop rows y 155..280 equal; all other differences are the sprites/panels drawn later |
| backdrop = `COLONY2` 49 under `PLANETS` `type*3+scenery` (entries 26 and 15) | the wrong neighbour entries give 0.6 % |
| building grid emulation (RNG seed = colony index, algorithm above) | start colony and variant A: all visible colour pixels of all building pictures equal (7,933 / 7,933; 58,616 / 58,616) |
| pop pictures and positions | 8 / 8 icons equal |
| BC / food / industry / research icons | unit icons and the BC ten icon equal at the stated places |
| government icon, satellite pictures and places (incl. the replacement rule), CHANGE / RETURN / LEADERS buttons | equal |
| panel frame choice (5 vs 6) | 5: 89.9 % vs 84.6 % without an unemployed pop; 6: 91.0 % vs 90.4 % with one |
| opening path | star click -> star system popup -> click the own planet -> colony screen; RETURN -> list or map |

## Verification of the texts (2026-12-19, #244)

Whole pictures, 640 x 480, without the 24 x 24 pointer picture (since #253 the translucent landscape pixels are compared too): **23 of 23 captures equal, no pixel different.** The start colony, the variants A and B, twelve colonies of an edited save
(mixed inhabitants, natives, androids, morale +30 / +7 / -8, officer at work and on his way, blockade, plague, boom, no farming, outpost neighbour, garrisons
0/2, 3/2, 14/7, nine kinds of items) and seven positions of the pointer. Test: `tests/ui/colony_screen_data_test.cpp`.

## Remake (issues #86, #244)

The remake's colony screen (`ui::ColonyScreen`, `docs/design/ui-screens.md`) draws all layers and texts: `colony_screen.cpp` the landscape,
panel and icon rows, `colony_panel.cpp` the texts and readouts; the numbers come from `save::to_colony_view` and
`save::to_colony_panel_view`. The grid uses `sim::Rng` seeded with the colony index, a generator of its own: opening the screen never
touches the simulation's generator, and leaving it fills an empty build list as the original does ([`build-queue.md`](build-queue.md), #199). BUY
sends the buy command (#184, [`build-queue.md`](build-queue.md)); CHANGE opens the build screen.

**Blend pixels (#93, 2026-12-15):** buildings and satellites are translucent pictures: their ground pads are blend
classes that darken what lies under them (the blend tables of `formats/lbx-images.md`), they are not colours. The
remake builds the tables from the font archive's blend colours and the screen palette (`render::make_blend_table`, one
per palette change) and `Surface::draw` applies them to translucent sprites; before, the pads were written as the
palette colours 0xF0..0xFF, bright purple. All translucent pixels of the captures are equal (2026-12-19,
#253). The build screen draws this landscape with other tables: [`build-screen.md`](build-screen.md) "Landscape". The rows (#94) and the population squeeze (190 px)
are exact (all pixels of rows and pops equal in six captures).

## Orders on the screen (#245)

*Verified* = compared with captures of the English 1.31 on 2026-12-19; *static* = from the code. The clicks on the population rows are in
[`colony-jobs.md`](colony-jobs.md).

- **Colonists in hand** hang at the pointer (RACEICON pictures, in the order of the list, and the mark COLONY2 picture on top). While a colony
  has idle colonists the frame's pictures without a job light up and the button of the box with the colonies stands under the panel. The rows
  do not name a colonist under the pointer then. A right click does nothing (*verified*).
- **System panel:** without colonists in hand a click on an own colony (no outpost) opens it; every other field does nothing. With colonists
  in hand the click sends them there: an own colony asks and reports as the colonies list does ([`colonies-list.md`](colonies-list.md));
  a body without an own colony gives a refusal (*verified*). A planet with a colony or an outpost is drawn by the climate in that
  record; an outpost's stays as on the day of its founding (V210, `fix.ui.star_and_planet_icons`).
- **Box with the colonies** (button under the panel; COLPUPS pictures 16, 17, 19, 20): six rows 38 pixels apart from y 54, name (15, y), colonists from x 148 with a pitch of 30 or
  283 / n, ordered by kind, conquest and job; one row is every own colony in the order of the records, the open colony included. It shares
  its scroll position with the colonies list ([`colonies-list.md`](colonies-list.md) "Scroll position"), so it opens at the end of the list until one
  of the two was scrolled; its bar takes clicks and dragging as described there. While it is open CHANGE and BUY are not drawn. A click on a row sends
  the colonists, CANCEL keeps them in hand. **The box has no key:** Escape, Up, Down, Page Up, `+`, `-` and the space bar do nothing (*verified* 2026-12-27, #1560, by
  the field table and by pressing them). CANCEL lights up while it is held, under the colonists at the pointer, and
  counts where the button is let go, after a slide onto it too (*verified*, six captures equal, 2026-12-23).
- **Picture under the boxes** (*verified*): under a refusal after a part of the colonists has left: the numbers from before, the population
  rows and the planets from after. Under the report of a trip: everything new, except that the button of the box with
  the colonies is still there and, when no question was asked before, that the planets show their old population and the panel is still the
  one for idle colonists; after a trip chosen in that box the button is gone and the satellites are not drawn.
- **Selling a building:** a click on a building or satellite. Not for sale: the capital (9) and, in the grid, the houses (picture ids 3, 14, 40, 41)
  and the ruin (8). One sale per colony and turn (u16 at colony +0x167 = the stardate of the last sale; a second click, on a building or a satellite, gives the notice
  E 0x243, *verified*), otherwise the question E 0x107 with the refund (half of the cost, rounded down). The building goes as if destroyed in a battle,
  with its effects on other buildings and the population limit; the draws of that are not the game's (the screen runs on a generator state of its own). YES removes the building, adds the money, recalculates the colony; the
  place shows a ruin until the screen is entered again, a sold satellite makes the screen place everything anew. A right click on a building
  shows its description ("Boxes").
- **The yard sold while a ship is refitted in it** (*verified* 2026-12-26, a battleship with its officer aboard): the question names only the price. With YES the list loses the refit and the ship is gone at once (mode 5), without a word. **Its officer
  keeps the post on the lost ship:** status 1 and the ship's number stay, also after the turn, the officers' page names the lost ship under the portrait, and the pay goes on. POOL sets the officer free.
- **Keys** (*verified*): `<` next colony and `>` previous colony (in the order of the records), `a` auto build, `b` BUY, E 0x158 LEADERS, Escape
  RETURN. The letter of the CHANGE button does nothing: a hidden field with the same key (a check for a cheat word) is registered before the
  button. Enter is a click at the pointer, on every screen looked at. The remake does the same in Classic; in Remake mode Enter leaves the
  screen like RETURN, because a key that clicks whatever lies under the pointer surprises (a building can be put up for sale with it).
- **LEADERS** opens the leaders screen at the star; with a leader at the star his portrait is the button. RETURN recalculates the
  whole empire, also after a visit without an order, and the screen is entered again with the new numbers (*verified*; the remake sends the visit
  as the order `leaders P` without a step).
- **At most 42 colonists work in a row** (a row with more than 41 takes nobody): never reached, because a colony has at most 42 colonists and those in
  hand belong to them (*static*).

## Boxes (#264)

*Verified* = the boxes of eight colonies under three governments (English) and two (German) compared pixel for pixel, 2026-12-19.

**Text box** (0xA5EBF): the box of the turn summary in the colours of the colony screen; title font 5 centred at box x + 190, y + 11; text font 3 from
(x + 20, y + 42), measured in 339 pixels and then printed in the width of the widest line (the breaks stay, a hyphen at the end of a line can stand
further right, [`formats/lbx-text.md`](formats/lbx-text.md)). It grows to 339 rows of text. A left click and Escape close it, letters and Space do
nothing (*verified* 2026-12-26 with two numbers and the description of a building, English).

**Where the numbers come from:** a click on a number's field lists its parts, title in R (string table R) as below. A line is
tab, value, tab, words; the tab stops are 15 and 65 pixels from the text's left edge, the list ends with an empty line and the total. Only parts that
are not zero are listed. While the event that stops production rages the four production boxes say R 0.

| Number | Title | Lines in order |
|---|---|---|
| morale | R 9 | values in percent = 5 x the field. Government R 3 (with R 1 behind it when governments 0 and 1 have no barracks), always; no capital R 4; mixed races R 5 (written without a plus); building 2 (only without 22); 22; technology 147; building 20; technology 195; building 31; leader R 7; total R 8. Governments without morale: only the sentence R 2 |
| money | R 41 | taxes R 36; morale R 18 / 19 (good / bad); the planet's special R 37; leader R 7; the technology that raises income, under the name of building 18; building 29; 39; government R 20; trade goods R 38; taxed industry R 39; total R 40 |
| food | R 23 | all in half units, shown divided by 2: farmers R 10 (the ground's value); water dwellers R 11; per race, the last empire first, race name + R 6; natives R 12; androids R 13; technologies by falling number; buildings by falling number; then the shares below; building 21 (+2); 43 (+4); food made from industry (building 16); total R 22 |
| industry | R 30 | workers R 24; races; androids; technologies; buildings (36, 12, 7, 4); shares; building 33 (one per colonist), 7 (+5), 36 (+10), 12 (+15); deep mining (building 34 + R 25); pollution R 26; industry made into food R 27 (-2 each); taxed R 39; total R 29 |
| research | R 35 | scientists R 31; the planet's special R 32; the technology of the owner's race R 33; races; androids; technologies; buildings (35, 30, 19, 4); shares; building 35 (+5), 30 (+10), 19 (+15), 6 (+30); total R 34 |

*Shares* depend on the sum of a job's base values and are counted in parts of 20 (food 40): gravity R 15, conquered colonists R 16, blockade R 17
(food and industry), morale R 18 / 19, government R 20 / 21, leader R 7. They are printed as a decimal fraction of at most five digits.

Two slips in the texts (U9 in [`original-bugs.md`](original-bugs.md)): the fraction loses the zeros after the point (a share of 1/20 reads
".5" instead of ".05"), and the research total counts the special of the planet (kinds 10 and 11) once more, in twentieths per scientist.
The original also writes that total into the colony (+0xEB) until the next recalculation; the remake's box never changes the game. `fix.popup.colony_numbers` prints both right.

**Description** (right click on a building or satellite; not the houses and the ruin, but the capital): the building's name and its help record
(`sim::kBuildingHelpRecord`) in the text box.

**Garrison** (a click on the troops): the frame of the ground combat's result at (2,329), the landscape under it dimmed in (3,330)-(261,473). From
(11,339), 11 pixels apart, font 2: the items that count in a defence with their value, right aligned to x 257. Below, three columns centred at a quarter,
half and three quarters of the width: vehicles, infantry, militia (a fifth of the colonists who are not conquered) with their picture in the owner's colour, count, hits
and strength; a kind without units has its column too. The numbers are the defender's side of a ground combat without an attacker
([`combat.md`](combat.md)). A left click closes it; it has no key ([`input-fields.md`](input-fields.md) "Boxes").

**Conquered people** (colony +0x12F: 4 = nobody asked yet, 3 = they become citizens, 0 = they are killed, one each turn): the question E 0xB4
opens over the screen when the state is 4 and a conquered colonist or an android lives in the colony, before any notice. YES sets 0, NO sets 3,
then the colony is recalculated. The governments 4 and 5 are not asked: they always get 3. While people are killed the title flashes (E 0xB5) and a click on the title row asks again, so the
killing can be ended; a colony at 3 is never asked again. *Verified* with saves before and after for four cases (order `TreatConquered`). When the last conquered
colonist is gone the state goes back to 4 ([`economy.md`](economy.md)).

**Notice on entry** (0xc035e, only called by the colony screen; #315): colony +0x123 holds what the colony has to tell: the
queue code of the item the turn completed with nothing behind it in the queue (E 0x39 with planet and item; also a refit, a ship, and -3 = the
housing is full), or -39 colonised (E 0x40), -40 conquered (E 0x41), -41 set free (E 0x42). When the player's own colony screen opens, also by the
next / previous buttons, a notice box tells it, after the question about conquered people. Closing the box writes -1; until then the code stays, so
a save made before the colony was looked at still has it. When the question was answered just before, the picture under the notice
has the new numbers but no satellites. *Verified* 2026-12-22 in the running game: the memory before and after the box, 27 pictures (nine codes, a refit,
governments, both answers) equal but for the flashing orbit marker, and the save after a whole turn.

## Not yet covered

- The shortage icon of the production rows (outlined shipped-in picture) and the industry icons of the food row: from the
  code, no capture yet.
- Planets without a colony (`display_mode` 2) and AI colonies viewed through a scan. The galaxy-map box (`display_mode` 1) is never reached in 1.31:
  its field is not registered.

## Code labels (own names, `labels.csv`)

colony_screen_run 0xc058a, colony_screen_draw 0xbed21, colony_screen_open 0x8310e, screen_dispatch 0x1049b,
colony_anim_select 0xbba8e (picture choice by kind), colony_bldg_grid_build 0xbc30b, colony_bldg_grid_insert 0xbc05e,
colony_bldg_replacement_slot 0xbbfae, colony_bldg_grid_sort 0xbbdc9, colony_bldg_find 0xbbd37, colony_bldg_draw_order
0xbebae, bldg_grid_draw 0xbebdc, colony_bldg_draw_one 0xbea33, colony_bldg_picture 0xaf6dc,
colony_bldg_effective_frame 0xbc8a6, sat_list_draw 0xbe366, colony_satellite_picture 0xbe306,
colony_satellite_anim_index 0xbbbba, colony_satellite_is_replaced 0xbc21b, colony_roads_init 0xb5fbe,
colony_roads_build 0xb6099, colony_roads_draw 0xb6255, colony_veggies_build 0xb6977, colony_veggies_draw_cell 0xb6b95,
colony_veggie_type 0xb66d0, colony_top_panel_background 0xbd3e3, colony_title_population_draw 0xbd434,
colony_officer_draw 0xbd26c, colony_military_draw 0xbd1fb, colony_production_icons_draw 0xbce5e,
colony_production_row_draw 0xb55cf, colony_pop_icons_draw 0xbcd70, colony_pop_row_draw 0xb4ef6, colony_pop_picture
0xbb4a9, colony_morale_draw 0xbd3c1, colony_current_production_draw 0xbdd2f, colony_production_bar_draw 0xbda57,
colony_screen_fields_add 0xbf01b, colony_morale_box 0xddefb, colony_money_box 0xe08c8, colony_food_box 0xdeb1d, colony_industry_box 0xdf518,
colony_research_box 0xe03c3, colony_fraction_text 0xdda36, colony_garrison_box_run 0xcf1e0, colony_garrison_box_draw 0xcf0d9, colony_conquered_ask 0xcd969, colony_system_panel_draw 0xc49c9, colony_first_unemployed 0xb9ad7,
colony_screen_palette_apply 0xbf55a; data `bldg_grid` 0x17aafd, `sat_list` 0x19799c,
`bldg_catalogue` 0x176b45, `bldg_slot_points` 0x17afac, `open_colony_index` 0x1977a8, `colony_star_handle` 0x1977b8,
`colony_planet_handle` 0x1977bc, `colony_full_draw` 0x17aaca, `colony_valid` 0x17aac9, `colony_display_mode` 0x17aac8,
`screen_args` 0x191830, `screen_id_current` 0x191a08, `screen_id_return` 0x191a10, `road_nodes` 0x196564, `plant_records`
0x196040. DOSBox linear address = data VA + 0x21e000.
