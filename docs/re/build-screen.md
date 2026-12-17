# The build screen, the notice box and the question box: layout, texts, editing

Status 2026-12-17 (issue #193). How the 1.31 original draws and handles the build screen (screen 0x19, behind CHANGE on
the colony screen and the queue text of the colonies list) and its two kinds of boxes, in own words with own names
(`labels.csv`). What the screen *does* to the queue (working copy, OK, BUY, rules) is in [`build-queue.md`](build-queue.md);
this page is the picture, the texts and the clicks. Sources: static reading of the 1.31 EXE in Ghidra (a private copy of
the shared project) and headless DOSBox Staging 0.83.1 captures of the English 1.31 install; the remake
(`ui::draw_build_screen`, `ui::BuildScreen`, `ui::draw_notice_box`, `ui::draw_confirm_box`) was compared with the
captures **pixel for pixel** (below). No game texts here: strings are named by their table and number; the texts come
from the player's own data at run time.

**Marks:** *verified* = every pixel of the remake equals a capture (data-gated test
`tests/ui/build_screen_data_test.cpp`); *static* = read in the code, not compared; *hypothesis* = a guess.

## Opening and leaving

CHANGE on the colony screen (`COLPUPS.LBX` 1, 62 x 22 at (519, 123)) and a click on the **queue text** of a colony row in
the colonies list (field x 512..597, the row's height) open it (*verified*: the list opens it, the colony screen's CHANGE
opens it). OK and CANCEL return to the screen that opened it (the stack's pop). Escape and a right click are CANCEL;
the hot keys `<` and `>` (previous / next colony of the owner) and `B` (BUY) exist (*static*; the remake has `B`, not the
arrows yet).

## Drawing order (one full pass, *verified* for the start colony and for an edited queue)

1. Clear to colour 0, then **the colony's landscape in the colony screen's palette**: the backdrop picture
   (`PLANETS.LBX` type * 3 + scenery, palette part 0..79 applied), the roads and the building grid (the buildings with
   their blend pixels). **No stars, no satellites** (*verified*: the sky and the satellite spot of the colony screen are
   empty here). Roads and plants are not drawn by the remake yet (the same gap as the colony screen): the strip below the
   horizon differs in a few hundred pixels per capture.
2. **Interlaced gray scale of the whole page** (`interlaced_gray_page`): for every colour index `i` of the palette *as it
   is now* the brightness `lum = (r + g + b / 2) mod 256` of its 6-bit values; **even rows** become palette index
   `0xF6 + 9 * lum / 158`, **odd rows** `0xF4 + 10 * lum / 158` (integer division). The two ramps are indices 0xF4..0xFE of
   the frame's palette (dark blue-grey steps), which gives the scan-line look.
3. The frame picture's palette part (**all 256 colours**, `COLBLDG.LBX` 0) replaces the palette (so the ramp gets its
   colours), the blend tables are rebuilt, and the rectangle **x 202..463, y 304..470 is darkened** to the blend class 0
   (the queue box).
4. The frame picture `COLBLDG.LBX` 0 (640 x 480) at (0, 0): panels, bars, the grid box of the item preview and the dimmed
   buttons.
5. The title (E string 0xD2, a format with the planet name): **font 3**, shadow style, centred at x 332 (box x 235, width 194),
   glyph top **y 311**. The planet name is the star name and the numeral of the planet's place among the star's planets;
   the numeral "I" is replaced by the word of H string 0xA0 (the colonies list shows the plain numeral; planet name
   routine with its flag set).
6. The two lists, the seven queue lines, the selection panel, the buttons.

## Texts: fonts and colours

The text style is **shadow down** (outline style 1) in black. Colour tables (palette indices, slots 0, 1, 2; the glyph body
uses slot 1): **bright** `B8 BB BA` (orange: items in the queue, the right list, the panel), **dim** `B7 CB CA` (building
list entries that are *not* in the queue, right list entries the colony cannot build). The glyph spacing is the font's own
(2 pixels for the fonts 3 and 4).

