# The fleets screen: map, fleet grid, buttons

Status 2026-12-19 (issues #153 and #248). How the 1.31 original builds the screen of the FLEETS button of the main screen (screen id 4 of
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
panel and a line for names between two arrows under the map. Here the player marks ships and sends them to a star, scraps ships, says
where a star sends its new ships and opens the leaders screen. The orders are commands of the simulation
([`commands.md`](../design/commands.md)).

## Opening and leaving

- From the galaxy map a left click on the FLEETS button of the bottom bar (the third button; the remake uses x 160..235, y 428..473,
  read from captures) *verified* (opening). RETURN (or the escape key) goes back to the map.
- The fleet shown first: the fleet whose icon comes first in the icon list of the galaxy map ([`galaxy-map.md`](galaxy-map.md) "Icon
  order") **and** belongs to the viewer. Without a ship of the viewer nothing is shown in the grid. *Verified* (first own icon, five saves;
  with three fleets it was the one between two stars, because its icon comes first).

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

Drawing order of a pass (0x72F92, *read* again 2026-12-28): clear, background, small icons, scanned star line, ship data panel, movement lines, the small map's stars, the line of a
scanned fleet, the blinking icon of the shown fleet, scroll bar, grid cells (hover box, selection box, picture, damage bar), dimmed buttons.

## Grid order (which ships, in what order)

- The ships of the fleet are the icon's members: ships of modes 0..2 with the same owner, position and trip number (the stack of the
  galaxy map), only those the viewer sees. *Verified* (four saves, up to 83 ships of one fleet).
- Order: table order, then a library `qsort` over the keys **hull class x 50 + picture** for ordinary ships (ship kind byte +0x11 = 0)
  and -1 for colony ships (kind 1), -2 for transports (2), -3 for outpost ships (4); highest key first, equal keys in the order the
  library sort leaves them (`sim::watcom_qsort` with `QsortRecord::four_bytes`: from 16 ships on the sort keeps the pivot of 4-byte
  records as a copy instead of moving it to the front). *Verified* for fleets of up to 12 ships with several designs and for 20 equal
  ships (2026-12-19, the ship an officer got by a click on a cell).
- Ship kinds that are not listed: ships with mode 3 or more. The two radio buttons (support, combat) filter by ship kind (both on = all).
- **Order of the fleets:** the previous and next arrows walk the fleets of the same side (own or foreign) by their **first ship in the ship
  table**, round the ends; not in the order of the icons. *Verified* 2026-12-19 with three own fleets, one of them between two stars, here
  and on the leaders screen (`sim::FleetsView::table_order`).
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
- Clicking: a fleet icon's field is a pixel wider and higher than its picture, 11 x 10 for the pictures of 10 x 9 (*verified* 2026-12-28, field tables of both screens' maps, #1975). A star's field is **12 x 13**, from 6 left of and 6 above to 5 right of and 6 below its place, which is computed with the divisors + 1 (1660,
  2198), so it can lie one pixel beside the marker's middle (*verified* 2026-12-25, field table of one save, all 36 stars; the leaders screen's map has the same rule with 1592 and
  2367). In the table the **icons of the fleets come first**, then the cells of the grid, then the stars in table order, and the first hit counts: over the corner that an
  icon covers the line tells the fleet and a click takes the fleet (*verified* 2026-12-25, also while RELOCATE is on). The remake does the same; where two stars' fields overlap, Classic takes the first
  one, the Remake the star whose middle is nearer, because its galaxies can be more crowded. The box around the scanned star is 11 x 12 in colour 0x71. A click on a fleet icon shows that fleet, also
  another empire's.

## Lines (verified)

