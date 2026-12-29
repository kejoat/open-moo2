# The leaders screen: panels, pages, skill lines, star map

Status 2026-12-19 (issues #151 and #154: the pictures; #247: every action of the player). How the 1.31 original builds its leaders screen (screen id 0x1D of the screen dispatcher; the
screen of the LEADERS button of the main screen), in own words with own names (`labels.csv`). Sources: static reading of the
1.31 EXE in Ghidra (a private copy of the shared project) and headless DOSBox Staging 0.83.1 captures of the English 1.31 install
(instance ids 17, 18 and 21), compared pixel for pixel with the remake. Sibling screens: [`planets-list.md`](planets-list.md) (same
star map routine), [`colonies-list.md`](colonies-list.md), [`star-system-popup.md`](star-system-popup.md) (the system display of
the colony page), [`galaxy-map.md`](galaxy-map.md). The leader rules behind it: [`leaders.md`](leaders.md). Pictures:
[`formats/lbx-images.md`](formats/lbx-images.md); texts: [`formats/lbx-text.md`](formats/lbx-text.md),
[`formats/lbx-fonts.md`](formats/lbx-fonts.md). No game data and no game texts here: texts are given as string-table numbers,
formats by their fields, buttons by their place.

**Marks:** *verified* = reproduced against a raw capture (every pixel of the region equal, see "Verification"); *static* = read in
the code, not compared with a capture; *hypothesis* = a guess.

## What the screen is

The viewer's leaders in two pages, selected by two tabs: **ship officers** (page 0) and **colony leaders** (page 1). Four panels on
the left (portrait, name, cost or upkeep, status line, one line per skill), on the right a box that shows the page's picture
(page 1: the system display of a star, with a star line and two arrow buttons; page 0: the 5 x 3 grid of ship icons with a scroll
bar), under it the small star map, and the buttons HIRE, POOL, DISMISS and RETURN. In the original the screen is where a player
hires an offered leader, assigns a leader to a ship or a star, sends one back to the pool or dismisses one (see "Actions").

## Opening and leaving

- From the galaxy map a left click on the LEADERS button of the bottom bar (the original's field: x 312..379, y 435..471, key L, *verified* 2026-12-24 by the field table; the remake uses x 313..386,
  y 428..473) *verified* (opening). A click on RETURN and the Escape key
  leave to the map. Enter is a click at the pointer as everywhere: on RETURN it leaves, on POOL it asks for the leader (*verified* 2026-12-27, #1472; an
  earlier note that it does nothing came from a try with the pointer beside the buttons).
- The page is a program global that survives leaving the screen. **A new game's first opening shows the colony page**
  (*verified* on a freshly loaded save). Coming from the colony screen it opens on the colony page, which then stays, and shows the
  star of that colony (*verified* 2026-12-24); from the map, also with a star's box open, and from the fleets screen it opens on the page shown last, also
  for the next human at the computer. Classic does the same, the Remake always opens on the colony page.
