# The build screen, the notice box and the question box: layout, texts, editing

Status 2026-12-19 (issues #193, #208, #253). How the 1.31 original draws and handles the build screen (screen 0x19, behind CHANGE on
the colony screen and the queue text of the colonies list) and its two kinds of boxes, in own words with own names
(`labels.csv`). What the screen *does* to the queue (working copy, OK, BUY, rules) is in [`build-queue.md`](build-queue.md);
this page is the picture, the texts and the clicks. Sources: static reading of the 1.31 EXE in Ghidra (a private copy of
the shared project) and headless DOSBox Staging 0.83.1 captures of the English 1.31 install; the remake
(`ui::draw_build_screen`, `ui::BuildScreen`, `ui::draw_notice_box`, `ui::draw_confirm_box`) was compared with the
captures **pixel for pixel** (below). No game texts here: strings are named by their table and number; the texts come
from the player's own data at run time.

**Marks:** *verified* = every pixel of the remake equals a capture (data-gated test
`tests/ui/build_screen_data_test.cpp`); *static* = read in the code, not compared; *hypothesis* = a guess.

**Opening with Tactical Combat off** (*static*, 0xB4041, #1031): before anything is drawn the design of the largest ship class is made afresh with the
design routine of the computer players (0x56460; it draws random numbers) and stored in the sixth design slot (player +0x515), whether the class is known
or not. The game's own generator is put aside while the screen is open and comes back when it closes; the design's numbers start from the number of the colony whose
screen was shown before (0x1977A8: the colony and build screens, the landing, the ground combat and the bombing of an own colony set it, 0 after the program's start). *Verified*
2026-12-28 (#1972: the generator read after every click, a recorded game). Ship item -16 is built from that slot, so are the colony ship, transport and outpost ship after their click. `<` and `>` leave the routine and enter
it again. OpenMOO2: `sim::OpenBuildScreen`.

## Opening and leaving

CHANGE on the colony screen (`COLPUPS.LBX` 1, 62 x 22 at (519, 123)) and a click on the **queue text** of a colony row in
the colonies list (field x 512..597, the row's height) open it (*verified*: the list opens it, the colony screen's CHANGE
opens it). OK and CANCEL return to the screen that opened it (the stack's pop). Escape is CANCEL, a right click opens the help ([`build-queue.md`](build-queue.md));
the hot keys `<` and `>` (other colony, below), `B` (BUY), `E` (REPEAT BUILD, *verified* 2026-12-23), and with Tactical Combat on `R` (REFIT: the choice of the ship opens) and `D` (DESIGN: the pointer asks for the design; both *verified* 2026-12-25, #1036) exist.

## Drawing order (one full pass, *verified* for the start colony and for an edited queue)

1. Clear to colour 0, then **the colony's landscape in the colony screen's palette**: the backdrop picture
   (`PLANETS.LBX` type * 3 + scenery, palette part 0..79 applied), the roads and the building grid (the buildings with
   their blend pixels). **No stars, no satellites** (*verified*: the sky and the satellite spot of the colony screen are
   empty here). Roads and plants are drawn as on the colony screen ([`colony-screen.md`](colony-screen.md) "Decoration",
   *verified* #196); the translucent pixels: "Landscape" below.
2. **Interlaced gray scale of the whole page** (`interlaced_gray_page`): for every colour index `i` of the palette *as it
   is now* the brightness `lum = (r + g + b / 2) mod 256` of its 6-bit values; **even rows** become palette index
   `0xF6 + 9 * lum / 158`, **odd rows** `0xF4 + 10 * lum / 158` (integer division). The two ramps are indices 0xF4..0xFE of
   the frame's palette (dark blue-grey steps), which gives the scan-line look.
3. The frame picture's palette part (**all 256 colours**, `COLBLDG.LBX` 0) replaces the palette (so the ramp gets its
   colours), the blend tables are rebuilt, and the rectangle **x 202..463, y 304..470 is darkened** to the blend class 0
   (the queue box).
4. The frame picture `COLBLDG.LBX` 0 (640 x 480) at (0, 0): panels, bars, the grid box of the item preview and the dimmed
   buttons.
5. The title (E string 0xD2, a format with the planet name): **font 3**, shadow style, centred at x 332 (box x 235, width 194, y 309, height 17; a title that breaks is too high
   for it and is squeezed as a paragraph: blanks, letter spacing down to 2, the next smaller font; *verified* 2026-12-28 with French, Italian and Spanish data, #1757),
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
| ship list | 4 | x 485, y 20 + 19 i, width 138 | gaps (-9) draw nothing; ends at y 308 |
| queue slot i | 3 | centred at x 332, glyph top y 335 + 20 i, width 251 | empty slots draw nothing; the repeat marker draws its name |
| panel title | 4 | x 306, y 21 | width 156 |
| cost lines | 4 | x 306, y 21 + 13 k | k = 2 for the first, then 3, 4 |
| description | 3 | x 209, y 119, width 248 | 15 pixels between lines, see below |

**Fonts of the lists (verified 2026-12-19, #253, English and German):** a long list shrinks: its pitch is
`(bottom - 13 - 19 / 3) / count` (at most 19, at least 1; bottom = 469 for the buildings, **308** for the ships) and the font drops by two
sizes (by three when the pitch is 14 or less). Then the whole list takes the next smaller font while one of its names is wider than the
list (171 building list, 138 ship list); the space between the letters stays the font's own. With German data the longest ship
name makes the whole ship list one size smaller than with English data.

The **screen title** is a paragraph (0x1031C6: x 235, y 309, 194 x 17, centred): it is squeezed in the same steps as below, but only until it does not break into a second
line. A line may end where its last letter fits, without the space behind that letter, so a long title is a little wider than a queue line may be (*verified*
2026-12-27, #1757).

The **panel title** is squeezed only for buildings, trade goods, housing, androids, colony ship, outpost ship, the largest hull class and a repeat marker; the names of the transport, the freighters,
the spy, designs and ships are printed as they are and may run into the frame (0xB3328; *verified* with the Spanish transport, 2026-12-29, #2423). Classic does the same, the Remake squeezes all.

A **single text** that is too long (panel title, queue line) is squeezed instead: first its blanks get narrower, then the space
between the letters, then the next smaller font is taken (`render::squeezed_style`).

**Cost lines** (the order is *verified*; formats with one number each): the cost (E 0xF2; the colony's price of the item,
`Economy::item_cost`), for buildings the upkeep (E 0x16F), the build time (E 0xD3), and the turns left
(E 0x220) **only for the item the colony builds now** (the colony record's slot 0, not the working copy's: with the spy
added in front, no turns line). **Build time** = 1 when the colony's industry (+0xE9) covers the cost, 10000 without
industry, else `cost / industry + 1` (integer division; a spy at 6 industry gives 17, *verified*); turns left follow the
colonies list's turn count (net industry, 1 once bought). So the build time is one turn too long when the cost divides evenly, and too
short with industry upkeep; `fix.ui.build_time` counts it as the turns left of an item with nothing stored (#1706). With that
switch the turns left of a bought item at a production blackout read "never", too (#2204).

**Description** (*verified* for the item with a description in the capture): the text of the item, left aligned in a
248-pixel box with the **one-pixel glyph gap** (font 3's own gap is 2), a **space advances by its glyph only** (no gap
after it; every blank of the text is a gap of its own, so two blanks take twice the place), words wrap greedily, and every line but the last is **justified**: the missing pixels are added to the first gaps
(a line one pixel short gets one extra pixel in its first gap). Sources: trade goods = `MAINTEXT.LBX` entry 12,
housing = entry 13; buildings, the spy and the special pops = **help record** n of `HELP.LBX` entry 0 (text from offset
103; the language's `*_HELP.LBX`): building id -> record is the u16 at +6 of the building table (`kBuildingHelpRecord`,
49 numbers), special pops -4 / -5 / -6 = records 6 / 8 / 7, the spy 166, the freighters 69, the automatic designs -12 / -17 /
-11 = 41 / 109 / 189 (*verified (oracle)* 2026-12-24, #920: the panel's own routine asked for these records).

**Item picture** in the grid box (x 203..290, y 9..109), *verified* pixel for pixel with captures (2026-12-17, #208) unless noted:
trade goods draw `COLONY2.LBX` 7 at (235, 54); the **spy** draws `RACEICON.LBX` entry `race * 13 + 11` (race = the player's race byte
+0x25) centred at (244, 56) (half the width / height off the point; frame 0). **Buildings** draw their sprite of the grid cell (5, 5)
(`BLDG<(id-1)/10>.LBX` entry `((id-1) mod 10) * 36 + 30`, the 640 x 480 per-cell sprite of the colony screen) with the bottom centre of
its drawn pixels at **(244, 93)**, clipped to x 203..285, y 9..103; the centre column is `x1 + (x2 - x1 + 1) / 2` of the pixels below the
translucent class (values 0xF0 and up are left out), the bottom row the lowest of those. The **automatic designs and the freighters**
draw `SHIPS.LBX` entry `colour * 50 + n` (the viewer's colour; same gray remap as the REFIT popups) centred at (244, 56) with
n = 45 colony ship (-12), 46 outpost ship (-17), 47 transport (-11), 48 freighter fleet (-15). A **design slot** (-50 .. -54) or a **ship
in the queue** draws the picture byte (+0x5C) of its design the same way and, under the panel (x 212, y 114, the paragraph of the REFIT
popups, font 1, colour set of the lists), the design paragraph with "cost to build" = the item's "cost here" (a design in the build
screen shows 30 where the REFIT popup shows its stored 105). The cost lines of the panel: trade goods, housing and the spy in the
large font (4); design slots and ships in the queue in font 3 with a **one-pixel** gap and the wrapped-text printer (a space advances by
its glyph only); every other item in font 3 with the font's normal gap. The title of a queue ship is its name; a ship being refitted
reads "refit ship <name>" in the queue slot only. The **largest hull class** (-16) shows the design in the sixth slot like a design slot: its picture,
its equipment, its stored cost as "cost here"; a colony, outpost or transport ship clicked before stands there, so the panel tells about that one, and its name is printed over the
name of the class, both to be seen (0xB3328; *verified* 2026-12-29, #2346). A **repeat marker** (-10) has neither cost nor time: one line in font 3 at (306, 47), the format E 0x54 with E 0xF3
and E 0x1EA, and its name again in font 3 in the place of the picture, centred at x 244, top y 56 (0xB3466; *verified* 2026-12-29, #2347). **Housing** draws a house sprite the same way. The **satellites** draw their picture of
the colony screen and the **androids** (-4 .. -6) the standing android, both centred at (244, 56). Nothing in the
box moves (*verified* 2026-12-19, #253).

## The lists (*read*, the contents *verified* for the start colony and for a colony that can build everything)

An entry is drawn bright when its code is in the screen's working queue, trade goods and housing too, however the screen was
reached (0xb04fd; *verified* 2026-12-24 with an empty queue and with trade goods queued).

- **Building list:** trade goods (-2), housing (-3), then every building id 1..48 except 11 for which the build check
  answers 1, sorted by the building's name (a plain character compare of the name strings, the original's library sort).
- **Ship list:** building 11 while fewer are queued than the star has free planets and the check does not say 0
  (it says 2 when every planet has a colony; a planet with an outpost still counts as free, so the entry stands there too: *verified*
  2026-12-23 with a recorded click, #235);
  freighters (-15) when the technology flag (player +0x15C) is 3 and the check allows; then, when the empire has designs
  (player +0x324 > 0) and the shipyard flag (+0x5A0): the automatic colony ship (-12, technology +0x140), outpost ship
  (-17, +0x184), transport (-11, technology +0x1D4 and the colony's +0x14C building); a gap; the design slots -50..-54 whose
  name is not empty (with Tactical Combat off a hull class 4 design only with the technology at +0x1D1), the item -16 with
  Tactical Combat off and technology +0x14E; a gap; the special pops -4, -5, -6 and the spy -7 where the check is not 0.
  Design slots and the item -16 the colony cannot build now (check not 1) are drawn dim. The remake keeps the lists in
  `sim::BuildScreenView` (`building_ids`, `ships`).

## Buttons and fields

COLBLDG.LBX 1..6 are the buttons: CANCEL (1, 62 x 19) at (493, 447), OK (3, 64 x 19) at (560, 447), AUTO BUILD (2, 134 x
22, two frames: off / on) at (490, 342), REPEAT BUILD (6, 113 x 21, two frames) at (503, 411); REFIT (4) at (492, 379) and
DESIGN (5) at (561, 379) exist only with Tactical Combat **on** (the frame has them dimmed otherwise; see "REFIT and DESIGN"). The mouse fields:
building list rows 172 wide from x 13, ship list rows 139 wide from x 485, both from y 20 (pitch as above; one pixel wider than the text may be,
*verified* again 2026-12-27, #1651), queue slot i = x 207..458,
y 329 + 20 i, 22 high. Hot keys: Escape, `<`, `>`, `B` (BUY), `E` (REPEAT BUILD), `R` (REFIT), `D` (DESIGN). *Verified*: the pictures and positions (every pixel of the
buttons equal) and the field rectangles (*verified* 2026-12-24, #920, from the table of the click fields in the running game: building rows x 13 to 184, 10 apart from y 20; ship rows
x 485 to 623, 17 high, 18 apart from y 20; seven slots x 207 to 458, 22 high, 20 apart from y 329).

## Editing (the original's input handler; *read*, with the live runs of [`build-queue.md`](build-queue.md) and the points marked *verified*)

- A building-list entry not in the queue is appended at the first empty slot, one in the queue is **removed** (toggle). A
  ship-list entry is appended (repeatable). No empty slot: the notice of E 0x188. Building 11 more often than free planets:
  E 0x232 (the original cannot get there, next point). The bought first item cannot be removed or moved, nor can anything move before it: E 0x23A.
- **Building 11 stays in the ship list one click too long.** The list (0xAFF9E) is made only when the screen opens and when the entry of
  building 11 is clicked, there from the queue *before* the item is added. After the item for the last free planet the entry still
  stands; the next click on it makes the list anew, building 11 is gone, and **the entry that now stands in its row is added**
  (freighters). A building 11 taken out of the queue does not come back to the list. *Verified* 2026-12-23 (#235: after the
  only free planet was taken, a click on the second row added the item that stands there with building 11 above it); the click on
  building 11 itself *verified* 2026-12-24 (#920: two free planets, two clicks take both, the entry still stands, the third click adds freighters and the entry is gone; 0xB2D21). `fix.ui.queue_moves` lets the list follow the queue.
- A queue-slot click **picks the item up**. All seven slots have a field and the handler does not look at the item, so **an empty
  slot is picked, too**: the next click on a slot then moves nothing and only ends the pick, an entry of the lists goes to the end
  as usual, and Escape ends the pick instead of closing the screen (*verified* 2026-12-23, #235: a click on an empty slot, one on the
  first item, a ship of the list: the ship stands behind the item). A list entry clicked while an empty slot four or more places behind
  the last item is picked leaves **one empty slot in the queue** in the original (0xB20BD goes over it only twice; routine run); the
  remake closes it. A click on another slot moves the item **before** that
  slot (the item is inserted at the target's index of the squeezed queue: moved from before the target it lands behind it),
  a click on the picked slot removes it (a click on the other half of an item and its marker, too); deleting the marker deletes
  the item. With an item picked, a click on a list entry inserts the new item before the picked slot. A click on a slot also ends REPEAT
  BUILD, and with it the pick (*verified* 2026-12-24, #920: REPEAT BUILD, a click on the first slot, an entry of the ship list: it stands at the end without a marker).
- **A picked slot is only a number** (0xB2542): a click in the building list on an item that stands before the picked one takes that item
  out, the others move up and the number stays, so the next item is the picked one. *Verified* 2026-12-24 in the running game (#695): freighters
  in slot 2 picked, housing in slot 1 taken out through the list, a click on slot 2 threw the spy behind the freighters out. With
  `fix.ui.queue_moves` the pick stays with its item.
- **Bought item:** 1.31 locks slot 0 only; the repeat marker in slot 1 answers clicks like any other slot, and a second click on it throws the **bought item** out with it (*verified*
  2026-12-24, #920: item, marker, second item; BUY for 240 BC; a click on slot 0 gives the notice, two clicks on slot 1 leave the second item alone). With
  `fix.colony.repeat_cancel_after_purchase` slot 1 is locked too while it holds that marker, and OK neither asks about it nor deletes it (#693, #694).
- **Moves with a repeat marker** (0xB230D; *verified* 2026-12-23, #235: the routine run for all 1,362 moves in queues of up to
  seven slots, and a save): a target that is a marker counts as its item's slot, a picked marker as its item. The routine that
  removes a slot (0xB2150) goes on while a marker lands in it, so it takes the marker along. The moved item is inserted at
  the target's index; if it had a marker, **one more slot is removed** where the marker would have stood (the slot of the
  item, plus 1 when the item moved towards the front), and the marker is inserted behind the item. That second removal **deletes the item
  behind the pair**. And an item moved from before onto a repeated one stands between it and its marker, so it is repeated in
  its place. Option `fix.ui.queue_moves` (recommended): the pair moves as one and nothing is lost.
- REPEAT BUILD, then an entry: the item followed by the repeat marker. AUTO BUILD toggles the flag.
- After every change the empty slots are closed up. **OK:** while trade goods, housing or a repeat marker stand before
  another item, the question of E 0x3B (a format with the item's name twice) is asked for the first of them. YES deletes it with its
  repeat marker and goes on behind the next item; when an endless one is still left before another item, **the question comes
  again** (*verified* 2026-12-23, #235: housing and trade goods before a building ask twice). At every endless item the original only asks whether *any* one of the queue still stands before an item (0xB09CE), so
  with two left it also takes the last one, which could stay: freighters, biospheres, colony ship, repeat, trade goods, housing; one question, YES, and the queue ends with trade goods (*verified*, a recorded game and the code,
  2026-12-27, #1827). `fix.ui.queue_moves` takes only what stands before an item and asks again. NO keeps the queue; the queue is
  committed either way (*verified* in the running original). The remake sends the working copy as `SetBuildQueue` through the command layer.
- BUY (`B`) commits the queue and runs the checked buy; a picked line stays picked, so the next click in a list puts its item before the bought one
  (*verified* live 2026-12-24, [`original-bugs.md`](original-bugs.md) R105). The original then stays on the screen, and so does the remake
  (#719): it reads the colony anew. `fix.colony.bought_item_locked` puts a picked first line down after a purchase.
- **Other colony** (`<` / `>`, *verified* 2026-12-24, #920: from colony 8 `>` opens 7; #196): the hot keys of E strings 0x8B (`<`) and 0x8C (`>`). The search steps from the
  current colony index to the next one (`<`) or the previous one (`>`, from 0 to the first slot past the colonies) until a colony has
  the same owner and colony byte +6 = 0, or it is back at the start. The queue is committed like OK **without** the question
  (auto flag stored, dropped ships released), then the screen reopens for the found colony (the same one when it is the only
  one). The remake: `save::next_colony_of_owner`, the screen commits and replaces itself.
- **Escape / CANCEL** first leave a mode (picked slot, REPEAT BUILD, DESIGN) and only leave the screen when no mode
  is active (*verified* 2026-12-24, #920, with REPEAT BUILD: the first Escape stays on the screen, the second leaves it); the remake does the same.
- **Androids** (-4 .. -6) the planet has no room for are asked for first, E 0x208: when `population limit <= people + androids in the
  queue + 1` (*verified* both answers). NO adds nothing; with REPEAT BUILD on the original still adds the repeat marker, whatever stands before
  it (*verified* live 2026-12-24, #878), and Classic does too; `fix.ui.lone_repeat` leaves it out. With items behind such a lone marker the original
  then waits for ever in the drawing of the colony screen (rule for endless loops: not copied); the turn drops the marker (*verified*, oracle).
- Ship items: see "Ships in the queue" (#195).

**Looks of the modes (*verified* 2026-12-19, #253):**

- **Buttons** answer when the mouse button is let go on them and show their pressed picture (frame 1) while it is held there. The
  pressed pictures have holes: they go over the plain picture. AUTO BUILD shows frame 1 while the flag is on; REPEAT BUILD and
  DESIGN are *not* lit while their mode is on, only the **pointer** tells: picture 16 in the repeat mode, 17 in the design mode.
- **Picked slot:** an outline in colour 0x64 (100) over the name, the pointer stays the normal one. Pointing at the picked slot again
  shows what a click does now: the text E 0x101 and the outline in colour 0xEF.
- **After a click in the queue** the panel tells about the item that stands under the pointer now, also when two items changed places (*verified* 2026-12-27, #1756).
- **The panel shows what lies under the pointer in every pass**, moved or not (*verified* 2026-12-28, #2127): when the screen opens, after the design screen
  (which opens this one anew and keeps only the list and the AUTO BUILD flag) and when an item is taken out under it. When a ship leaves the list, the landscape is drawn
  again with this screen's blend tables, as after a box.
- **Under a box that a key opened** the panel tells about the first item of the list, whatever lies under the pointer: the routine forgets the line at its start and looks for
  it again only behind the keys (0xB2542; *verified* 2026-12-29 with BUY, Escape with a refit in the list and REFIT without its technologies, #2348). The notice of a click on a
  line belongs to that line.
- **REPEAT BUILD without a free ship record** (E 0x21A): the mode ends, but its pointer (picture 16) stays, over the whole screen, also behind further notices, until a line of the
  list is clicked, REPEAT BUILD or DESIGN begins, the choice of a ship to refit opens, the notice about the bought item follows a click in the **building list** (behind a click on
  its line of the queue the pointer stays), or the screen closes (0xB1715, 0xB2542; *verified* 2026-12-29, #2348). With a picked line it goes, as the line is put down. Classic does
  the same; the Remake shows the normal pointer.
- **A full list is told first** (E 0x188), before a missing ship record and a missing yard (0xB1715 looks for the free place before anything else; *verified* 2026-12-29, #2423).
- **DESIGN mode:** the design under the pointer blinks, 30 ticks of the 18.2 Hz timer bright and 30 dim.

## REFIT and DESIGN (Tactical Combat on; #196)

*Verified* in the running original (headless, 2026-12-17, start save with the Tactical Combat byte cleared):

- **DESIGN** switches to a mode (the mouse pointer changes; every design slot of the ship list is then drawn **bright**, also
  the ones that are dim otherwise). A click on a design slot (queue codes -50 .. -99) opens the **ship design screen** on that
  slot (the n-th entry = slot n) and leaves the build screen's working queue in place; CANCEL there returns to the build
  screen with the mode gone. Clicks on other ship entries and on the building list do nothing in the mode. A click on a line of the
  queue, also an empty one, ends it and picks nothing (0xB2542, as REPEAT BUILD; *verified* 2026-12-28, #2042); only the notice about a bought item leaves it on. The remake opens
  its design screen the same way (`BuildScreen::OpenDesign`); BUILD there stores the design and comes back here (#246).
- **REFIT** needs the technologies at player +0xDA and +0xDB (both researched, value 3): without them the notice E 0x244
  appears (*verified* 2026-12-24, #920). With them it opens two popups in turn (#208, *verified* pixel for pixel with captures of the original,
  headless, 2026-12-17: plain and hovering states of both, see below).

**Buttons behind the popups (verified 2026-12-18, #224):** while either REFIT popup is open the REFIT and DESIGN buttons
show the frame's dimmed pictures (mean brightness of the button strip 241 before, 105 with a popup open, in the captures
of the original; the remake's strip equals the capture with 0 differing values in both popup states).

**Popup 1, "select ship"** (`REFITPUP.LBX` entry 0, 348 x 470 at **(147, 6)**; CANCEL entry 3 at (274, 440), two frames). The list is
every ship record of the viewer with owner byte +0x63 = the viewer, mode +0x64 < 3 (in orbit), star +0x65 = the colony's star and
kind +0x11 = 0 (not a colony, outpost or transport ship), up to 500, in record order. Grid of 5 x 3 cells (fields x 161 + 60 c,
y 49 + 61 r, 55 x 56), scroll arrows at (468, 46) / (469, 407) scroll by one row (5 ships); with 15 or more ships a thumb is drawn at
x 468..478 over the track from y 69 (height 335; thumb top `69 + first * 335 / n`, bottom `69 + (first + 15) * 335 / ((n + 5) / 5 * 5)`,
fill colour 0xE5, light edge 0xE6 top / left, dark edge 0xE4 bottom / right; *verified* 2026-12-24, #920, with 20 ships: 69 to 270, after one step down 152 to 337). The bar takes clicks and
dragging over the field (468, 69), 12 x 337, as the colonies list's does, in whole rows of five ships (*verified* 2026-12-24: a click at y 300 goes back to the first row). Every ship shows its
picture centred at (188 + 60 c, 77 + 61 r): `SHIPS.LBX` entry `colour * 50 + picture byte (+0x5C)` with the colour of the empire in
byte +0x5D (8 when that is 8 or more), every colour 1..31 and the two 16-colour ranges at 0xC0 and 0xD0 replaced by the gray ramp
from 0x51 (`c + 0x50`, `0x51 + 2 (c - 0xC0)`, `0x51 + 2 (c - 0xD0)`) before drawing. A ship that cannot be refitted says why in its
cell, in font 1 and the red colour set `EC EF EE` with the outline 0x50, printed by the squeeze printer into the whole cell
(wrapped to 55 pixels, every line and the block centred; *verified* pixel for pixel in English and German, 2026-12-23, #497): the colony's build check for the ship's hull class fails (the yard rule: hull class 2 and
up need a yard building) -> E 0x18B; built by another empire (+0x5D differs) -> E 0xD8; the special unit (+0x5C = 0x2C) -> E 0x16A.
While the notice of a refusal or the question about a leader is open no cell has the box (the design paragraph stays;
*verified* 2026-12-23, #498). Hovering a cell draws a box around it that pulses from the six-bit colour (19, 16, 9) to (32, 40, 21) and back (steps of 2,
label `refit_cell_outline`, *verified*) and the **design paragraph** below (x 168, y 248): first the line
"ship name : crew" (+ a blank line; with a leader "name : leader - crew", crew = H string 138 + crew level +0x71; a leader index of 0
counts as none, as in the original), then one line per fact, label at the paragraph's left edge and value at the tab stop **+124**
(stops at 5 and 124; a tab behind the last one does nothing): cost (the ship's own field +0x5E), shield (+0x12), computer (+0x15), armour (+0x16), drive (+0x13), a blank
line, the weapon header and one line per used weapon slot (8 slots of 8 bytes from +0x1C: id u16, count; text = count and the
weapon's name, plural when the count is 2 or more, the names of its modifications before or behind it; indented 5 px; **two short
ones share a line**, the second at the tab stop +124, a long one has its own line; *verified* 2026-12-19), then the specials (39 bits from +0x17) the same way. Font 1 in the light blue of colour set 1, lines
`height + spacing` apart. **A paragraph higher than its box is squeezed** (0x1031AA: 283 x 169 pixels here, 305 x 169 in popup 2, 248 x 186 on the build screen): font 0
without an outline, 7 rows a line. Blanks and letters keep the distances of the font: 0x102FD8 narrows the blank first, but the printer of formatted texts (0x103D53) reads the font's own table. More than 24 lines (under the ship's name eight long weapons and more than five lines of specials) still run below the box. A name of 110 pixels behind a count of two digits
passes the tab stop, and the second weapon stands right behind it. *Verified* 2026-12-30 (1.31 English, German and Spanish, headless, prepared ships, #1871). The remake does the same (`ui/design_info.hpp`); only
in the Remake the empty lines go when even font 0 is too high, and a weapon that reaches the second column with its count has a line of its own. A click on a ship checks in this order: special unit -> notice E 0x23F; yard rule -> E 0x23E; captured ->
E 0x23D; a ship with a leader (+0x74 not -1) -> the question E 0x212 (the ship officer's rank word, E 776 + level, and name; #509): YES sends the leader to the pool (the ship
keeps leader -1), NO leaves him aboard, **both continue** with the ship. Only CANCEL leaves (*verified* 2026-12-23, in both popups): it is lit while it is held, not under the pointer, and has
no key; Escape does nothing and a right click opens a help box everywhere (which one: [`help-areas.md`](help-areas.md)). The arrows have the keys `+` (down) and `-` (up). The ships and
designs have fields without a picture: they act on the release. In Remake Escape leaves too.

**Popup 2, "pick design"** (entry 4 of the same archive, same position and CANCEL). Without a design slot of the ship's hull class
(design byte +0x10 = ship byte +0x10) the original skips it and opens the design screen on the scratch slot 5 ([`ship-design-screen.md`](ship-design-screen.md)
"Refits"). Otherwise: title "pick design for <ship name>" (E 0x321) in font 4, colour set 1, centred at x 320, y 20;
one row per **named** slot at y `(row + 1) * 179 / 8 + 49` (fields x 161..478, height to `(row + 2) * 179 / 8 + 48`): the design name
left at x 183, a colon centred at 320 and the hull class name right-aligned to 458 (technology name list 542 + class), font 4;
colour set 0 (dim) for another hull class, set 1 for the same one, set 2 (bright) when hovering a same-class row (a hovered
other-class row stays dim); the "design screen" line (E 0x320) centred at (320, 205), set 1, set 2 when hovered. Hovering a row
shows the paragraph above with the slot's own bytes (no header; the cost is the stored field +0x5E of the slot); hovering the design
screen line shows the hint E 0x322 wrapped to the box (x 168..473, 305 wide) in font 4, lines centred (centre x 322), the block
centred in the 169 pixels from y 248. A click on a same-class row copies the slot into the scratch slot 5 and returns; another class
answers with the notice E 0x323; the design screen line returns "go to the design screen"; CANCEL leaves both popups.

**The refit item.** The ship goes into the queue as the code `-(ship + 100)` (the ship **itself**, no new record; no empty slot ->
E 0x189 "ship not refitted"; the REFIT button and its key end REPEAT BUILD before the two popups, so a refit comes
without a repeat marker; *read* 2026-12-28, 0xB2542). The original then rewrites the ship **at once**: the 99 design
bytes are overwritten with the design (name included), mode +0x64 becomes **4**, and the cost field +0x5E becomes the **refit price**
`max(hull cost / 4, (new cost - old cost) * 2)` with the hull base cost (hull table +0, rounded toward zero) and the new cost the
design routine's cost of the chosen design (*not* the stored field of the slot: the saved slot held 105 where the routine gave
about 30) and the old cost the ship's own field before the change; the chosen design is also left in design slot 5. The queue line
reads E 0x1BD, a space and the ship's (now the design's) name; the selection panel shows the ship's name, the price as "cost here" and
the build time. When the item **finishes** the ship returns to mode 0 and the cost field is recomputed from its new design (*verified*:
32 where the refit price was 5), **with the technologies of the person at the computer** (save word 0x31BE2), not of the owner (*verified (oracle)* 2026-12-24, #920: 424 finished
refits; it only shows with several people at one computer, computer players never refit in a queue; Classic does the same, repair: `fix.design.refit_value`, #999). Taking a refit out of the queue deletes the ship for good, so the original asks first (E 0x213; E 0x1DC
at the exit when refits are queued). *Verified*: the sim's `RefitOrder` (a list in `SetBuildQueue`) applied to the saved start state gives
the same whole-table records as the original right after the orders (ship, player and colony tables equal) and after one turn
(`tests/sim/commands_parity_test.cpp`, case "refit"; headless run 2026-12-17). The remake changes the ship at OK, with the design of the
click ("Another design in the slot" below).

**Taking a refit back (*verified* 2026-12-19, #253, byte-equal saves):** removing it from the queue asks E 0x213; after YES the ship record
is free at once (mode 5, star 0xFFFF; an officer who stayed aboard is forgotten: he keeps his post on the lost ship, *verified* 2026-12-29, R136), after NO nothing changes. CANCEL asks E 0x1DC once when a refit was ordered on this screen: NO stays,
YES leaves and **the ships are lost** as well. The order names these ships (`RefitOrder` without a queue item: the ship is refitted and
freed), so the records are equal. A design made on the design screen goes with the refit
order (`RefitOrder::design`, #246).
In the Remake (`fix.colony.refit_taken_back`, #996) the ship stays as it was until OK, and neither question is asked for a refit of this visit
([`../design/rule-options.md`](../design/rule-options.md)).

## Landscape (roads, plants; #196)

The roads and plants of the colony screen are drawn first, in the colony palette (see [`colony-screen.md`](colony-screen.md)).
**Translucent pixels (solved 2026-12-19, #208):** the shadows of plants, road edges and ground pads go through the blend tables, and the
original does not make new tables when it opens this screen. The landscape is drawn with the tables of the **screen before**:

- opened from the colony screen: the tables of the colony palette;
- opened from the colonies list: the tables of that list's palette (`COLSUM.LBX` 0);
- back from the design screen: the tables of the colony palette, whoever opened this screen first: coming from there the original fades out, loads the colony's colours and makes new tables (0xC5C85, 0xBF55A;
  *verified* 2026-12-29: six visits, English, French, Italian and Spanish data, 0 pixels differ, #2127);
- after any window stood over the screen (question, notice, REFIT popup) the landscape is drawn again, now with the tables of the **build
  frame's own palette** (`COLBLDG.LBX` 0). Behind the REFIT popups this is seen already while they are open.

The gray ramp comes from the colony palette in every case. With this rule every pixel of 97 captures is equal, the translucent ones included
(`Surface::blend_with`; before, 498 of 307,000 pixels were one step of the ramp off).

## Ships in the queue (#195)

Static (decompiled `build_queue_add`, the record creation, the release and the production step); the effect of the
record creation is the same one the AI planner uses (`ship_spawn`, oracle-verified in #127). A data-gated comparison
with the running original is *not done yet* (see Verification).

**Click on a design or automatic design in the ship list** (`build_queue_add`, the first empty slot must exist):

| Item | What happens | Status |
|---|---|---|
| design slot (-50 .. -99) | the colony's build check (`econ_can_build`) must say yes, otherwise the notice E 0x245 / E 0x237 (no technology / not buildable); then a ship record is created from that design slot | static |
| colony ship (-12), transport (-11), outpost ship (-17) | the matching support design is written into the empire's **design slot 5** (the sixth design, a scratch slot), then a ship record is created from slot 5 | static; the AI port's design loader is oracle-verified for kinds 1 and 2, kind 4 is read from the disassembly |
| largest hull (-16) | the build check of slot 5 (code -55) must say yes, then a ship record from slot 5 as it is **at the click**: a colony, outpost or transport ship clicked before stands there, and the item becomes a second one of it; one clicked after it, or moved in front of it, changes nothing | *verified* 2026-12-28, English 1.31: three orders of clicks, the ship records of the saves read (#2071) |
| design screen entry (-13) | opens the design screen (`return_to_build_popup` flag set, the automatic-build flag stored); never an item | static |

The record creation (`ship_spawn` 0xaf7b4 called through `colbldg_create_ship` 0xaf76f with the empire of the current colony,
the design slot and the colony): takes the first slot of the **empire** (owner byte +0x63) that is free (mode 5) or beyond
the ship count (raising the count), clears the 0x81 bytes, copies the 99-byte design, sets owner (+0x5D, +0x63), the star
of the colony (+0x65), its coordinates (+0x67, +0x69), mode 0 and officer 0xFFFF (+0x74); with the ship-name option it also
builds the name (a counter per hull class at player +0x578 + 2 hull); the remake builds it too. The caller then sets
**mode 6** (under construction). The queue slot gets `-(slot + 100)`. No free slot: the notice E 0x21A and nothing is queued.
The remake (#198) counts the empire's free ship records when the screen opens (`BuildScreenView::free_ship_records`, the free ones and
the ones beyond the ship count; dropped ships of the colony's committed queue give theirs back) and shows E 0x21A at the click on a
ship entry that needs one; a command refused at OK keeps the screen open (the edits stay) and shows a notice (0x21A or the general
0x1B0).
The record is taken **at the click**: the lowest free one of the empire. A ship chosen on the same visit gives it back when its item is taken out,
a ship that stood in the list when the screen opened only at OK (*verified* 2026-12-28 and 29, English 1.31, #2102, #2128: orders of clicks, the saves compared). **With no free record left**
(*verified* 2026-12-29, a prepared save) the original refuses a new ship with the notice E 0x21A also after a listed one was taken out on the same visit.
Every ship made also raises the number in the names (Tactical Combat off) and, when its record lies behind them, the count of ships; taking it out or CANCEL takes neither back.
**A ship behind a moved pair** (item and repeat marker, "Editing"): 1.31 loses the item and forgets its record, which stays "under construction" (mode 6) in no list, also after CANCEL.
A refit lost there stays "under refit" (mode 4) in the same way (*verified* 2026-12-29, saves).
**After the notice** about a ship that was not added (no record, no yard) the original goes on as if it had been: the picked line is put down, and behind "no yard" REPEAT BUILD leaves its marker alone at the end
of the list, as after the NO about a person (*verified* 2026-12-29, pictures and saves). Only the notice about the largest hull class (-16) leaves the pick and
REPEAT BUILD as they were (*verified* 2026-12-29). Its line is dim without a yard and gets bright when a colony, outpost or transport ship clicked before stands in the slot (*verified* 2026-12-29). The notice speaks of the technology, although the line is only there with it; the Remake says that the yard is missing (0x237). Classic does the same.
**Classic does all of this** (#2128): its order tells the clicks ([`../design/commands.md`](../design/commands.md) "The clicks of Classic"). The Remake keeps its own way: numbers in the order of the list at OK, and a
listed ship that was taken out makes room for a new one at once, because the original's refusal helps no player.

**Another design in the slot (*verified* 2026-12-26 in the running original, #1258):** the ship is made at the click, so what is done to the design slot
afterwards (DESIGN, BUILD) does not reach it. A design queued, its slot given other weapons, and queued again: the panel shows the old
equipment for the first and the new one for the second, and the saved ship records hold both. A refit ordered with a slot that then gets another
hull class keeps design and price; OK takes it, and CANCEL asks E 0x1DC as ever. The program makes the ships at OK, so its order brings
the design of the click along when the slot has another one by then ([`../design/commands.md`](../design/commands.md) "Order type 1").

**Names of the support ships** (0x564CD colony ship, 0x5663E transport, 0x56586 outpost ship; *read* 2026-12-29, #2423): the original writes them from tables of its program, 16 bytes for
each of six languages, not from the technology names. English and Italian have the same words there. The colony ship is E string 0xE6 in every language, the transport technology name 272.
The outpost ship differs: in German it is the first half of the long word (technology name 192 up to its soft hyphen), in Spanish H string 353. The French word stands nowhere in the data (it is
misspelt by one letter there); OpenMOO2 takes H string 311, which is spelt right. `ui::Assets::support_ship_names`. A routine for a change of the language (0x56484) gives every support ship the
plain word of the new language, without its number; loading a save changes no name.
In the Remake a mod can name these three ships while they are still to be built ([`../design/mods.md`](../design/mods.md)). The record and the finished ship keep the names above.

**Release:** deleting a ship item (queue slot click twice, or a repeat marker's item) sets mode 5 and destination
0xFFFF when the ship is not part of the colony's committed queue; for a ship that is in it (and dropped), the commit
(`build_queue_release_ships`) releases it: an officer on board goes back to the pool
(`officer_to_pool` 0x944a3: the leader loses its target, status and flag 0, the ship its officer 0xFFFF), mode 5,
destination 0xFFFF. A refit (mode 4) asks first ("Taking a refit back" above).

**Completion** (the production step for a first item below -99, cost reached; `econ_apply_production`): unless the
record is a refit, a colony with building 38 (+0x15C) raises the ship's crew level (+0x71) by one and takes the new
level's experience from the crew table (+0x72). Mode 6 becomes 0 (in orbit); with a repeat marker behind it a **new
record** (slot 0 of the empire, then overwritten by a copy of the 99 design bytes, mode 6) takes the queue head, otherwise
the head is emptied. A refit (mode 4) becomes 0 and its cost field is recomputed. Then: the record's
"built" flag (+0x80) is set, the star's byte +0x36 is cleared, a colony or outpost ship (kind +0x11 of 1 or 4) sets the
empire's bit in the star's byte +0x35, and the queue is closed up (leading repeat markers dropped). The turn messages
the original adds (item finished) are not modelled.

## The notice box (`TEXTBOX.LBX`, *verified*)

A message with a CLOSE button, used for the refusals. Pictures: top (entry 0, 380 x 42), body (1, 380 x 373, only the
frame strips are opaque), bottom (2, 380 x 43), CLOSE (3, 108 x 19, two frames). Layout for a text of `n` lines of font 3
(13 high, lines 15 apart; the text height is `15 n - 1`): box x **130**, y `(480 - (text height + 85)) / 2`, the interior
filled with a three-row pattern of dark greys (rows `(y - (top + 5)) mod 3` = 0, 1, 2 use the colours 2, 3, 4 of the box picture's
palette, looked up in the screen palette like every colour of the box; `notice_box_frame` 0xa6166, *verified* over four screens), then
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
font 4, lines 17 pixels apart; while the text is taller than 126 pixels the letters stand closer, then the next smaller font is
taken (the question before a colony is founded: font 3 with 15 or font 2 with 13 pixels per line). Each line is centred in x
206..429, a row with a right-aligned number stands in x 204..428, the block is centred in the 126 pixels from y 152
(`top = 215 - height / 2`, height = (lines - 1) x pitch + 15 in every font; *verified* with 2 and 3 lines of font 4 and 8 of fonts 3 and 2), colour
ramp base 0xE6 (slots 0xE6, 0xE8, 0xE7) in the box's palette looked up in the screen palette. The keys Y / N / Enter / Escape
answer. Compared over the build screen: every pixel of the box equal (the 14 bottom-row pixels that once differed were the landscape's roads and plants under the corners).
The file is the same in the English, German, French, Spanish and Italian 1.31 (hashes compared 2027-01-01): the buttons read YES and NO in each language.

## BUY, notices and the question (`colony_buy_checked`; *verified (oracle)* 2026-12-24, #920: 1,500 random states, order, notice, money and both answers; texts of E strings)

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
  capture). The question box is now equal to its last row (the 14 pixels were the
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
  remake does so with the order `OpenBuildScreen` ("Opening with Tactical Combat off").
- The same test replays clicks into the build screen and compares the command it sends with the order whose result the
  original's saved records equal ([`../design/commands.md`](../design/commands.md) "Verification"): the clicks of the first
  earlier case (housing added, spy and freighters appended, spy moved first, housing removed, OK, YES) give
  `build-queue 0 2 0 -7 -15 -1 -1 -1 -1 -1`, a click sequence that deletes trade goods gives the spy-only queue.
- End to end through the remake's screens (headless, `--input-script`): colonies list, click the queue text, the build
  screen opens, three clicks, OK, the question, YES, the list shows the new queue.

- **2026-12-19 (#253):** 91 English and 6 German captures (lists, modes, pressed buttons, questions, all kinds of items, REFIT popups) and
  the older cases without any mask for the landscape: 0 pixels differ. The orders "refit, then deleted" and "refit, then CANCEL" give saves
  equal byte for byte.

## Code labels (own names, `labels.csv`)

build_screen_draw 0xb3cf7, build_buildings_list_draw 0xb04fd, build_ships_list_draw 0xb0663, build_queue_draw 0xb306f,
build_selection_draw 0xb3328, build_active_highlight 0xb1458, build_cost_lines 0xb3b56, build_maintext_print 0xafa5c,
build_help_print 0xafb0d, build_time_turns 0xbdbb9, build_turns_left 0xbdc93, build_list_fit 0xb4e64, interlaced_gray_page
0x1382bf, palette_apply_picture 0x12b79d, darken_fill 0x1298de, notice_box_run 0xa5ebf, confirm_box_run 0x77658;
data: colour tables at 0x17a7ad (bright) and 0x17a7b5 (dim), the working queue 0x17a8ac, the building list 0x17a7ce
(count 0x17a83a), the ship list 0x17a83c (count 0x17a8a8), the list pitch shrink 0x17aab9.
