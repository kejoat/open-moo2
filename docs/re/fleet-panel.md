# The fleet panel of the galaxy map

Status 2026-12-19 (issues #184 part 3 and #248). How the 1.31 original lets the player order fleets from the galaxy map, in own words
with own names. Sources: static reading of the 1.31 EXE in Ghidra (private copy), headless DOSBox Staging captures of the
English 1.31 install (start save, edited variants with 3, 6, 9 and 10 ships and fleets in other quadrants), compared pixel
for pixel with the remake (`tests/ui/fleet_panel_data_test.cpp`). Marks: *verified* = equal to captures; *static* = read in
the code; *hypothesis* = a guess. No game texts here: texts are given as numbers of the H string table.

## Ship pictures and colours (verified 2026-12-18, #222)

The ship pictures come from the SHIPS archive by the fleet owner's colour block (entry colour x 50 + picture), and the
panel loads that block's palette part into the ship colours (192..239): a foreign fleet's ships are drawn in the owner's
colours, not the viewer's (before, the remake used the viewer's palette: 144 pixels of the cell differed). A fleet of an
owner that is no empire brings colours of its own, 64 of them (192..255; 0x585E0): owner 8 SHIPS entry 413, 9: 419, 10: 417, 11: 416, 12: 414, 13: 415, 14: 418 (*verified* 2026-12-24 for all seven: 9, 13 and 14 by
the whole picture, 510, 240 and 192 pixels, 8, 10, 11 and 12 by all 64 colours read from memory; 417 and 418 hold the same colours). The remake: `kSpecialPalettes`, #997. While the panel is open the map shows the
fleet's course, see `galaxy-map.md` "Movement lines" (selected fleet).

## Opening and closing