- **The star it opens on** (*verified* 2026-12-23, #235: 0x19453E and 0x1919C6 read in the running game, pictures):
  - LEADERS on the **galaxy map**: the star whose system box is open, if the player has a colony there; else the capital's star. Without
    a colony there: the next star with one, round the end of the list (0x85BDD, *verified (oracle)* 2026-12-25, 600 states).
  - LEADERS on the **fleets screen**: the star whose system was shown last (0x1919C6), in a star's box or on the leaders screen itself. A
    leader sent off without a look at the star line therefore goes to that star. With no system shown yet: as from the map, so the capital's as a rule (0x9453C, *verified (oracle)* 2026-12-25, 600 states).
  - From the **colony screen**: the star of that colony.
  - The remake follows this. The last star may be one without an own colony: the remake shows it, but chooses no star, so nobody can be
    sent there. The original does the same: a click on a leader only selects him, no question comes, and the next click on a star with an own colony un-selects him again (*verified* 2026-12-24).
- Keys (*verified*): `s` shows the ship officers page, `c` the colony page. A click on a tab field switches the page
  (*verified* 2026-12-16 with `mouse X Y left --exact` on the centre of the tab; the earlier "clicks do not register" was the
  harness missing the narrow field, see `original/tools/headless/README.md`); the fields are hidden fields at (156, 11) and
  (9, 11), as wide as the tab pictures.

## Which leaders are listed

*Verified* by captures with offers, idle, working, travelling, limbo leaders.

- A **leader record** is listed on the page of its kind (record byte +0x23: 0 ship officer, 1 colony leader) when its **employer**
  (+0x3A) is the viewer and its status (+0x39) is 0 to 5 (not the pool 0xFF, not dead 0xFE). Status 5 is the hero who waits at a star: in a played game his employer is
  0xFF, so nobody's list shows him (*verified* 2026-12-26, [`leaders.md`](leaders.md) 7). In a prepared save that names an empire there, that empire's list shows him without a status line (*verified* 2026-12-24); the Remake leaves him out in any case (#595). The first **four** in record order
  fill the panels, so a fifth leader of a kind is not shown (*verified* 2026-12-24 with prepared saves of five and six; a game never has more than four, see
  [`leaders.md`](leaders.md) section 4). HIRE is lit for every offer of the kind, also for one that found no panel (0x9427B).
- Status words under the portrait (H string numbers, see "Texts"): 0 idle, 2 on the move on the screen, 1 the ship's or star's name,
  4 "for hire (N)" with N = 30 - the offer's age (+0x37), in red. A leader of status 4 or with a positive timer (+0x37) is drawn
  with the **darkened** portrait.
- A leader on the way (status 1 and timer > 0) shows its arrival turns on the portrait (see "Panels").

## Pictures (OFFICER.LBX, all verified, Classic 640 x 480)

Entry 0 the background (640 x 480; **no palette part**: the screen palette is palette 0 of `FONTS.LBX`, the colours of the galaxy
map), 1 the ship page's box (330 x 189, the icon grid and its scroll bar), 2 the colony page's box (329 x 189), 3 and 4 the colony and
the ship tab (150 x 23 and 140 x 23, two frames: normal, chosen), 5 and 6 the scroll arrows, 7 and 8 the star arrows (prev, next:
35 x 21), 9, 10, 11 HIRE, POOL, DISMISS (74 x 27, two frames), 12 RETURN (80 x 27), 13 the cancel-hire button, 14 and 15 the selection
frames, 16 the scroll animation, 17 the hire-replace picture (237 x 30), 18, 19, 20 the **dull** HIRE, POOL, DISMISS (74 x 27, one
frame), 21 + record the portrait (73 x 88), 88 + skill / 2 the skill icons (16 x 16, 27 of them), 115..129 the map's small fleet icons,
130..140 the star markers of the map (5 x 5, the same classes as the planets list), 141 and 142 the panel windows (292 x 109, used
by the hire popup), 143 + record the **darkened** portraits (73 x 88).

**Drawing order of a pass** (*verified*): clear to 0; the portraits (normal or darkened) at x = 12 + (75 - w) / 2, y = 37 + 109 s +
(90 - h) / 2; the background at (0, 0) (it has holes where the portraits show); the page's box at (300, 12); the page content (the
system display, or the ship icons); the small star map; per panel its text and skill lines; the dull buttons; the star line (page 1);
the two tabs. The buttons that are available are part of the background picture, only a dull one is drawn over it.

| Part | Position | Notes |
|---|---|---|
| Panel s (0..3) | top 34 + 109 s, field x 8..296, 109 high | one hidden field per listed leader (the pointer on it scans the leader) |
| Portrait | see above | |
| Tabs | colony (7, 10), ship (160, 10) | the shown page's tab uses frame 1, the other frame 0 |
| Star map | box x 306..623, y 235..403 (318 x 169) | see "Star map" |
| HIRE / POOL / DISMISS / RETURN | (313, 441), (388, 441), (463, 441), (538, 441) | dull HIRE when no leader of the page is offered; dull POOL and DISMISS when the page lists nobody. The fields of POOL and DISMISS are 75 x 28, a pixel wider and higher than the pictures (*verified* 2026-12-27, a click at 462,455 is POOL, #1649) |
| Star arrows | prev (327, 205), next (568, 205) | in the background; they step through the viewer's colony stars |
| Star line | centred at x 466, top 210 | page 1 only, see "Texts" |

## Panels

For panel `s`: `top = 34 + 109 s`, `y = top + 4`, left x of the text 92, width 204.

| Text | Position / font | Content |
|---|---|---|
| Name | font 3, spacing 1, outline style 4 (outline colour 0), left = (160 - width) / 2 + 22 + 92, top `y` | rank word + a space + the record's name. Rank word = E string 776 + level (ship officers) or 782 + level (colony leaders), level 0..5 |
| Cost lines | font 0, colour slot 0 = 0x3B, `y` and `y` + height(font 0) | offered (status 4): "N BC" right-aligned at x 294 + 1, under it H 0x108 right-aligned the same; others: upkeep "N BC" (H 0x10A when it is 0) and under it H 0x109, both **left**-aligned at 294 - width(H 0x109) |
| Status line | fitted font (start font 2, spacing 2, width < 74, no smaller than font 1, outline style 4), centred at x 49, top = top + 97 + min(0, 12 - (height + 12) / 2) | status 0: H 0x10B; status 2: H 0x10C; status 1: the ship's or star's name; status 4: H 0x10D with 30 - age, colours red |
| Arrival turns | font 2 heavy outline (style 5), red colours, centred at x 8 + 83 / 2 on the portrait, top = top + 45 - height / 2 | H 0x12F with the turns left, only status 1 and turns > 0; four horizontal lines the text's width: y - 4 colour 0x81, y - 3 colour 0x4B, y + h colour 0x4B, y + h + 1 colour 0x81 |
| Skill line k | row y = `y` + 16 + 17 k; icon at (94, row - 4); name at x 116 | name = E string of the skill's row (see "Skill lines") + a space; font 3, spacing 1, outline style 4 |
| Skill value | right-aligned at x 293 + 1 on the row | the format of the skill's row |

The monetary unit is printed by language: English and the other languages but German "BC", German "MC" (*verified* 2026-12-19 in both
languages). The skill values carry a fixed "BC" of their table row in every language.

**Colours** (palette indices, the eight colour slots 0..7): normal 3D 44 43 44 44 44 44 44, **hover** (the pointer on the panel's
field) 3E 47 45 47 47 47 47 47, red 4B 81 4D 81 81 81 81 81. The code copies the set, then sets slot 0 to 0x3B for the cost lines and
**back to 0x3D** for everything after them, so the name uses slot 0 = 0x3E on hover while the status line and the skill lines keep
0x3D *verified* (hover capture). Outline passes use colour 0.

**Right alignment** is `left = x + 1 - width` (the original's right-aligned print puts the last pixel one past x) *verified*.

## Skill lines

The skills of a leader are the bits of the two skill words (record +0x26 common, +0x2A special) matched against the 54-row skill
table ([`leaders.md`](leaders.md) section 9; published as `leaders.skill` in `leaders.rules`: kind, mask, value, divisor, the number of
the E string with the name, the print format). The lines list **first the rows of the leader's own kind** (kind 1 for a ship officer,
kind 2 for a colony leader, in table order) **then the common rows** (kind 0). A skill's value is
`((level + 1) + divisor - 1) / divisor x value / 10` with the leader's level (the level of the employer's pick; see leaders.md), printed
with the row's format: 0 "N%", 1 "+N", 2 "+N%", 3 "-N%", 4 "-NBC", 5 the fixed text "+10BC", 6 "+15BC" (the two wealth skills).
**Two common skills (rows 4 and 5) lose their percent sign:** their format ends with a lone `%` instead of `%%`, which the program's text routine prints as nothing (table at
0x17521D, *verified* 2026-12-24: "+20" beside "+4%" and "+20%" on this screen, in its popup and in the offer after a turn, #1012). The rule table keeps their format 2 (its number belongs to every recording); `ui::leader_skill_value` leaves the sign out. The
icon is skill / 2 of the 27 skill pictures. *Verified* (every skill shown in the captures: 9 different skill rows, levels 0..4).

## Texts

H string numbers: 0x108 / 0x109 / 0x10A (cost lines), 0x10B, 0x10C, 0x10D (status lines), 0x12F (arrival turns), 0x92 and 0x93 (the
star line with a colony leader that is on the way: one turn / several turns); E strings: the rank words (776..781 ship, 782..787
colony), the skill names (the numbers are the 5th column of `leaders.skill`).

**Star line (page 1)**: fitted font (start font 3, spacing 2, width < 203, min font 1, colours normal), centred at x 466, top 210:
the star's name; with the viewer's colony leader at the star (star byte +0x42 + empire = the record) "name (leader)" when it has
arrived (+0x37 = 0), else H 0x92 / 0x93 with (name, leader, turns). *Verified* for no leader and for "one turn"; "several turns"
static. The routine does not ask whether the player knows the star. Classic does the same; the Remake shows H 0x94 for a star he does not know (#1512).

## System display (colony page, issue #154)

The box (300, 12) of the colony page is **the same drawing routine as the galaxy map's star system popup**
([`star-system-popup.md`](star-system-popup.md)), called with the draw-border flag 0 and other base values; the box picture 2 of
`OFFICER.LBX` replaces the popup's frame. Everything below is *verified* (pixel-equal with captures of 8 stars of two saves, among
them a gas giant, asteroid fields, a star with wormhole text, foreign and own markers; the planet rotation counter is the only
free input).

- **Origin:** the popup's box-relative layout holds with the box origin at **(296, -27)** (outside the screen: the box picture
  covers the rest): sun picture top-left fixed at (448, 92), rings at (325, 32), planet centres at (468 + dx, 108 + dy), marker, hover
  bracket and info box (top-left (311, 22) = origin + (15, 49)) as in the popup.
