# The fleets screen: map, fleet grid, buttons

Status 2026-12-15 (issue #153). How the 1.31 original builds the screen of the FLEETS button of the main screen (screen id 4 of
the screen dispatcher), in own words with own names (`labels.csv`). Sources: static reading of the 1.31 EXE in Ghidra (a private
copy of the shared project) and headless DOSBox Staging 0.83.1 captures of the English 1.31 install (instance ids 19 and 20),
compared pixel for pixel with the remake. Sibling screens: [`planets-list.md`](planets-list.md) (the same small star map),
[`colonies-list.md`](colonies-list.md), [`galaxy-map.md`](galaxy-map.md) ("Fleets": the icon list this screen reuses). Pictures:
[`formats/lbx-images.md`](formats/lbx-images.md). No game texts here: texts are given by their place.

**Marks:** *verified* = reproduced against a raw capture (every pixel of the region equal, see "Verification"); *static* = read in the
code, not compared with a capture; *hypothesis* = a guess.

## What the screen is

A small star map on the left (every star, the fleet icons), a grid of ship pictures on the right and a row of buttons below it. The
grid shows the ships of **one fleet** at a time (four columns, five rows, a scroll bar for more); a title bar sits on top, a ship data
panel and a line for names between two arrows under the map. In the original the screen is also where ships are selected, scrapped,
relocated and where leaders are assigned; **the remake is read-only** (see "Open points").

## Opening and leaving

- From the galaxy map a left click on the FLEETS button of the bottom bar (the third button; the remake uses x 160..235, y 428..473,
  read from captures) *verified* (opening). RETURN (or the escape key) goes back to the map.
- The fleet shown first: the fleet whose icon comes first in the icon list of the galaxy map ([`galaxy-map.md`](galaxy-map.md) "Icon
  order") **and** belongs to the viewer; a fleet selected in the galaxy map's fleet box (not in the remake) overrides this. Without a ship
  of the viewer nothing is shown in the grid. *Verified* (first own icon, four saves), *static* (fleet box).

## Layout and pictures (all verified, Classic 640 x 480)

Pictures: archive `FLEET.LBX` (0..44 used here) and `SHIPS.LBX`. Palette: `FONTS.LBX` palette 0; when the shown fleet is the viewer's,
the palette part of `SHIPS.LBX` entry `colour * 50 + 49` (colours 192..239) is applied on top. The background (entry 0) has no palette part.

| Part | Position | Notes |
|---|---|---|
| Background | (0, 0), entry 0 | holds the title bar, the frames, the button art in their normal state |
| Small star map | x 15..319, y 52..233 | see "Small map" |
| Grid cell `i` (0..19) | x 347 + 62 (i mod 4), y 53 + 60 (i / 4) | the fleet's ships from the scrolled first row |
| Ship picture | cell + ((57 - w) / 2 + 1, (57 - h) / 2 + 2) | `SHIPS.LBX` entry colour block x 50 + ship byte +0x5C, drawn after the boxes |
| Hover box | cell - (3, 1), entry 18 (62 x 61) | around the ship the pointer was last on |
| Selection box | cell + (-2, 1), entry 17 (59 x 58) | behind the picture of a selected ship |
| Scroll thumb | lines at x 606..617, picture entry 1 at (605, 86) | see "Scroll bar" |
| Scroll arrows | up (606, 59), down (605, 325) | part of the background; entries 2 and 5 are their pressed frames |
| Previous / next fleet arrows | (19, 249), (283, 249) | entries 3 and 4 |
| ALL, RELOCATE, SCRAP | (348, 380), (441, 380), (549, 380) | entries 6, 7, 8; dimmed pictures 13, 14, 15 |
| LEADERS, RETURN | (342, 430), (556, 430) | entries 11, 12; dimmed picture 16 |
| Support, combat switches | (425, 435), (487, 435) | entries 9, 10, frame 1 = on |

Drawing order of a pass: clear, background, small icons, the small map's stars over them, the blinking icon of the shown fleet, scanned
star line, ship data panel, movement lines, scroll bar, grid cells (hover box, selection box, picture, damage bar), dimmed buttons.

## Grid order (which ships, in what order)

- The ships of the fleet are the icon's members: ships of modes 0..2 with the same owner, position and trip number (the stack of the
  galaxy map), only those the viewer sees. *Verified* (four saves, up to 83 ships of one fleet).
- Order: table order, then a library `qsort` over the keys **hull class x 50 + picture** for ordinary ships (ship kind byte +0x11 = 0)
  and -1 for colony ships (kind 1), -2 for transports (2), -3 for outpost ships (4); highest key first, equal keys in the order the
  library sort leaves them (`sim::watcom_qsort` with `QsortRecord::four_bytes`: from 16 ships on the sort keeps the pivot of 4-byte
  records as a copy instead of moving it to the front). *Verified* for fleets of up to 12 ships with several designs and for 20 equal
  ships (2026-12-19, the ship an officer got by a click on a cell).
- Ship kinds that are not listed: ships with mode 3 or more. The two radio buttons (support, combat) filter by ship kind (both on = all).
- A fleet of more than 20 ships scrolls by rows of four; the scroll arrows and the thumb work only then.

## Small map

