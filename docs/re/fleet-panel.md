# The fleet panel of the galaxy map

Status 2026-12-17 (issue #184 part 3). How the 1.31 original lets the player order fleets from the galaxy map, in own words
with own names. Sources: static reading of the 1.31 EXE in Ghidra (private copy), headless DOSBox Staging captures of the
English 1.31 install (start save, edited variants with 3, 6, 9 and 10 ships and fleets in other quadrants), compared pixel
for pixel with the remake (`tests/ui/fleet_panel_data_test.cpp`). Marks: *verified* = equal to captures; *static* = read in
the code; *hypothesis* = a guess. No game texts here: texts are given as numbers of the H string table.

## Ship pictures and colours (verified 2026-12-18, #222)

The ship pictures come from the SHIPS archive by the fleet owner's colour block (entry colour x 50 + picture), and the
panel loads that block's palette part into the ship colours (192..239): a foreign fleet's ships are drawn in the owner's
colours, not the viewer's (before, the remake used the viewer's palette: 144 pixels of the cell differed). Fleets of owners
that are not empires keep the viewer's block (*hypothesis*, not captured). While the panel is open the map shows the
fleet's course, see `galaxy-map.md` "Movement lines" (selected fleet).

## Opening and closing

A left click on a fleet icon of the map opens the panel (the original's fleet box), and so do F1 / F2 and the ship icon in the strip of the star box. The viewer's own ships start **marked**
(blue background); foreign fleets show the ships without marks, ALL and orders. CLOSE or Escape closes it. *Verified.*
With no ship marked, or with a foreign fleet, a click on a star opens that star's box instead (*verified* 2026-12-19, #242). What other clicks do while the panel is open: `galaxy-map.md` "With a box open".
Quirk, not in the remake: opened by a function key or from the star box the original's panel stands 2 pixels further to the right with every opening.

## Layout (all coordinates 640x480, *verified*)

Pictures from `BUFFER0.LBX`: name piece 52 (large box 51), grid piece 54 (53), bottom piece 56 (55), scroll bar 57, arrows 58
(up) and 59 (down), ship cell background 11, ALL button 60 (two frames), buttons 67..72 (large 61..66). Nothing is cleared
under the pictures: the map shows through their transparent corners.

| Part | Small box (1..9 ships) | Large box (10 and more) |
|---|---|---|
| Width | 198 | 217 |
| Box x | 527 - 198 - 2 = 327 (right) or 22 (left) | 527 - 217 = 310 (right) or 22 |
| Pieces from top | name 35, grid (1 row 56, 2 rows 112, 3 rows 169; the piece is cut), bottom 37, then 32 per button | name 35, grid 169, bottom 37, 32 per button |
| Box y | 421 - height (lower) or 22 (upper) | same |
| Cell i | x + 15 + 58 (i mod 3), y + 38 + 56 (i div 3); ship picture centred in 54 x 53 | x + 14 + ...; ship picture 1 pixel further right |
| ALL | (x + 17, y + 35 + grid + 4) | x + 16 |
| Buttons | at x + 2 below the bottom piece, 32 apart | |
| Scroll bar | - | picture at (x + 189, y + 66), arrows at x + 191, y + 42 and y + 174; thumb in the track (x + 193.., y + 68, 102 high) |

The quadrant is the star popup's rule on the fleet's star position (x < 253 puts the box on the right, y < 200 at the
bottom; other fleets: the icon's position, *hypothesis*). Order of the ships: the fleets screen's grid order
(hull class and picture, colony ships last; `sim::sort_fleet_ships`), *verified* with mixed fleets.
Thumb of the large box (*verified* for 10 ships): height = ceil(102 x 3 / rows), eight columns of palette colours
115, 115, 114, 114, 113, 113, 112, 112; its first row skips the outer columns.

## Buttons

CLOSE first, then the extra buttons in the order outpost, colonise, engage, transport, attack; each lit by a flag of the
fleet (static): colonise = an own colony ship at a star the empire alone controls (star +0x37) with a planet of kind "planet" that is free or
holds an own outpost, outpost likewise with an outpost ship and any free body. The pictures: small order attack, engage, colonise,
transport, outpost, close; large order attack, colonise, engage, transport, outpost, close. The colonise and outpost buttons
open the planet choice and found with the first ship of the kind in the panel, marked or not ([`colonise-question.md`](colonise-question.md) "The fleet
panel's buttons", *verified* 2026-12-19, #255); afterwards the panel of the remaining ships comes back with no ship marked, also after CLOSE. Engage, transport and
attack are drawn but do nothing yet (#248).
Known gap: where a button meets the frame above it the original leaves black pixels in 4 to 5 rows; the remake draws the
button's edge there (ignored by the capture test).

## Texts and colours (*verified*)

Title: H string 102 with the owner's race name (player record +0x15) for empires, the first ship's name for others; font 4,
horizontal spacing 1, outline style 4 in colour 2, colour slots {111, 115, 113}. (About 25 outline pixels differ, ignored.)
Status line: font 3, centred at x + 128 (large: x + 138), top y + 35 + grid + 10; green slots {112, 115}, red {75, 80}.

## Status line (static + verified for the cases marked)

No trip hovered, or nothing marked: H 103 with the star the fleet orbits (*verified*). With ships marked and the pointer
over a star the trip planner (`sim::plan_move`, the same planner as the order) answers; ok: eta 0 gives H 103 with that star;
otherwise a visited star H 105 / 106 (one turn / more) with eta and name (*static*), an unvisited one H 107 / 108 with eta only
(*verified*, green). Refused (red): black hole in the lane H 109; no drive H 110; out of range: visited star H 111 / 112 with
the gap in parsecs and the name, unvisited H 235 with the gap (*verified*, "5 parsecs"), gap 0 H 113; hyperspace flux H 115.
Precedence as listed. A black hole star under the pointer plans nothing.

## Trip line (*verified*, phase aside)

While a star is hovered a dashed line runs from the fleet icon's centre (as the movement lines) to the star: green pattern
(110 111 114 116 116 114 111 110) when the planner says ok with eta > 0; red pattern (73 74 77 79 79 77 74 73) when blocked or
refused by flux, or out of range with a drive; none when ok with eta 0, or not ok for other reasons. The pattern moves with
the animation counter, so a capture matches only up to its phase.

## Orders

A click on a star while ships are marked: planner ok: `Make ships move` for the marked ships; the panel then shows the ships
that stayed (re-marked), or the ones just sent, unmarked and with their trip text, when none remain (*verified* 2026-12-19, #242). The box keeps its upper edge then although it has fewer
buttons; the original also leaves out the three rows of its lower edge (not in the remake). Refused: boxes with H 33 (black hole), 35 (immobile) or 36 (flux); out of
range gives no box; H 34 (fuel) has a flag the port's planner never sets. The remake sends `MoveShips` and shows the
refusals in the log for now (the box art is not ported).

## Fleets in transit (*verified* 2026-12-17 and 2026-12-18, #204, #205)

A click on the icon of a fleet between stars (own or foreign) opens the same panel with title and ships. The ships start **unmarked**
for own fleets too (no blue background; marked when they take orders, see below), only CLOSE shows below (no extra buttons). The status line (green) is the trip text with the
turns left of the first ship (+0x6D) and the destination star (trip number 500 + star): the destination **explored** by the viewer
gives H 105 (one turn) / 106 "n turn(s) to star"; an unexplored one H 107 / 108 "ETA n turn(s)". (*Verified* 2026-12-18 with a
copy of a foreign ship and of an own ship placed between two stars, each with the destination explored and not, one and two turns
left: all eight cases; the earlier note that own fleets always show the ETA text only held for an unexplored destination.)
A foreign fleet in transit shows the same panel as an own one, titled with the owner's race (H 102), ships unmarked.
**Ships in transit take orders only with the right communication technology** (*verified* 2026-12-19 for the first case, the other two static, #242): technology 0x5B reaches them everywhere; 0xB0 within 5 parsecs
and 0xB4 within 2 parsecs of a star with a base of the own empire (star bytes +0x3C and +0x3B, one bit per empire). In reach the ships start marked and a click on a star gives them a new target from
where they are; the trip line and the turns count from there. Out of reach nothing can be marked (*verified* 2026-12-17) and a click on a star opens its box. Remake: `sim::ship_takes_orders`, checked by the panel and
by `MoveShips`. Check: the order case "reroute" (every byte of the ship records equal after the order and after the next turn).

A status text that is too long for the line ("n turns to <star>", 17 and 18 characters) is drawn with the horizontal spacing
reduced by one (width 108 instead of 126; *verified* 2026-12-18 against 3 captures, the limit between 112 and 126 pixels is a
calibrated guess). *Open:* the ship picture of a foreign fleet is drawn in the wrong colour (the original shows the owner's
colour, the remake the viewer's ramp: 144 pixels in the cell), and the original draws faint lines on the map for far foreign
fleets that the remake does not (outside the panel, same in every capture of that save).

## Not done / open

The engage / transport / attack buttons (they do nothing yet, #248), damage bars of combat ships, the selected fleet's icon blinking on the map, hover over a ship cell (ship
info in the status line), the SEND confirmation boxes of the planets list (H 329..334).