| Text | Font | Position | Notes |
|---|---|---|---|
| building list | 4 | x 13, y 20 + 19 i, width 171 | left aligned |
| ship list | 4 | x 485, y 20 + 19 i, width 138 | gaps (-9) draw nothing |
| queue slot i | 3 | centred at x 332, glyph top y 335 + 20 i, width 251 | empty slots draw nothing; the repeat marker draws its name |
| panel title | 4 | x 306, y 21 | width 156 |
| cost lines | 4 | x 306, y 21 + 13 k | k = 2 for the first, then 3, 4 |
| description | 3 | x 209, y 119, width 248 | 15 pixels between lines, see below |

A long list shrinks: its pitch is `(469 - 13 - 19 / 3) / count` (at most 19, at least 1) and the font drops by two sizes
(by three when the pitch is 14 or less) (*static*).

**Cost lines** (the order is *verified*; formats with one number each): the cost (E 0xF2; the colony's price of the item,
`Economy::item_cost`), for buildings the upkeep (E 0x16F), the build time (E 0xD3), and the turns left
(E 0x220) **only for the item the colony builds now** (the colony record's slot 0, not the working copy's: with the spy
added in front, no turns line). **Build time** = 1 when the colony's industry (+0xE9) covers the cost, 10000 without
industry, else `cost / industry + 1` (integer division; a spy at 6 industry gives 17, *verified*); turns left follow the
colonies list's turn count (net industry, 1 once bought).

**Description** (*verified* for the item with a description in the capture): the text of the item, left aligned in a
248-pixel box with the **one-pixel glyph gap** (font 3's own gap is 2), a **space advances by its glyph only** (no gap
after it), words wrap greedily, and every line but the last is **justified**: the missing pixels are added to the first gaps
(a line one pixel short gets one extra pixel in its first gap). Sources: trade goods = `MAINTEXT.LBX` entry 12,
housing = entry 13; buildings, the spy and the special pops = **help record** n of `HELP.LBX` entry 0 (text from offset
103; the language's `*_HELP.LBX`): building id -> record is the u16 at +6 of the building table (`kBuildingHelpRecord`,
49 numbers), special pops -4 / -5 / -6 = records 6 / 8 / 7, the spy 166, the freighters 69, the automatic designs -12 / -17 /
-11 = 41 / 109 / 189 (*static*).

**Item picture** in the grid box (x 203..290, y 9..109): trade goods draw `COLONY2.LBX` 7 at (235, 54) (*verified*); the
other items draw animated pictures (the spy and the buildings) that the remake does not draw yet (a documented gap, the
capture comparison ignores the box).

## The lists (*static*, the contents *verified* for the start colony)

- **Building list:** trade goods (-2), housing (-3), then every building id 1..48 except 11 for which the build check
  answers 1, sorted by the building's name (a plain character compare of the name strings, the original's library sort).