- Stars: the 5 x 5 markers of entries 34..44 (class as in the planets list, [`planets-list.md`](planets-list.md) "Star map"), marker
  top-left = centre - 2, centre = `(15 + (x * 1000 / S) * 10 / 1659, 52 + (y * 1000 / S) * 10 / 2197)` (S = the galaxy's map scale, 15
  for 36 stars). **Marker colour** = the colour of the empire that `star_mark` says holds the star: the viewer when it has a colony
  there, else the visible empire with the most colonies (lowest number on a tie): this is recomputed when the icons are rebuilt, the
  mark byte in the file is only the last turn's. *Verified* (two saves; a foreign colony shows its owner's colour).
- Fleet icons: entry 19 + picture number (empire colour 0..7; 27 for owner 8; 28..33 for the monsters), 11 frames. All icons are drawn
  with frame 0 from the last list entry to the first; the shown fleet's icon is drawn again on top and **blinks** (its frame changes
  with the drawing passes: the remake steps once per screen tick; a capture shows any frame 0..10). *Verified* for the frames
  seen.
- Icon position by slot (the icon list of the galaxy map: 0 first fleet or the viewer's at a star, 1 ordered to move, 2 and 3 more fleets,
  5 in transit): with `A = x0 + (x * 1000 / S) * 10 / 1660 - 3` and `B = y0 + (y * 1000 / S) * 10 / 2198 - 3` (x0 = 15, y0 = 52) and the icon's
  size (w, h): slot 0 `(A + 4, B - 3 - h / 2)`; slot 1 `(A - w / 2, B - 3 - h / 2)`; slot 2 `(A - w, B - 5)`; slots 3 and 4 `(A - w, B - 5 + h)`; slot 5
  `(x0 + (px * 10 / S) * 1000 / 1659 - w / 2, y0 + (py * 10 / S) * 1000 / 2197 - h / 2)` for the ship's galaxy position (px, py).
  Slot 0 *verified* in all captures; slots 1, 2 and 5 *verified* in two saves with ordered and travelling fleets (every pixel but the movement lines equal); slots 3 and 4 *static*.
- Movement lines (own fleets in transit or ordered, a preview line for the selected ships to the scanned star) and the arrows' name
  line are not reproduced (see "Open points").

## Scroll bar

Track 234 pixels (y 86..320). With at most five grid rows the thumb is the whole track. Otherwise its height is
`(4 + 234 * 5) / rows` and its top moves down with the first row (*hypothesis* for the step; the top position is *verified* at the first
row for 21 rows). The thumb is twelve vertical lines at x 606..617 from y top + 1 to top + height, colours 166, 165, 165, 164, 164 ... 161, 161,
160 (the first and last columns are covered by the frame of the track picture), drawn before the track picture. *Verified* (thumb
pixel-equal for 1 and 21 rows).

## Buttons

- ALL: lit when the shown fleet is the viewer's and has ships (the normal button is part of the background; otherwise the dimmed picture
  13 is drawn over it). Clicking selects every ship of the fleet.
- SCRAP: lit when at least one ship of the shown fleet is selected (the viewer's own fleet only); otherwise the dimmed picture 15.
- RELOCATE: always lit (its frame 0 is the normal button).
- LEADERS: lit when the viewer has an officer: a leader record with owner byte +0x3A = the viewer and status byte +0x39 >= 0; otherwise
  the dimmed picture 16.
- Support / combat switches: drawn (frame 1 = on) when the viewer has at least one ship; both on after loading.
- Selecting: a click on a ship's cell toggles its selection (selected ships get the selection box); *verified*, also "ALL" selecting all
  and lighting SCRAP.
- Hover: the pointer on a ship's cell sets the "scanned" ship: its box (entry 18) and, in the original, the ship data panel and a small
  animation on the picture. The scanned ship **stays** when the pointer leaves the grid. *Verified* (box and persistence); the data panel
  and the animation are not reproduced.

## Verification

Captures of the English 1.31 original (pointer parked on the title bar: only that rectangle ignored): the sample start game (3
ships), a 12-ship game with eight designs and other empires' fleets on the map, 23 and 83 ships in one fleet (scroll thumb), selection
of one ship and ALL, each compared with the remake's `draw_fleets` through `tests/ui/fleets_data_test.cpp`
(`OPENMOO2_FLEETS_CASES`: lines `<save> <capture.png> [click=x,y] [hover=x,y] [tick=N] [ignore=x,y,w,h]...`; `tick=N` = the
blinking icon's frame N mod 11). Result: **0 differing pixels** in every case (the selection cases ignore the map, the text panels and
the hovered cell). Harness notes: a capture can lag one UI step (snap twice); the first click after a load may be lost (move the
pointer first); the pointer's passage over the map sets a "scanned star" frame and line in the capture.

## Open points

- Texts and animations: the fleet name line between the arrows (owner and counts per kind), the star's distance text, the ship data
  panel (name, crew level, shields, weapon lines, specials; a description block for special ships), the highlight animation on the hovered
  ship, the damage bars (the max hit point rules are in the AI power helper).
- Movement lines and the relocation lines; the star "scanned" frame.
- The previous / next fleet arrows, the support / combat filters, RELOCATE, SCRAP, LEADERS (read-only remake).
- The fleet box selection of the galaxy map as the entry fleet.