- **No frame, no title** (the title print is skipped on screen 0x1D), no clip rectangle (the planets stay inside the box anyway).
- **Which star:** the displayed star (screen variable). On entering it is the star the opening screen passed (the main screen's
  selected star; the remake: the capital's star); a click on a map star where the viewer has a colony shows that star (below).
- **A star that cannot be viewed** (the popup's "explored" test; the saves here had colony stars without the explored bit) leaves the
  box **empty** (the starfield of the picture only); no border, no text.
- **Fleet strip:** the popup's strip moved to the bottom left: first icon x 311 (the original adds 5 to its running x, base 306), the
  icon's bottom edge at y 194 (`177 - height` below base y 17); further icons follow 3 pixels apart as in the popup. *Verified* for
  one and for six icons.
- **Gate icons:** the popup's position moved by (+70, -32): the first gate's picture stands at (587, 185) (*verified* 2026-12-23 with a star that
  has the gate and six fleets; the earlier (+60, -70), read from the code, was wrong).
- **Hover:** the pointer on a planet icon shows the corner brackets and the darkened info box exactly as in the popup (*verified*,
  one planet). **What was scanned last stays** (*verified* 2026-12-24: planet, belt and fleet): box and brackets are still there when the pointer is elsewhere, until
  something else of the display is scanned; the remake does the same in both modes. The fleet icon's tooltip and the gate tooltip use the popup's code and fields (static).
- **Star special line** (2026-12-19, #235): the draw routine of the system display prints one right-aligned line before the sun and
  the planets, only for a star with a wormhole (star byte +0x29 below 128; the code's other branch, the star special's own text, is
  unreachable). The text is H 364 with the other end's star name when the viewer explored that star (star byte +0x33 bit), else H 365.
  Font 1, colour slot 0 = 0x6E and slots 1..7 = 0x73 (no outline), right edge x 624 (`left = x + 1 - width`), top y 187 on this screen
  (the popup: right edge box + 328, rows box + 219 to 225, *verified* 2026-12-24 with the box at three places). *Verified*: every pixel of the line equal in the
  capture of a wormhole star.
- **The first pass** (*verified* 2026-12-24, the picture read before it was shown: opening the screen, arrows, tab and notice): loading a system (0xA3FE6) sets a mark,
  and the first picture drawn after it has the sun, the marks of the colonies and the star line, but **neither orbits nor planets** (0xA3643). So every
  other star appears half drawn for one pass. When a right click on a portrait moves the display, its green notice opens over that first pass and it
  stays until the notice is closed; the fleet strip is then still the one of the star before, and on the ship page the grid still shows
  the ships of the fleet before (the small map already has the new star or fleet). Classic does the same; the Remake draws everything at once.
- **Not drawn by the remake:** the monster-sighting variant (a star the viewer cannot view but with a monster it sighted shows the
  special-system picture in the box: static).

## Star map

The same routine as the planets list ([`planets-list.md`](planets-list.md) "Star map") with the box x 306, y 235, w 318, h 169:
`cx = 306 + (x * 1000 / S) * 10 / (506000 / 318)`, `cy = 235 + (y * 1000 / S) * 10 / (400000 / 169)`, the 5 x 5 marker `130 + class`
drawn at (cx - 2, cy - 2), clipped to the box. *Verified* (every star of three saves). **Marker colours** come from the empire marks that the game recomputes from the colonies when the screen opens (the same as the
fleets screen, [`fleets-screen.md`](fleets-screen.md) "Small map"), not from the mark byte of the save *verified* 2026-12-16 (a save
whose mark bytes were stale).

**Boxes** (all 11 x 12 pixels: x centre - 5 .. + 5, y centre - 5 .. + 6; *verified* 2026-12-16, this corrects the first row of
the earlier note, which was never compared): the **scanned star** (the star the pointer was last on; it stays when the pointer
leaves) is boxed in colour `0x71`; on the colony page the **displayed star** is boxed in `0x6E + flash` when it is also the chosen
star, else in `0x1E` (*verified* 2026-12-24). The displayed star's box lies **under** the fleet icons (*verified* 2026-12-22).

**Small fleet icons:** positions and slot rule of the fleets screen's map ([`fleets-screen.md`](fleets-screen.md) "Small map", here with the
box x 306, y 235, 318 x 169 and the divisors 506000 / 318 and 400000 / 169), drawn over the stars on both pages, the last icon of
the list first. The **pictures are this screen's own**: entry 115 + picture number (colours 0..7, 123 for owner 8, 124..129 for the
monsters), 8 frames (monsters 7), the same shapes as entry 19 + of the fleets screen in brighter colours. All icons show frame 0; only the
shown fleet's icon of the ship page blinks. *Verified* 2026-12-22 (#235: every icon in 56 captures of three saves, six colours; the blinking one in three, pixel-equal; the
earlier note of "other frames" came from comparing with the fleets screen's pictures).

**Courses of the fleets** (*verified* 2026-12-23, both pages, a save with three own fleets on their way): the dashed lines of the fleets
screen's map ([`fleets-screen.md`](fleets-screen.md) "Lines"), over the stars and the displayed star's box and under the icons.

## Scanned star and the click on a star (issue #154)

- **Hover:** the pointer on a star marker's field scans the star (12 x 13 pixels, from the centre - 6 to + 5 and - 6 to + 6; *verified* 2026-12-24, field table and pointer; `ui::small_map_star_field`): the box above and a **line
  under the map**, centred at x 466, top 418, fitted font (start 3, spacing 2, width < 203, min 1). The line is the star's name; for a
  star where the viewer has a colony **and a colony leader** the leader's text of the star line ("name (leader)" or H 0x92 / 0x93);
  for a star the viewer knows nothing about (not visited; the viewer does not see everything, that is neither the lore flag
  +0xE75 nor the race pick byte +0x8BA is set, `empire_sees_all`, read from the program 2026-12-26; no contact with an empire that has a colony there; the
  remake asks the same as the fleets screen, #1512) H 0x94. *Verified* (one star, the name; the text variants are static).
  **Colours:** the text uses the colour ramp of the star's holder (the recomputed mark, empire colour 0..7): slot 0 = ramp start + 1,
  every other slot = ramp start + 5 (the same ramp starts as the popup's tooltips: 73, 98, 110, 32, 62, 148, 45, 85) *verified*
  for colour 0; no holder: slots 0x21 / 0x26 (static); a holder whose ramp value is 0x20 uses 8 / 0x16 (static).
- **A fleet of the map** (*verified* 2026-12-25, both pages): the icons come before the stars in the field table, so an icon keeps the pointer from the star under it. The line under the map then tells the
  fleet as on the fleets screen ([`fleets-screen.md`](fleets-screen.md) "The line between the arrows"; the same routine 0x957E3, here in the box (0x16C, 0x19C) 0xCB x 0x15), the star's box and
  line go. A click shows the fleet on the ship page and does nothing on the colony page.
- **Click on a star** (left button, colony page only): when the viewer has a colony at the star (a bit test of the game), that star
  becomes the **displayed** star (its system is drawn); if it already was the **chosen** star the choice is dropped (chosen = none),
  else it becomes the chosen one (and the selected leader panel is cleared). *Verified* 2026-12-24 (the same star clicked twice, with and without a selected leader; the remake sets the bit from the
  colonies).
- **The two arrow buttons of the colony page** show the previous / next star with a colony of the viewer (star byte +0x38, one bit per
  empire), round the ends, and choose it (*verified* 2026-12-19; the earlier note "they do nothing" came from a save whose star
  bytes +0x38 were empty). On the ship page the same two pictures cycle the shown fleet (see "Ship page").

## Flash

`flash value` starts at 2 with a counter 0 and direction +1 when the screen opens; **every drawn pass** (both pages): counter + 1;
at 25 the direction flips and the counter restarts at 0; whenever the counter is a multiple of 5 (0 included, so right after a flip
too) the value changes by the direction. The sequence is 2 (passes 1-4), 3, 4, 5, 6 (pass 20), then at pass 25 the value 5, then 4, 3, 2, 1
(pass 45) and at pass 50 back to 2: a cycle of 50 passes over the values 1..6. The box colour is `0x6E + value`. *Static* (the
code); the remake follows it exactly (unit test), the colour of one capture (value 4 equals palette entry 0x72) is consistent.

## Ship page (issue #154)

The box picture 1 at (300, 12) holds the 5 x 3 cells and the scroll bar; its **thumb is part of the picture** while all ships fit
(*verified*: no extra thumb is drawn for 3 ships); with 20 ships the thumb picture is drawn over it (*verified* in both positions).

- **Which ships:** the ships of the **shown fleet icon** (a fleet of the viewer on the small map: the first own icon in list order when
  the screen opens; the fleets screen's rule, [`fleets-screen.md`](fleets-screen.md) "Grid order": same order and the same pictures
  and colour palette part). Only ships of the viewer are listed (a foreign fleet would show nothing here).
- **Cells:** cell `i` at x 302 + 62 (i mod 5), y 19 + 60 (i / 5); the ship picture centred in the 57 x 57 cell as in the fleets
  screen (`+ ((57 - w) / 2 + 1, (57 - h) / 2 + 2)`). Fifteen cells; with more ships a scroll bar (3 visible rows, the first row is set
  by the bar). *Verified* (3 ships of three sizes, and 20 ships, every pixel equal). With more ships the arrows (pictures 5 and 6,
  keys `-` and `+`) scroll by one row (*verified*). The bar takes clicks and dragging over the field (612, 45), 11 x 122, by the rule in
  [`planets-list.md`](planets-list.md) "Scroll bar" (#275, *verified*); its thumb cannot be seen, as the track's picture is drawn over it (*verified*: the same pixels with
  the bar in other places, 2026-12-24). After the arrows showed another
  fleet the bar stands at its top while the first row stays as far as the new list reaches, else row 0; a click on a fleet of the small map stops
  scrolling until the arrows or a tab are used (*verified*, memory and pictures 2026-12-24, V188). `fix.ui.fleet_scroll_bar` repairs all three.
- **Damage bars** (#268): below each ship picture at cell + (3, 52), 55 wide, the rule of the fleets screen. **Right click** on a ship
  opens the window with all its data ([`ship-window.md`](ship-window.md)). *Verified* 2026-12-19.
- **Selection:** a chosen ship has the brighter cell picture 14 at the cell's corner (-1, -1); a click chooses the ship for the selected
  leader, or the other way round (see "Actions"). The ship under the pointer gets no frame; its name (and its officer's name in
  brackets) stands in the line between the arrows only while the pointer is on the cell (font 3, spacing 2, outline style 4, centred at
  x 466, top 211). *Verified* (10 pictures; picture 15 was never seen).
- **The two arrows** (327, 205) and (568, 205): the previous / next **fleet** of the viewer by its first ship in the ship table (not the
  icon list order), wrapping: the first stack after the current one whose owner is the viewer and whose first ship has mode below 3
  (`ship_icons_cycle`). *Verified* 2026-12-19 with three fleets, one between two stars; the same rule as on the
  [fleets screen](fleets-screen.md) ("Grid order").
- **The flashing icon** of the shown fleet on the small map: drawn over the others each pass, one frame further each time (*verified*
  2026-12-23 with two fleets, reached with the arrows).
- **Dull buttons, panels, tabs** as on the colony page.


## Verification

Captures of the English 1.31 install, headless, pointer at (330, 10) (or on the panel for the hover case), compared with
`tests/ui/leaders_screen_data_test.cpp` (`OPENMOO2_LEADERS_SCREEN_CASES`, `MOO2_LBX_DIR`; case words `key=`, `click=`, `hover=`,
`star=N` (show that star), `frame=N|search` (the planet rotation counter: a capture shows any value, `search` tries 0..1599),
`ignore=x,y,w,h`; `OPENMOO2_LEADERS_SCREEN_DUMP=<folder>` writes the remake's picture of every case):

| Case | What | Result |
|---|---|---|
| `live2` colony page | two offers (ages 29 and 3), one leader on the way (1 turn), the fourth panel empty | 0 pixels differ outside the ignored regions |
| `live2` colony page, pointer on panel 0 | hover colours | 0 |
| `live2` ship page | one idle officer, three empty panels, HIRE dull | 0 |
| `var` colony page | idle, working, offer (age 0), limbo leader; ranks 0..3, skill values | 0 |
| `var` ship page | idle, working (turns 0), travelling (turns 4), offer; ranks 1, 2, 4 | 0 |
| `start` colony / ship page | nobody listed: dull POOL, DISMISS and HIRE | 0 |

Part 2 (2026-12-16, instance 21, a hand-made save with 25 colonies of the viewer, the displayed star set by writing the game's
variable, the explored bit set on the colony stars):

| Case | What | Result |
|---|---|---|
| the seven earlier cases, now with the system display | the box (300, 10 .. 199) no longer ignored | 0 differ (the live2 colony page includes the fleet strip icon) |
| colony page, 6 stars | sun class, 1..5 planets, gas giants, asteroid fields, own and foreign markers, wormhole text | 0 differ for 4 stars; one star 1 pixel, one star 175 pixels (still under study, see "Open") |
| colony page, hover on a planet | brackets and info box | 0 differ |
| colony page, hover on a map star | box 0x71, line under the map in the holder's colour | 0 differ |
| ship page, 3 ships | grid cells, ship pictures, thumb in the picture | 0 differ |

Ignored regions: the capture's mouse pointer, the flashing star box (it shows any flash value), and one pixel of the Spy skill icon whose stored value 255
shows as grey (138, 138, 146) in the capture where the palette 0 of `FONTS.LBX` has white (the screen palette differs from palette
0 in index 255; the cause is not known).

## Actions (issue #247)

*Verified* = seen in the running original on 2026-12-19 (1.31 English, headless, hand-made save with four leaders of each kind: idle, at
work, travelling, offered), with the changed bytes of the leader, star, ship and player records. The rules behind the steps:
[`leaders.md`](leaders.md) section 12.

**Buttons and modes.** HIRE, POOL and DISMISS switch a mode on (a second click switches it off); the next click on a leader carries it
out. POOL and DISMISS show their second picture frame while on. HIRE covers the buttons with a bar (picture 17 with a text) and a
CANCEL button (picture 13, key `x`); the pointer becomes the "who?" pointer (number 19) in every mode. A button without a leader to act
on is dull (HIRE: nobody of the page is on offer). The bar shows the price and the upkeep of the leader under the pointer and is blank
otherwise; while the hire popup is open the CANCEL button is drawn 2 pixels lower (*verified*). Opening a box ends the scan: no lit
panel but the chosen leader's, no ship line. Keys: `h`, `p`, `d`. While a mode is on, tabs, arrows, map and grid do not react (the
arrows still look pressed while they are held, *verified* 2026-12-23).

| Click | What happens | Marks |
|---|---|---|
| a leader on offer (no mode or HIRE mode) | not enough BC: notice H 0x123 (treasury, name, cost). Else the **hire popup**; HIRE there pays the cost at once, the leader is idle; REJECT changes nothing (he stays on offer) | verified |
| another leader in HIRE mode | notice H 0x122 | verified |
| POOL mode, leader at work | no question: off his post, "on the move" (status 2) until the screen is left, then idle; the mode ends | verified |
| POOL mode, idle leader | only the mode ends | verified |
| POOL with a leader already selected | the same at once and without looking at what he does: an idle one is "on the move" until the screen is left, too | read 2026-12-28 (0x94C1D, 0x943A0) |
| POOL mode, leader on offer | warning H 0x12B | verified |
| DISMISS mode, any leader | question H 0x126; yes: he leaves the empire for the pool of free leaders (status and employer 0xFF) and the mode ends; no: mode and selection stay | verified |
| a leader, then (or before) a ship or a star | assignment, see below | verified |
| the selected leader again | un-selects him | verified |
| right click on a portrait | "where is he": idle: red warning box H 0x111 (no post H 0x112), else the display moves to his star (green notice H 0x116; nothing happens when it is shown already) or his ship's fleet (H 0x115); red box H 0x113 with leader, ship and star when his ship is being refitted (ship +0x64 = 4, the star is ship +0x65; *verified* 2026-12-25, picture; an officer stays on such a ship unless the player sends him to the pool); warning H 0x114 when the ship is in no listed fleet (*static*) | verified |

**Assignment.** On the colony page the chosen star is the target (the star shown when the screen opens is chosen), so a click on a
colony leader asks at once; a click on the leader of that star only selects nothing. On the ship page a ship and an officer are clicked
in any order. Question H 0x119 (leader, place) when he arrives at once, H 0x118 (turns, leader, place) otherwise; in string-table language
4 the leader comes before the turns. When the post is taken a **second question** names the leader who loses it: H 0x11B, or H 0x11A when
he is still on his way. He becomes idle. Support ships take no officers: warning H 0x12C. *Verified*, except the language order (static).

**Names in the texts:** rank word + name; in H 0x11A, 0x11B, 0x122, 0x123, 0x126 and on the hire popup followed by the joiner and
the record's title (+0x0F) when it has one. **The joiner** (0x97588, *static* 2026-12-27, the same in the German program): H 0x182, the feminine one, for the leaders 10, 22, 34, 37, 39
and 60, H 0x110 for all others. In French and Italian H 0x186 before a title that begins with a vowel (0x8F8DC; in French the signs that show a letter with an accent count too); in
Italian the leaders 26, 43 and 52 have a third article, a fixed text of the program (#1565).

**Leaving** (RETURN, Escape): leaders "on the move" become idle, then the empire is recalculated, also when no order was given: the economy numbers of the player record
change right there, not only in the next turn (*verified*: player +0xAC, +0xB2, +0xB4, +0xC2 after a hire).

**Spies** are not handled on this screen; their orders are on the race relations screen ([`diplomacy-screen.md`](diplomacy-screen.md) "Spies on the way").

### Hire popup

**It draws when it opens** (0xC5FB0, *verified* 2026-12-26, #1399, 1.31 English: an empire of four colonies without a capitol, the state of the generator read before and after): nothing with a
capitol, else `rnd(1)`, `rnd(2)` .. `rnd(n)` for its n colonies, every time the box opens, also when the answer is REJECT. HIRE, REJECT and leaving the screen draw nothing. The box after a turn does the same
([`turn-reports.md`](turn-reports.md)). Classic notes every opening as a step of the visit (`LeaderAction::ask`); the Remake does not draw here.

`MAINPUPS.LBX` picture 0x30 centred on the screen; offsets from its corner: title (11, 12) 285 x 33 (rank, name, title), portrait (13, 55),
skill lines from (95, 58) 195 wide, text (14, 149) 281 x 62, REJECT (44, 226), HIRE (175, 226). Buttons: pictures 0x3A, 0x3B on this screen,
0x31, 0x32 after a turn; there the skill values stand 6 pixels further right. The text after a turn keeps the space its sentences begin with: it counts for the line
break and for the centring (*verified*, #235: seven offers pixel equal; a line as wide as the box starts one pixel left of it). Text: H 0x124 (upkeep 1) or 0x125 (name, cost, upkeep).

**After a turn** the same popup asks when a leader offers to join (player +0x5A1 = the record), after the research report and choice:
text E 2 (rank and name, cost, upkeep, gift sentence). The gift sentence: E 0xD0, then per technology E 7 with its name, ", " between
them; record 0x2F adds E 0xCF with the next government's name (E 636 + number) when the empire has the first stage of one (even number in +0x89F). Every
technology of the record is named, also one the empire knows. A text that is higher than its box gets narrower blanks, pixel by pixel, before anything else (0x102FD8; other boxes that use this printer were not looked at). The answer
shows E 4 (hired) or E 6 (rejected), and the next click closes, but **only on Tutor and Easy: from Average on the box closes with the answer** (0xC7ADA compares the
difficulty byte 0x191CB0 with 2; *verified* 2026-12-29, 1.31 English, #2349: one save with the difficulty written into memory while the box asks: 0 and 1 wait for a click, 2 and 4 go on to
the next window by themselves). Classic does the same, the Remake shows the answer on every difficulty. With a treasury below the cost only E 5 is shown, until a click. HIRE is dull
with E 5 and E 6: it is not drawn, the box picture holds the dull button. Rejected = on offer for
30 turns. +0x5A1 becomes 0xFF (*verified*: hired for both kinds, rejected, too expensive; the gift sentence with one
and three technologies and with the government, 2026-12-24).

**Keys of the offer after a turn** (*verified* 2026-12-20, 1.31 English, #227/#269): while the question stands Escape and the space bar do nothing, Enter clicks at the pointer (on HIRE it hires, *verified* 2026-12-27, #1560); **R**
rejects (the answer text shows, the popup stays); **H** hires (*verified* 2026-12-24: the answer text, and 30 BC less when the popup closes). After the answer
**Enter** or a click closes the popup, **Escape, the space bar and other letters do not** (*verified* 2026-12-24), but **N** and **Y** do: the fields of the two buttons have these keys then (*verified* 2026-12-27: Y pressed, N by the field table). The remake used to reject on Escape and to close on any key in this popup: both are changed for the offer after a turn; the popup of the
leaders screen ignores Escape, too, while the question stands (*verified* 2026-12-23, #235); its other keys were not compared. With German data the sentence names the currency with the language's own letters ("MC" where the English text
says "BC"), while the value of a money skill carries the fixed "BC" of its table row (see "Skill lines"): both occur in the original (*verified*: the German
sentence; the fixed text from the earlier table check, no German leader with a money skill was at hand).

### Remake

`ui::LeadersScreen` runs the steps of a visit on a copy of the game (the travel times depend on the state at opening) and sends them as **one**
command when the screen is left ([`../design/commands.md`](../design/commands.md)). `ui::LeaderOfferScreen` is the popup, `app/leader_offers.cpp`
the offer after a turn. The LEADERS button of the colony screen, or the
portrait of the leader that stands in its place, opens the screen on the colony's star (*verified* for the portrait).

The popup of the leaders screen says nothing about the technologies a leader brings, only the offer after a turn does. The Remake can name
them on this screen too (#704, [`../design/comfort-features.md`](../design/comfort-features.md)); Classic follows the original.

**Titles and language.** The original takes the leaders' titles from its own language data when it loads a save (an English save shows German titles in the German
edition, *verified*): 0x10E2F calls 0x7AB13 at the end of loading, which copies each title up to its end mark over the record's, so a save written
then holds them. The remake does the same in both modes (`save::set_leader_titles`, #269), so every place that shows a leader has them. The skill texts and all messages are in the language of the data.

**Draws of the offer** (*verified* 2026-12-26, generator read in the running original, #1399): every opening of the box that offers a leader draws `rnd(1)` to `rnd(n)` for the n colonies of an
empire without a capitol, here as after a turn. The number of the colony is then taken for a planet's to find the star (0xC7ADA).

**The star of the offer after a turn** (*verified* 2026-12-29, 1.31 English, #2277): with a zoomed map this can be seen, for the map goes to the star of the window ([`game-menu.md`](game-menu.md) "Windows that move the map").
Ten cases from recorded games, map zoomed in to scale 10, corner of the map (0x19198C, 0x191990) and star of the window (0x17B1AC) read while the box stood there:

| Empire | Capital's colony, its star | Star of the planet with the colony's number | Map before | Map under the box |
|---|---|---|---|---|
| capitol, both stars in sight | 2, star 7 at 334,124 | star 2 at 77,109 | corner 19,49 | corner 0,0: star 2 (star 7 would give 81,0) |
| the same, star 2 out of sight, growing boxes off | the same | the same | 99,1 | stays, although star 7 is in sight |
| the same, growing boxes on | the same | the same | 99,1 | 0,0 |
| capitol, a large galaxy | 1, star 7 at 950,105 | star 0 at 634,398 | 200,98 | 381,198: star 0 in the middle |
| capitol, another game | 3, star 17 at 41,453 | star 3 at 499,198 | 198,1 | 246,0: star 3 |
| no capitol, 4 colonies | the first by lot | star 0 at 441,365 | 1,1 | 188,165: star 0 |
| no capitol, 7 colonies | the second by lot | star 2 at 480,68 | 1,1 | 227,0: star 2 |
| no capitol, 5 colonies | the fourth by lot | star 7 at 266,208 | 99,1 | 13,8: star 7 |
| no capitol, 2 colonies | the second by lot | star 7 at 266,208 | 1,1 and 99,1 | 13,8: star 7 |
| no capitol, 5 colonies, map not zoomed | the second by lot | star 3 | the whole galaxy | the window has star 3 |

The lot: of the draws `rnd(1)` to `rnd(n)` the last one that gives 1 names the colony (0xC5F5C). Counted back from the generator while the box stood there, the draws give the colony seen in all five.

## Open

- The planet rotation counter and the extra cases: one of six stars of the colony page differs in 175 pixels and one in 1 pixel
  (a planet whose frame phase is not the common counter's, hypothesis; to be measured).
- The monster-sighting variant (no capture).
- Only read from the code, not seen live: the message H 0x114.
- Help texts of a skill (a right click on a skill line).