Dashed lines as on the galaxy map, **not clipped** to the small map (an icon over its upper edge has its line start there; *verified* 2026-12-23), from the icon's top-left corner + (4, 4) to the star's field + (3, 3), drawn
in this order: relocations from star to star (pattern 6 7 7 8 8 9 9 10), the planned trip of the marked ships to the scanned star (green
110 111 114 116 116 114 111 110 when the planner accepts it, else red 73 74 77 79 79 77 74 73), then the fleets on their way: the viewer's
green, the others' whose destination shows on the galaxy map red. The leaders screen's map has the courses of the fleets too, by the same
routine (0x734F1, the box by the screen's number). The pattern and the flash of the shown icon have clocks of their own, so a capture is
compared in two parts.

## The line between the arrows (verified)

It tells what the pointer was on last. Nothing on entering; the pointer leaving the map changes nothing.

- **A star:** its name in the colours of the empire that holds it, grey without one; H 0x94 when the viewer knows nothing of it. A colony
  leader there is added in brackets, H 0x92 / 0x93 while still on the way. With ships marked it is the trip instead, with the texts of the
  fleet panel's status line ([`fleet-panel.md`](fleet-panel.md)): green when it can be ordered, else grey. One text of the panel is missing here: with a gap of 0 parsecs
  to a star nobody has explored the line says 0 (0x761A5, *read* 2026-12-28; [`original-bugs.md`](original-bugs.md) R196). Font 3 with spacing 2, then 1;
  when the text still reaches the width of the line font 2 the same way.
- **A fleet icon:** H 0x131 with the owner's race and the ships by kind (H 0x102..0x107 for outpost ships, transports and colony ships, the
  one for several is the next number; then the hulls with their name, 542 + class or 551 + class), all in capitals, outlined in black, in
  the empire's colour. Font 1, or 0 when it needs more than the box of 199 x 23 at (0x43, 0xF8). A monster shows its name in font 4.

## Ship data (verified)

The panel below shows the ship the pointer was on last, only for the viewer's own fleets. Clipped to x 0x0F..0x140, y 0x11A..0x1D1.

- Support ships (kind 1, 2, 4) show a help text instead (records 0x29, 0xBD, 0x6D).
- Warships: name, crew (H 0x8A + level) with the experience points, shield, beam attack (H 0x99), beam defence (H 0x9A), the destination
  (H 0x9B with the star, H 0x9C when unknown, H 0x68 through the portal), the weapons with count and firing arc, the specials (a
  damaged one in red). With an officer his picture (`FLEET.LBX` 45 + leader byte +0x31), rank, name and title stand at the right, the
  defence moves to a line of its own, and the turns until he arrives lie across the picture.
- Beam attack = computer + 50 with special 5 + crew + officer + race; beam defence = 5 x combat speed (+ 5 with special 2) + 100 and 50 for
  the two jammers (0x11, 0x12) + crew + officer + race (+ 20 with the evasive pick). Officer: 5 points a level (level 1 = the first),
  7.5 with the doubled skill. The list of weapons ends at the first empty slot.
- Small thing: with a destination shown the two headings under it are set with the destination's wider letter spacing.

## Damage bars