- **Ship list:** building 11 while fewer are queued than the star has free planets and the check says 1;
  freighters (-15) when the technology flag (player +0x15C) is 3 and the check allows; then, when the empire has designs
  (player +0x324 > 0) and the shipyard flag (+0x5A0): the automatic colony ship (-12, technology +0x140), outpost ship
  (-17, +0x184), transport (-11, technology +0x1D4 and the colony's +0x14C building); a gap; the design slots -50..-54 whose
  name is not empty (with Tactical Combat off a hull class 4 design only with the technology at +0x1D1), the item -16 with
  Tactical Combat off and technology +0x14E; a gap; the special pops -4, -5, -6 and the spy -7 where the check is not 0.
  Design slots the colony cannot build now (check not 1) are drawn dim. The remake keeps the lists in
  `sim::BuildScreenView` (`building_ids`, `ships`).

## Buttons and fields

COLBLDG.LBX 1..6 are the buttons: CANCEL (1, 62 x 19) at (493, 447), OK (3, 64 x 19) at (560, 447), AUTO BUILD (2, 134 x
22, two frames: off / on) at (490, 342), REPEAT BUILD (6, 113 x 21, two frames) at (503, 411); REFIT (4) at (492, 379) and
DESIGN (5) at (561, 379) exist only with Tactical Combat **on** (the frame has them dimmed otherwise). The mouse fields:
building list rows x 13..184 from y 20, ship list rows x 485.. from y 20 (pitch as above), queue slot i = x 207..458,
y 329 + 20 i, 22 high. Hot keys: Escape, `<`, `>`, `B` (BUY). *Verified*: the pictures and positions (every pixel of the
buttons equal); *static*: the field rectangles (the remake's clicks were checked against the case results below).

## Editing (the original's input handler, *static* with the earlier live runs of [`build-queue.md`](build-queue.md))

- A building-list entry not in the queue is appended at the first empty slot, one in the queue is **removed** (toggle). A
  ship-list entry is appended (repeatable). No empty slot: the notice of E 0x188. Building 11 more often than free planets:
  E 0x232. The bought first item cannot be removed or moved, nor can anything move before it: E 0x23A.
- A queue-slot click **picks the item up** (an empty slot cannot be picked), a click on another slot moves it **before** that
  slot (the item is inserted at the target's index of the squeezed queue: moved from before the target it lands behind it),
  a click on the picked slot removes it. A repeat marker moves and is removed with its item; deleting the marker deletes the
  item. With an item picked, a click on a list entry inserts the new item before the picked slot.
- REPEAT BUILD, then an entry: the item followed by the repeat marker. AUTO BUILD toggles the flag.
- After every change the empty slots are closed up. **OK:** while trade goods, housing or a repeat marker stand before
  another item, the question of E 0x3B (a format with the item's name twice) is asked; YES deletes every such marker item, NO keeps the queue; the queue is committed either way
  (*verified* in the running original). The remake sends the working copy as `SetBuildQueue` through the command layer.
- BUY (`B`) commits the queue and runs the checked buy; the original then stays on the screen, the remake closes it after
  the box (its view of the colony would be stale), a deliberate difference until the screen can refresh its view.
- **Not modelled:** the confirmation for special pops above the population limit, REFIT and DESIGN, the next / previous
  colony arrows, new ship items (below).

## Ships in the queue (follow-up)

A design or automatic design clicked in the ship list takes a free **ship record** at once (mode 6, design copy) and queues
its code (-100 - slot); deleting it frees the record (mode 5, destination 0xFFFF) and asks first when it is a refit. The
record creation copies the design (hull, drive, weapons, systems, name) and its officer, which needs the design
screen's port and the ship table's bookkeeping: **not small enough to port in this issue**. The remake draws those list
entries and shows the original's notice (E 0x244) when one is clicked; `SetBuildQueue` still refuses them
(`unsupported`). Follow-up issue: port the ship record creation (mode 6) and the release (mode 5) so that
`SetBuildQueue` can queue designs and the automatic designs.

## The notice box (`TEXTBOX.LBX`, *verified*)

A message with a CLOSE button, used for the refusals. Pictures: top (entry 0, 380 x 42), body (1, 380 x 373, only the
frame strips are opaque), bottom (2, 380 x 43), CLOSE (3, 108 x 19, two frames). Layout for a text of `n` lines of font 3
(13 high, lines 15 apart; the text height is `15 n - 1`): box x **130**, y `(480 - (text height + 85)) / 2`, the interior
filled with a three-row pattern of dark greys (rows `(y - (top + 5)) mod 3` = 0, 1, 2 use the colours (20,20,20),
(20,20,32), (36,36,36) of the colonies list's palette; the remake takes the closest colours of the screen palette), then
the top at the box's top, the body clipped to the text height from y + 42, the bottom after it, CLOSE at
(x + 158, y + text height + 58). The text is **left aligned**, the block centred by its widest line in 362 pixels from
x + 8 (`left = x + 8 + (362 - widest + 1) / 2`), the first line's glyph top at y + 33, font 3 with its standard spacing
(2 pixels after every glyph, the space included), colour slots = the box palette's ramp 0xA6, 0xA8, 0xA7 looked up in the
screen palette (the picture's colours are mapped to the closest screen colours). Any click or key closes it (the
original's box is modal; over the galaxy map the box sits at x 84). Compared over the colonies list with the BUY refusal
with 338 BC missing: **every pixel of the box equal**.

## The question box (`CONFIRM.LBX`, *verified*)

Box picture entry 0 (313 x 227, own palette) at **(161, 117)**, YES (entry 1, 54 x 24, two frames) at **(235, 302)**, NO
(entry 2, 55 x 24) at **(345, 302)**; the mouse fields are 52 x 22 at the same corners. The text is wrapped to 224 pixels in
font 4 (the original picks a smaller font while the text is taller than 126 pixels; not modelled), lines 17 pixels apart,
each line centred in x 206..429, the block centred in the 126 pixels from y 152 (`top = 152 + (126 - height) / 2`), colour
ramp base 0xE6 (slots 0xE6, 0xE8, 0xE7) in the box's palette looked up in the screen palette. The keys Y / N / Enter / Escape
answer. Compared over the build screen: every pixel of the box equal except 14 pixels of the bottom row (the capture shows
the screen under the box there; ignored by the test).

## BUY, notices and the question (`colony_buy_checked`, *static*, texts of E strings)

In this order: already bought this turn (+0x12C non-zero) -> E 0x24A; the star blockaded for the buyer -> E 0x239; the first
item trade goods or housing -> E 0x238; cost to buy of 0 or less: an empty first slot -> E 0x24B, any other (a finished
item) -> E 0x242; too little money -> E 0x234 with the missing BC (*verified*: 338 BC short); a failure of the buy
check -> E 0x1B0; else the question of E 0x10D (a format with the cost to buy, then the production bought; *verified* in the earlier
runs); YES pays. The remake's `buy_flow` does exactly this for the colony
screen's BUY, the colonies list's BUY buttons and the build screen's `B` key; the sim's `preview_buy` supplies the numbers.

## Verification

- `tests/ui/build_screen_data_test.cpp` (`OPENMOO2_BUILD_CASES`, 2026-12-17): the start colony's screen, the screen with an
  edited queue (spy, trade goods, housing, freighters), the question box of OK over it and the BUY refusal notice over the
  colonies list are compared with the captures of the original: **every pixel equal** except the mouse pointer (in the
  capture), the animated item picture of the spy, and the strip below the horizon (roads and plants, not drawn yet:
  ignored by rectangles), and the 14 box pixels named above.
- The same test replays clicks into the build screen and compares the command it sends with the order whose result the
  original's saved records equal ([`../design/commands.md`](../design/commands.md) "Verification"): the clicks of the first
  earlier case (housing added, spy and freighters appended, spy moved first, housing removed, OK, YES) give
  `build-queue 0 2 0 -7 -15 -1 -1 -1 -1 -1`, a click sequence that deletes trade goods gives the spy-only queue.
- End to end through the remake's screens (headless, `--input-script`): colonies list, click the queue text, the build
  screen opens, three clicks, OK, the question, YES, the list shows the new queue.

## Code labels (own names, `labels.csv`)

build_screen_draw 0xb3cf7, build_buildings_list_draw 0xb04fd, build_ships_list_draw 0xb0663, build_queue_draw 0xb306f,
build_selection_draw 0xb3328, build_active_highlight 0xb1458, build_cost_lines 0xb3b56, build_maintext_print 0xafa5c,
build_help_print 0xafb0d, build_time_turns 0xbdbb9, build_turns_left 0xbdc93, build_list_fit 0xb4e64, interlaced_gray_page
0x1382bf, palette_apply_picture 0x12b79d, darken_fill 0x1298de, notice_box_run 0xa5ebf, confirm_box_run 0x77658;
data: colour tables at 0x17a7ad (bright) and 0x17a7b5 (dim), the working queue 0x17a8ac, the building list 0x17a7ce
(count 0x17a83a), the ship list 0x17a83c (count 0x17a8a8), the list pitch shrink 0x17aab9.
