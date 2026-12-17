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
the hot keys `<` and `>` (other colony, below) and `B` (BUY) exist (*static*; the remake has all three).

## Drawing order (one full pass, *verified* for the start colony and for an edited queue)

1. Clear to colour 0, then **the colony's landscape in the colony screen's palette**: the backdrop picture
   (`PLANETS.LBX` type * 3 + scenery, palette part 0..79 applied), the roads and the building grid (the buildings with
   their blend pixels). **No stars, no satellites** (*verified*: the sky and the satellite spot of the colony screen are
   empty here). Roads and plants are drawn as on the colony screen ([`colony-screen.md`](colony-screen.md) "Decoration",
   *verified* #196); see "Landscape" below for the one residual difference.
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
the **spy** draws `RACEICON.LBX` entry `race * 13 + 11` (race = the player's race byte +0x25) centred at (244, 56) (half the
width / height off the point; *verified*, frame 0, every pixel of the screen equal, #196). Special pops (-4 / -5 / -6) use
the same archive through the people picture routine (entries 0xA9 / 0xAA / a race-based number), housing and the buildings
the building picture centred in the grid box, ships their segment pictures (*static*, not drawn by the remake yet).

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
DESIGN (5) at (561, 379) exist only with Tactical Combat **on** (the frame has them dimmed otherwise; see "REFIT and DESIGN"). The mouse fields:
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
- **Other colony** (`<` / `>`, *static*, #196): the hot keys of E strings 0x8B (`<`) and 0x8C (`>`). The search steps from the
  current colony index to the next one (`<`) or the previous one (`>`, from 0 to the first slot past the colonies) until a colony has
  the same owner and colony byte +6 = 0, or it is back at the start. The queue is committed like OK **without** the question
  (auto flag stored, dropped ships released), then the screen reopens for the found colony (the same one when it is the only
  one). The remake: `save::next_colony_of_owner`, the screen commits and replaces itself.
- **Escape / CANCEL / right click** first leave a mode (picked slot, REPEAT BUILD, DESIGN) and only leave the screen when no mode
  is active (*static*); the remake does the same.
- **Not modelled:** the confirmation for special pops above the population limit, the REFIT popups. Ship items: see "Ships in the
  queue" (#195).

## REFIT and DESIGN (Tactical Combat on; #196)

*Verified* in the running original (headless, 2026-12-17, start save with the Tactical Combat byte cleared):

- **DESIGN** switches to a mode (the mouse pointer changes; every design slot of the ship list is then drawn **bright**, also
  the ones that are dim otherwise). A click on a design slot (queue codes -50 .. -99) opens the **ship design screen** on that
  slot (the n-th entry = slot n) and leaves the build screen's working queue in place; CANCEL there returns to the build
  screen with the mode gone. Clicks on other ship entries and on the building list do nothing in the mode. The remake opens
  its read-only design screen the same way (`BuildScreen::OpenDesign`).
- **REFIT** needs the technologies at player +0xDA and +0xDB (both researched, value 3): without them the notice E 0x244
  appears (*static*). With them it opens the popup "select ship to refit" (*verified*: a 5 x 3 grid of the ships at the star with
  a scroll bar and CANCEL; second step *static*: a list of the empire's design slots with the ship's hull class, or straight to
  the design screen on the scratch slot 5 when there is none). The chosen ship goes into the queue as a refit (mode 4, price
  `build_refit_price`). The popups are **not modelled**; the remake shows the notice without the technologies and does nothing
  with them (follow-up issue).

## Landscape (roads, plants; #196)

The roads and plants of the colony screen are drawn first, in the colony palette (see [`colony-screen.md`](colony-screen.md)).
Compared with the captures of the build screen, **every pixel is equal except 498 of 307,000 (0.16 %)**, all of them on
translucent pixels (shadows of plants, road edges, ground pads of buildings; the tests ignore exactly the translucent
pixels). *Hypothesis:* the original maps them through the blend table it had built earlier (from another palette state) and a
few colours land on a neighbour; palettes tried: the colony palette with the panel part (identical), the build frame's,
the base without the backdrop part, the colonies list's, faded versions (all worse).

## Ships in the queue (#195)

Static (decompiled `build_queue_add`, the record creation, the release and the production step); the effect of the
record creation is the same one the AI planner uses (`ship_spawn`, oracle-verified in #127). A data-gated comparison
with the running original is *not done yet* (see Verification).

**Click on a design or automatic design in the ship list** (`build_queue_add`, the first empty slot must exist):

| Item | What happens | Status |
|---|---|---|
| design slot (-50 .. -99) | the colony's build check (`econ_can_build`) must say yes, otherwise the notice E 0x245 / E 0x237 (no technology / not buildable); then a ship record is created from that design slot | static |
| colony ship (-12), transport (-11), outpost ship (-17) | the matching support design is written into the empire's **design slot 5** (the sixth design, a scratch slot), then a ship record is created from slot 5 | static; the AI port's design loader is oracle-verified for kinds 1 and 2, kind 4 is read from the disassembly |
| largest hull (-16) | the build check of slot 5 (code -55) must say yes, then a ship record from slot 5 as it is | static |
| design screen entry (-13) | opens the design screen (`return_to_build_popup` flag set, the automatic-build flag stored); never an item | static |

The record creation (`ship_spawn` 0xaf7b4 called through `colbldg_create_ship` 0xaf76f with the empire of the current colony,
the design slot and the colony): takes the first slot of the **empire** (owner byte +0x63) that is free (mode 5) or beyond
the ship count (raising the count), clears the 0x81 bytes, copies the 99-byte design, sets owner (+0x5D, +0x63), the star
of the colony (+0x65), its coordinates (+0x67, +0x69), mode 0 and officer 0xFFFF (+0x74); with the ship-name option it also
builds the name (a counter per hull class at player +0x578 + 2 hull) - the text part is not modelled. The caller then sets
**mode 6** (under construction). The queue slot gets `-(slot + 100)`. No free slot: the notice E 0x21A and nothing is queued.
The remake (#198) counts the empire's free ship records when the screen opens (`BuildScreenView::free_ship_records`, the free ones and
the ones beyond the ship count; dropped ships of the colony's committed queue give theirs back) and shows E 0x21A at the click on a
ship entry that needs one; a command refused at OK keeps the screen open (the edits stay) and shows a notice (0x21A or the general
0x1B0).
The record is taken **at the click**, so the slot numbers follow the click order; the remake takes them in queue order
when OK sends the command (the slots may differ, never the contents).

**Release:** deleting a ship item (queue slot click twice, or a repeat marker's item) sets mode 5 and destination
0xFFFF when the ship is not part of the colony's committed queue; for a ship that is in it (and dropped), the commit
(`build_queue_release_ships`) releases it: an officer on board goes back to the pool
(`officer_to_pool` 0x944a3: the leader loses its target, status and flag 0, the ship its officer 0xFFFF), mode 5,
destination 0xFFFF. A refit (mode 4) asks first (not modelled).

**Completion** (the production step for a first item below -99, cost reached; `econ_apply_production`): unless the
record is a refit, a colony with building 38 (+0x15C) raises the ship's crew level (+0x71) by one and takes the new
level's experience from the crew table (+0x72). Mode 6 becomes 0 (in orbit); with a repeat marker behind it a **new
record** (slot 0 of the empire, then overwritten by a copy of the 99 design bytes, mode 6) takes the queue head, otherwise
the head is emptied. A refit (mode 4) becomes 0 and its cost field is recomputed (not modelled). Then: the record's
"built" flag (+0x80) is set, the star's byte +0x36 is cleared, a colony or outpost ship (kind +0x11 of 1 or 4) sets the
empire's bit in the star's byte +0x35, and the queue is closed up (leading repeat markers dropped). The turn messages
the original adds (item finished) are not modelled.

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
screen palette (the picture's colours are mapped to the closest screen colours). The ramp's base depends on the screen under the
box (`box_text_colours` 0xa64ab): 0xA0 for a notice (0xC0, 0xE0 for the other two box kinds) + 3 x the screen group, group 2 =
the colony screen, the colonies list, the build queue popup and the landing scene (so 0xA6 here), 1 = screen 10, 3 = screen 9,
0 = the rest (galaxy map, planets list: 0xA0, *verified* #205). Any click or key closes it (the
original's box is modal; over the galaxy map the box sits at x 84). Compared over the colonies list with the BUY refusal
with 338 BC missing: **every pixel of the box equal**.

## The question box (`CONFIRM.LBX`, *verified*)

Box picture entry 0 (313 x 227, own palette) at **(161, 117)**, YES (entry 1, 54 x 24, two frames) at **(235, 302)**, NO
(entry 2, 55 x 24) at **(345, 302)**; the mouse fields are 52 x 22 at the same corners. The text is wrapped to 224 pixels in
font 4 (the original picks a smaller font while the text is taller than 126 pixels; not modelled), lines 17 pixels apart,
each line centred in x 206..429, the block centred in the 126 pixels from y 152 (`top = 152 + (126 - height) / 2`), colour
ramp base 0xE6 (slots 0xE6, 0xE8, 0xE7) in the box's palette looked up in the screen palette. The keys Y / N / Enter / Escape
answer. Compared over the build screen: every pixel of the box equal (the 14 bottom-row pixels that once differed were the landscape's roads and plants under the corners).

## BUY, notices and the question (`colony_buy_checked`, *static*, texts of E strings)

In this order: already bought this turn (+0x12C non-zero) -> E 0x24A; the star blockaded for the buyer -> E 0x239; the first
item trade goods or housing -> E 0x238; cost to buy of 0 or less: an empty first slot -> E 0x24B, any other (a finished
item) -> E 0x242; too little money -> E 0x234 with the missing BC (*verified*: 338 BC short); a failure of the buy
check -> E 0x1B0; else the question of E 0x10D (a format with the cost to buy, then the production bought; *verified* in the earlier
runs); YES pays. The remake's `buy_flow` does exactly this for the colony
screen's BUY, the colonies list's BUY buttons and the build screen's `B` key; the sim's `preview_buy` supplies the numbers.

## Verification

- `tests/ui/build_screen_data_test.cpp` (`OPENMOO2_BUILD_CASES`, 2026-12-17, #196): the start colony's screen, the screen with an
  edited queue (spy, trade goods, housing, freighters), the question box of OK over it and the BUY refusal notice over the
  colonies list are compared with the captures of the original: **every pixel equal** except the mouse pointer (in the
  capture) and the translucent landscape pixels above. The question box is now equal to its last row (the 14 pixels were the
  missing roads and plants under its corners).
- **Ship items** (#195, 2026-12-17, headless original on the start save, colony 2): (s1) two frigate designs queued (the
  names showed the name option: design name, a space and the hull class's counter) and BOUGHT (30 production for 120 BC),
  (s2) a colony ship, outpost ship, transport and a destroyer design queued; saved right after the orders and after one
  turn with the generator pinned. The remake applies `SetBuildQueue` (and BUY) to the same save: after the orders
  **the whole colony table, the treasury and the whole ship table are equal** to the original's (the copies, the names
  with the counters 3 / 4 / 5 (colony ship, outpost ship and transport share the hull class 0 counter) and 0, design
  slot 5 holding the last support design, costs after the government discount); after the turn the finished frigate's
  record (mode 0) and the colony's queue, progress and buildings are equal; two bytes of the finished record differ
  because of later turn steps that are not ported (crew experience +0x72, step 27, and the "new this turn" flag +0x80,
  which the original's turn clears again). Not covered by a run: the repeat marker's copy, the crew training building,
  releases with an officer (unit tests only). The original's build screen also rewrites design slot 5 when it opens; the
  remake does not (a side effect of the screen).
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