A left click on a fleet icon of the map opens the panel (the original's fleet box), and so do F1 / F2 and the ship icon in the strip of the star box. The viewer's own ships start **marked**
(blue background); foreign fleets show the ships without marks, ALL and orders. CLOSE or Escape closes it. *Verified.*
With no ship marked, or with a foreign fleet, a click on a star opens that star's box instead (*verified* 2026-12-19, #242). What other clicks do while the panel is open: `galaxy-map.md` "With a box open".
**Place on the right side** (*verified* 2026-12-19, #285): the left edge is 527 less the width the **last** panel left behind (200 before any, then 198 for a small and 217 for a large box; the program keeps it for its whole run, also over a new game; every save holds it, u16 at 0x31B8A, and **a load takes it from there**, *verified* 2026-12-27, #1758, so the first panel after a load can stand at 329, too), and a box that would then pass 527 is pushed in to 527 less its own width. So the first small panel stands at x 327, every later one at 329, a large one always at 310, and a small one after a large one at 310. The panel that comes back after another screen (COLONIES and back) stays where it stood. Classic copies this (`FleetPanelHooks::last_width`, kept in the session); `fix.ui.panel_place` (bug B13, recommended) keeps the first place, 327 / 310, and is the Remake's choice. *Checked* with captures of a second and a fourth panel in a row (F1 walks the fleets): equal at x 329 except the button corners (below).
ALL marks every ship and unmarks every ship in turn (*verified*: with every ship marked the first click unmarks them).

**Place** (*verified*): the box keeps its top-left corner as long as it is open, also when it gets shorter after an order and when it comes back
after the planet choice. What would lie above row 22 of the map window is cut off. The left edge depends on the panel shown before (above). The original's box can also be dragged by its title, as the star box
([`star-system-popup.md`](star-system-popup.md) "Interaction"; *verified* 2026-12-24).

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

The quadrant is the star popup's rule on the top left corner of the fleet's **icon** less 21 in both directions, not on its star (x < 253 puts the box on the right, y < 200
at the bottom, the dividing lines themselves count as top left). The 21 is the margin of the map window, taken off a position that does not need it. *Verified* 2026-12-19 with a
fleet whose star and icon lie on different sides of the line, and with a fleet in flight at y 217 (#254). Order of the ships: the fleets screen's grid order
(hull class and picture, colony ships last; `sim::sort_fleet_ships`), *verified* with mixed fleets.
Thumb of the large box (*verified* for 10 ships): height = ceil(102 x 3 / rows), eight columns of palette colours
115, 115, 114, 114, 113, 113, 112, 112. An arrow click moves it by 102 / rows (whole pixels; 3 for 28 rows), clicks and dragging over the
field at box + (192, 66), 11 x 103, follow the rule in [`planets-list.md`](planets-list.md) "Scroll bar" (#275, *verified* with 28 rows;
the picture stands one row higher than that rule's place). The track is black
and has round ends: its first row takes the columns 1..6 of the thumb, its last row 1..5.

A right click on an own ship's cell opens the window with all its data ([`ship-window.md`](ship-window.md)); the name line is empty then.

## Buttons

CLOSE first, then the extra buttons in the order outpost, colonise, engage, transport, attack; each lit by a flag of the
fleet (static): colonise = an own colony ship at a star the empire alone controls (star +0x37) with a planet of kind "planet" that is free or
holds an outpost, **whoever owns it** (*verified* 2026-12-27, 1.31 English, headless, prepared: only a foreign outpost at the star, the button is lit; with a foreign colony there it is not), outpost likewise with an outpost ship and any free body. The pictures: small order attack, engage, colonise,
transport, outpost, close; large order attack, colonise, engage, transport, outpost, close. The colonise and outpost buttons
open the planet choice and found with the first ship of the kind in the panel, marked or not ([`colonise-question.md`](colonise-question.md) "The fleet
panel's buttons", *verified* 2026-12-19, #255); afterwards the panel of the remaining ships comes back with no ship marked, also after CLOSE.

**A fleet that is only ordered** (*verified* 2026-12-24, #235): both routines (0x71DD8, 0x71F35) also take the star the fleet is ordered to, so the buttons light up for a
star the empire controls while the fleet still stands elsewhere. A press only takes the marks off the ships. An outpost ship on its way through the
portal always has the button: the invaders' home has no star record, the original reads the empty one behind the last star, and its zeros mean
empire 0 and planet 0 (a gas giant or any body without a colony). Classic shows the buttons, the Remake does not.

The other three (*verified* 2026-12-19, save bytes equal; #248):

| Button | Lit when | Effect |
|---|---|---|
| engage | a warship is there and the star's hold byte +0x36 has the empire's bit | clears the bit: the fleet no longer holds its fire at this star. The marks stay, the button is gone (`EngageStar`) |
| transport | the fleet orbits a star with an own colony and has transports | the marked transports land their marines (4 infantry each) in grid order until the barracks are full (*verified* 2026-12-27: with room for one, the transport that stood first in the panel landed, not the one with the lower number; 0x7802A and 0xED6B7; Classic takes the order of the ship table: #1652); each unloaded ship is gone (`UnloadTransports`). More than one own colony there: the planet choice with E 463 as title, a planet that does not fit E 571. No transport marked: H 0x20, the wrong text (option `fix.ui.no_transport_text` shows H 0xE3) |
| attack | the star's portal byte +0x40 has the empire's bit, the first ship in table order is a warship and not already ordered there | asks with the number of marked ships; YES orders them through the portal to the extra star (`PortalAttack`); NO leaves the marks. Nothing marked: H 0xE6 (*verified* 2026-12-26) |

Black area (*verified* 2026-12-24, #235, with six buttons; it also explains the 28 captures of 2026-12-20): before the pictures the original fills **one** rectangle
(0x70602 small, 0x704A6 large): x from box + 6 to box + width - 6, y from box + 41 down to the first row below the first button, CLOSE, and never
below row 421. It is the inside of a box with one button. So stars do not show through CLOSE, and the map shows in the round corners of every button below it.

## Texts and colours (*verified*)

Title: H string 102 with the owner's race name (player record +0x15) for empires, the first ship's name for others; font 4,
horizontal spacing 1, outline style 4 in colour 2 (around the pixels of slot 0: colour 1), colour slots {111, 115, 113}.
A fleet of the invaders has H 102 with E 658. The titles of the guardian and the monsters are red, slots {75, 78, 77}, with the font's own spacing instead of 1 (0x70AF1; *verified*
2026-12-24 with six owners, #997).
Status line: font 3, centred at x + 128 (large: x + 138), top y + 35 + grid + 10; green slots {112, 115}, red {75, 80}.

## Status line (static + verified for the cases marked)

No trip hovered, or nothing marked: H 103 with the star the fleet orbits (*verified*). With ships marked and the pointer
over a star the trip planner (`sim::plan_move`, the same planner as the order) answers; ok: eta 0 gives H 103 with that star;
otherwise a visited star H 105 / 106 (one turn / more) with eta and name (*verified* 2026-12-24, 7 turns), an unvisited one H 107 / 108 with eta only
(*verified*, green). Refused (red): black hole in the lane H 109; no drive H 110; out of range: visited star H 111 / 112 with
the gap in parsecs and the name, unvisited H 235 with the gap (*verified*, "5 parsecs"), gap 0 H 113; hyperspace flux H 115.
Precedence as listed. **A black hole under the pointer plans nothing** (*verified* 2026-12-25, #1186, hole within range, six ships marked and a colony ship alone): the line shows only where the fleet orbits (H 103), no trip line, no turns; a click on it does nothing, no box and no order, and the marks stay.

**Remake** (#2221): where the map leaves the orbited star without a name, the line is H 0x94, the lists' word for an unknown star.
Classic names the star (*static*: no test of the visit stands before H 103; not watched with an unexplored star).

**A ship under the pointer** (*verified*) takes the line for its name; a warship of another empire shows only its hull (TECHNAME 542 +
class). An ordered fleet shows its trip ("turns to the star") as one in transit does, one that leaves through the portal H 0x68.

**Fit** (*verified*): font 3 with spacing 2, then 1, then font 2, then font 1 (2 pixels lower), until the text is narrower than 112 pixels (132 in
the large box). Nothing smaller follows (*static*), so the German texts about an arrival (H 107 / 108) run over the ALL button and the
frame; Classic keeps that. The Remake writes such a text in two lines of font 1 (`fit_panel_status`, #929).

## Trip line (*verified*, phase aside)

While a star is hovered a dashed line runs from the fleet icon's centre (as the movement lines) to the star: green pattern
(110 111 114 116 116 114 111 110) when the planner says ok with eta > 0; red pattern (73 74 77 79 79 77 74 73) when blocked or
refused by flux, or out of range with a drive; none when ok with eta 0, or not ok for other reasons. The pattern moves with
the animation counter, so a capture matches only up to its phase.

## Orders

A click on a star while ships are marked and the planner accepts the trip orders them there (`MoveShips`); the ships that are not marked
stay, so the fleet is split (*verified* 2026-12-19, #242). Refused trips show a red box: H 33 (black hole), 35 (immobile), 36 (flux);
out of range gives no box; H 34 (fuel) has a flag the port's planner never sets.

### After an order (*verified*, seven captures)

The panel never closes after a move. It comes back with no ship marked, but often with the **wrong half** of a split fleet: the original
remembers the grid place of the first ship that was not marked (0 when all were marked) and then shows the fleet of the ship that has this
**rank in the ship table**. Grid order and table order differ, so it is often the fleet that has just been sent. The option
`fix.ui.panel_after_order` ([`original-bugs.md`](original-bugs.md)) shows the ships that stay, or the ordered ones when none stays. After the portal
attack the panel shows the fleet of the old fleet's first ship in the table.

**Right click with the map zoomed** (*verified* 2026-12-26, #1252): on the map beside the open panel it moves the map to that place, the panel stays where
it is with its marks; on the panel itself it opens the help. After such a move the trip line and the status line went on naming a star the pointer had
passed (seen once, by a scripted jump of the pointer: *hypothesis*).

**Over TURN** (*verified* 2026-12-26, three splits of a fleet of seven): the panel stays open and shows, when the windows of the turn are through, the **same ships as before the turn**: the ones that stayed ("orbiting") when it showed them,
the ones that were sent (one turn less) when it showed those. It never changes sides by itself.

**Over another screen** (*verified* 2026-12-26, English 1.31, a fleet of three of which one ship was sent and the panel showed the two that stay): COLONIES and RETURN, twice, bring the panel back
with the two that stay and no ship marked, as it stood before. The Remake and Classic do the same (`ShownFleet`, #1250).

## Fleets in transit (*verified* 2026-12-17 and 2026-12-18, #204, #205)

A click on the icon of a fleet between stars (own or foreign) opens the same panel with title and ships. The ships start **unmarked**
for own fleets too (no blue background; marked when they take orders, see below), only CLOSE shows below (no extra buttons). The status line (green) is the trip text with the
turns left of the first ship (+0x6D) and the destination star (trip number 500 + star): the destination **explored** by the viewer
gives H 105 (one turn) / 106 "n turn(s) to star"; an unexplored one H 107 / 108 "ETA n turn(s)". (*Verified* 2026-12-18 with a
copy of a foreign ship and of an own ship placed between two stars, each with the destination explored and not, one and two turns
left: all eight cases; the earlier note that own fleets always show the ETA text only held for an unexplored destination.)
A foreign fleet in transit shows the same panel as an own one, titled with the owner's race (H 102), ships unmarked.
**Ships in transit take orders only with the right communication technology** (*verified* 2026-12-19, #242: for the last two a fleet one parsec further away, and one near a star without a base, stay out of reach): technology 0x5B reaches them everywhere; 0xB0 within 5 parsecs
and 0xB4 within 2 parsecs of a star with a base of the own empire (star bytes +0x3C and +0x3B, one bit per empire). In reach the ships start marked and a click on a star gives them a new target from
where they are; the trip line and the turns count from there. Out of reach nothing can be marked (*verified* 2026-12-17) and a click on a star opens its box. Remake: `sim::ship_takes_orders`, checked by the panel and
by `MoveShips`. Check: the order case "reroute" (every byte of the ship records equal after the order and after the next turn).