A warship with fewer hit points than a new one of its design has a bar under its picture in the grid, 5 pixels high: the share that is left
in green, the rest red. The fleet panel and the leaders screen's ship grid draw the same bar. Hit points = structure + armour of the
design minus ship +0x7B and +0x7D; with Tactical Combat off the strategic value of hull and armour, with the best armour the owner knows (read in the code). The Remake
takes the first armour for an empire the viewer has not met, or the bar would tell its technology (#1616).

## Orders

**Marking.** A click on a ship marks or unmarks it, held down the pointer gives every ship it crosses the same mark. ALL marks every
listed ship (it does not unmark, unlike the fleet panel's).

**Moving.** A click on a star sends the marked ships there (`MoveShips`; part of the fleet = the fleet is split). Afterwards the screen
shows the fleet at the same **place in the list of fleets**, whichever that is now (*verified*); the marks are gone, the ship data stay.
Refusals are red boxes: a black hole as goal H 0x78 (*verified* 2026-12-25, #1186; under the pointer it changes nothing, the text of the star before stays; it comes also when no ship is marked, for the star is looked at first (0x73980), where any other star then does nothing, *verified* 2026-12-27, #1776, Classic only), a black hole in the way H 0x21 with the star (also one the player does not know; the Remake then leaves the name out, #1618), too far H 0x90 (H 0x91 for a star the
viewer has not explored), hyperspace flux H 0x24. **No red box** but the ordinary notice for ships between two stars out of reach of orders, H 0x75 (kind 0 of 0x7A25F, *read* 2026-12-28 at 0x72EDF; the rule of [`fleet-panel.md`](fleet-panel.md) "Fleets in
transit": the same routine decides, *static* for this screen; in reach they get the new target).

**Scrapping.** SCRAP (key S) asks up to three kinds of questions one after the other, a NO ends it with H 0x7F: away from the own colonies that
the value is lost (H 0x7A..0x7D by number of ships and the first letter of the race), for each ship with an officer whether he may be left
behind (H 0x7E), at an own colony the money (H 0x80, 0x81). Result (*verified*, save bytes equal, also after the next turn):

- money: a quarter of each ship's cost, rounded down per ship, only for ships at a star with an own colony;
- officers go back to the pool of hired officers without a ship;
- a ship **another empire built** (builder byte +0x5D differs from the owner +0x63), scrapped at an own colony, teaches technologies: one of
  its components' technologies the empire does not know, drawn at random, then each of the others with 25 % less 5 % for every one
  already learned. One box per ship lists them. A component without a technology takes part in the draw and gives nothing.

**Relocation.** RELOCATE (key R) and two clicks: the star whose new ships leave, then where to. Saved at star +0x54 + 2 x empire (the
destination or 0xFFFF). The start needs an own colony (H 0x88) and no black hole (0x84) and must be explored (0x86); a star with a
guardian is refused without a word. The goal may be any explored star (0x83, 0x85); a guardian there is asked about (H 0x87), a black hole between
the two refused (H 0x82). A guardian counts only when the player sees it on the map: the test (0x75035) asks the list of seen ships (0x7A47A), as the planets list does (*static* 2026-12-27, #1511;
*verified* for the planets list, V171). With `fix.ui.unseen_guard` whoever knows the galaxy is told of it here, too. The same star twice ends the relocation (H 0x89), while the mode is on a right click on a star ends that star's
relocation, anywhere else it ends the mode (*verified* 2026-12-24, on empty ground of the map). F5 and a star send **every**
existing relocation there, Alt+F5 ends all (H 0x77, 0x76); the screen's help box names Alt+F5, and F4 for the other,
although the program reads F5: F4 does nothing here, F5 turns the pointer into its question (*verified* 2026-12-24). That question is not ended by a right click on empty ground.
The ships leave when the empire gets the report of its new ships after the turn (`0xFE793`): each new ship that orbits a star with a
relocation is planned and sent like a move order, and stays when the planner refuses. The same happens after loading a game that was saved
with new ships. The empire's colonies and sums are calculated again at that moment (`0xE2D72`), only when it has new ships. It comes after
the last window of the turn, so a tribute accepted in an audience of the same turn is already in the sums then; without new ships it
counts from the next turn on (*verified* 2026-12-23, 1.31 English, a peace offer with tribute, all bytes of the save equal, #235).
The routine asks for the owner and the mark +0x80 only, not for the empire that built the ship (+0x5D): a ship that was won in the turn it was built leaves along the relocation of its
new owner (*verified* for the sending, routine oracle on five saves, 2026-12-29; that the end of a battle leaves the mark alone is *static*). Repair in the Remake: `fix.fleets.captured_not_relocated` (#2265).
*Verified* (set, changed, in and out of range, after loading). *Verified* 2026-12-25 for the moment (#968, a refit finished at a star with a relocation, memory read at every window): behind the summary and
behind the colony screen that asks for orders the ship is still new, in orbit and not counted (command points used 2); after the last window it is counted (3) and under way. The remake counts and
sends it at the end of the turn, or with the answer of an empire, and shows the map's numbers without it until the last window is closed (`Session::new_ships_unread`). The map keeps the
icon of a relocated ship in orbit until then, too (#1082, `map_game_state`).

**LEADERS** (key L) opens the [leaders screen](leaders-screen.md), or says H 0x79 when the empire has no officer.

**The arrows** (keys `,` and `.`) and the order of the fleets: see "Grid order".

**The filters** (keys U and C) hide support ships or warships. At least one stays on: switching off the last one switches the other on. They
outlast the screen, not the program. A fleet with nothing left to show is skipped.

## Pointer (verified)

During a relocation the pointer over the map shows picture 17 for the start, 18 for the goal, 16 for all; over most of the rest the "no"
picture 2.

## Scroll bar

Track 234 pixels (y 86..320). With at most five grid rows the thumb is the whole track. Otherwise its height is
`(4 + 234 * 5) / rows` and each row of an arrow click moves it by `234 / rows` (11 pixels for 21 rows), at the last row to the end of the
track (*verified*). It takes clicks and dragging over the field (605, 86), 15 x 235, by the rule in
[`planets-list.md`](planets-list.md) "Scroll bar" (#275, *verified*); the cells do not react meanwhile. The thumb is twelve vertical lines at x 606..617 from y top + 1 to top + height, colours 166, 165, 165, 164, 164 ... 161, 161,
160 (the first and last columns are covered by the frame of the track picture), drawn before the track picture. *Verified* (thumb
pixel-equal for 1 and 21 rows).

**After another fleet** (arrows only, *verified* 2026-12-24, V188): the first row is 0, but the place of the bar is taken with the height for the fleet before: 25
ships, then 49: position 151 instead of 189, the thumb 38 pixels too low; one row down: 133. The other way round the bar is pulled back into the track, which is right.
A filter or a click on an icon puts it right. `fix.ui.fleet_scroll_bar`.

## Buttons

- ALL: lit when the shown fleet is the viewer's and has ships (the normal button is part of the background; otherwise the dimmed picture
  13 is drawn over it).
- SCRAP: lit when at least one ship of the shown fleet is selected (the viewer's own fleet only); otherwise the dimmed picture 15.
- RELOCATE: always lit (its frame 0 is the normal button).
- LEADERS: lit when the viewer has an officer: a leader record with owner byte +0x3A = the viewer and status byte +0x39 >= 0; otherwise
  the dimmed picture 16.
- Support / combat switches: drawn (frame 1 = on) when the viewer has at least one ship; both on after loading.
- Hover: the pointer on a ship's cell sets the "scanned" ship: its box (entry 18) and the ship data. The scanned ship **stays** when the
  pointer leaves the grid; scrolling, scrapping and another fleet clear it. *Verified*. Its picture does not move
  (*verified*, [`ship-window.md`](ship-window.md) "No animation").

## Verification

Captures of the English 1.31 original (pointer parked on the title bar: only that rectangle ignored): the sample start game (3
ships), a 12-ship game with eight designs and other empires' fleets on the map, 23 and 83 ships in one fleet (scroll thumb), selection
of one ship and ALL, each compared with the remake's `draw_fleets` through `tests/ui/fleets_data_test.cpp`
(`OPENMOO2_FLEETS_CASES`: lines `<save> <capture.png> [click=x,y] [hover=x,y] [tick=N] [ignore=x,y,w,h]...`; `tick=N` = the
blinking icon's frame N mod 11). Result: **0 differing pixels** in every case (the selection cases ignore the map, the text panels and
the hovered cell). Harness notes: a capture can lag one UI step (snap twice); the first click after a load may be lost (move the
pointer first); the pointer's passage over the map sets a "scanned star" frame and line in the capture.

The texts, lines, boxes and the steps of every order were compared on 2026-12-19 with about 40 further captures (English data): equal but
for the mouse pointer, the phase of the moving lines and the frame of blinking icons. The orders' save bytes: eight orders and the turn after
each, equal but for the view fields the original writes when a screen opens (`local/refs/orders`).

A right click on an own ship's cell opens the window with all data of the ship ([`ship-window.md`](ship-window.md), *verified*).

## Open points

- The message for a black hole in the way joins its text and the star with an English word that is part of the program, not of the text
  files. Classic does the same in every language; the Remake puts the star in front when the data is not English (#1708).
