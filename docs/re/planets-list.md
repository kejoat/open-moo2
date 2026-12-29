# The planets list screen: planets, restrictions, sorting, scrolling, star map

Status 2026-12-15 (issues #133 and #146). How the 1.31 original builds its planets list (screen id 0x20 of the screen
dispatcher; the screen of the PLANETS button of the main screen), in own words with own names (`labels.csv`). Sources:
static reading of the 1.31 EXE in Ghidra (a private copy of the shared project) and headless DOSBox Staging 0.83.1
captures of the English 1.31 install (instance ids 15 and 16), compared pixel for pixel with the remake. Sibling
screens: [`colonies-list.md`](colonies-list.md) (the other list reached from the bottom bar), [`galaxy-map.md`](galaxy-map.md),
[`star-system-popup.md`](star-system-popup.md). Pictures: [`formats/lbx-images.md`](formats/lbx-images.md); texts:
[`formats/lbx-text.md`](formats/lbx-text.md), [`formats/lbx-fonts.md`](formats/lbx-fonts.md). No game data and no game
texts here: texts are given as string-table numbers, formats are described by their fields, buttons by their place.

**Marks:** *verified* = reproduced against a raw capture (every pixel of the region equal, see "Verification");
*static* = read in the code, not compared with a capture; *hypothesis* = a guess.

## What the screen is

A table of the planets the player has explored and could still settle or study, one row per planet, eight rows on the
screen, with a scroll bar, three sort buttons, five switches that hide planets ("display restrictions"), a small map of
the galaxy that frames the star of the row under the pointer, two buttons that send a colony ship or an outpost ship to
the chosen planet, and RETURN. In the original the screen is mainly a colonisation aid: the SEND buttons and the
row clicks order ships, in the remake too (see "Sending ships").

## Opening and leaving

- From the galaxy map a left click on the PLANETS button of the bottom bar (the button is part of the frame picture; the
  rectangle used by the remake, x 85..158, y 428..473, is read from captures: the original's mouse field was not
  examined) *verified* (opening). The screen sets the current screen to the map again when RETURN is clicked
  (*verified*).
- The screen's variables (sort button, restrictions) are program globals that survive leaving the screen, the turn of another human and loading
  (*verified* 2026-12-24, #291); the list itself opens at its top. Classic does the same (`ui::PlanetsListChoices`), the Remake starts every opening with
  the start values (sort 0, only the range restriction on), which is what a fresh game shows.
- The screen changes no game data except ship orders.

## Which planets, in which order

- **Listed** = every planet slot (in slot order, at most 360) that has all of:
  1. planet kind 3 (a real planet; asteroid fields and gas giants have the kinds 1 and 2),
  2. is not a colony of the viewer (owner of the planet's colony = the viewer) and is not an outpost of anybody (colony
     byte +6 non-zero); a colony of another empire stays listed,
  3. its star is explored by the viewer (star byte +0x33, bit of the viewer) or the viewer is **all-seeing** (player byte
     +0xE75 non-zero, set once a hired officer has the lore skill, or byte +0x8BA non-zero), and the star is not a black
     hole (star class byte +0x16 = 6), and
  4. passes the switched-on restrictions below. *Verified* (the list of a save with every star explored equals the
     capture; the sorted order of all three buttons, below).
- **Restrictions** (five switches, top to bottom on the screen; a planet is hidden when the test is true):

| Switch | Hidden when | Notes |
|---|---|---|
| 1 | another empire is present at the planet's star: any of the star's planets has a colony (or outpost) of an empire other than the viewer, or a ship of another empire is in orbit at the star (ship word +0x65 = the star number) **and the viewer sees it** (the original walks its list of ship stacks, the fleets the viewer's scanners show: galaxy-map.md "Fleets"; a frigate of another empire at an unseen star does not hide the planets, *verified*) | |
| 2 | the viewer's race has a gravity penalty on the planet (see "Gravity penalty") | |
| 3 | planet byte +0x0B (food per farmer) is 0 | |
| 4 | the mineral class (planet byte +0x0A) is 0 or 1 (ultra poor, poor) | |
| 5 | the star is not in the viewer's extended range (see "Range"); **on at the start** | variable order in memory: gravity, hostile, mineral, enemy, range |

  Variables (data VA): sort 0x17A306, gravity 0x17A308, hostile 0x17A30A, mineral 0x17A30C, enemy 0x17A30E, range
  0x17A310 (s16 each). *Verified* for the enemy and gravity switches (clicked in the running game, the variables read
  back).
- **Rebuilding.** Every change of a switch rebuilds the list from the planet table (planet order) and sorts it, **but
  only when the number of matching planets differs from the number of the old list**; with the same count the old list
  (and its order, and the scanned star) stays. After a rebuild the first row is pulled back: with fewer than 8 listed
  planets it is 0, when fewer than `first + 8` planets are left it becomes `count - 8` and the thumb value is set by the
  formula in "Scroll bar". *Read*. The equal-count rule never shows a wrong list: one click only adds or only takes away planets, so the same number means the same planets.
- **Sorting** (three buttons, sort variable 0..2): a C library `qsort` over the 28-byte records, descending by
  - 0: planet type (byte +8; a higher number first),
  - 1: industry per worker of the mineral class (the economy table `economy.mineral_industry`: 1 2 3 5 8),
  - 2: the viewer's maximum population on the planet (`econ_planet_max_pop_for_player`).
  Ties are **not stable**: the order is whatever the library's sort leaves; the remake reproduces that sort exactly
  (`sim::watcom_qsort`: shell sort with the gaps 3 and 1 below 16 elements, else three-way partition with a pivot of
  median of 3 / 9). *Verified* for all three buttons on a list of 21 planets (capture after each button; pixel
  equal). Pressing another sort button sorts the list as it is (not from planet order) and forgets the scanned star. A rebuild with a changed count forgets it too; afterwards the pointer scans again, so a pointer that crosses rows on its way (a straight move from a button to the top of the screen) leaves the last row's star scanned (*verified* 2026-12-20, #272, English and German).
- **Gravity penalty** (the `-NN%` line below the gravity word): for the viewer's race, with light gravity pick (player byte
  +0x8A9), heavy gravity pick (+0x8AA), else "normal" race, and the planet's gravity 0 low, 1 normal, 2 heavy:
  50 for (light gravity race, heavy) and (normal race, heavy) and (heavy gravity race, low); 25 for (light gravity race, normal)
  and (normal race, low); else 0. *Verified* (a row of a normal race on a light gravity planet shows 25).
- **Range** (switch 5): the **extended range** is `3 * R / 2` (integer) parsecs, R = player word +0x324 (the ship range
  in parsecs; set by a routine that picks the best researched range technology; value 4 at the start). A star is in
  range of an empire when it has a colony or outpost there (star byte +0x38, bit of the empire), or some star where the
  empire has a colony lies within the range and the lane between them is not blocked (star bits +0x1F..+0x27: bit `s` of
  the other star's lane bits is the lane to star `s`; blocked lanes are skipped), or the star's wormhole partner (byte
  +0x29) is explored by the empire and is in range as before. The test is
  `dx^2 + dy^2 <= (30 * range)^2` with star coordinates in 30ths of a parsec. The viewer's range counts; so does that of
  every empire the viewer has an alliance with (player byte +0x627 + empire = 2), with the viewer's own range value.
  *Verified (oracle)* with the fleet movement, whose range routines (0xFF4E9, 0xFF593, 0xFF5F8) these are, and for the start values (the capture lists the planets of the own and the
  nearest stars; with the switch off 51 planets appear).
- **Name** of a planet: the star's name, a space and a roman numeral, the planet's place among the star's planets (the
  number of occupied orbit slots up to and including its own), as in the colonies list. *Verified* (ten rows).

## Layout and pictures (all verified, Classic 640 x 480)

Picture entries of `PLNTSUM.LBX` (84 entries): 0 background (640 x 480, **carries all 256 colours** of the screen palette),
1..3 the sort buttons (60, 66, 57 wide, 24 high; frame 0 normal, frame 1 chosen), 4..8 the restriction buttons (183 wide,
20..22 high; frame 0 off, frame 1 on), 9 and 10 the SEND buttons (156 x 23 and 157 x 25, three frames: 0 unavailable,
1 available, 2 chosen), 11 and 12 the scroll arrows (11 x 19, 12 x 19), 13 the scroll bar's frame (13 x 409), 14 RETURN
(156 x 25), 15..25 the star markers of the map (5 x 5, five frames; frame 0 is drawn unless a star is blinking),
26..75 the planet pictures (`26 + type * 5 + size`; sizes 0..4 tiny to huge, 18..28 pixels), 76..83 small marker
pictures by empire colour (the colony and outpost ship icons of the rows).

Drawing order of a pass: clear to 0, the background at (0,0) (column headings, panels), the field buttons (sort,
restrictions, arrows, RETURN), the planet pictures, the star map, the scroll bar, the row texts, the scanned star's
line, ship markers and finally the two SEND buttons.

| Part | Position | Notes |
|---|---|---|
| Rows | row `r` (0..7) starts at y = 39 + d[r], d = 0, 55, 109, 164, 219, 274, 329, 383 (end of the table 479); mouse field x 18..414, y 36 + d .. 86 + d | |
| Planet picture | x = 18 + (86 - w) / 2, y = 45 + d[r] + (25 - h) / 2 (integer division towards zero) | |
| Name column | centre x 61; clip x 18..104, y from the row top to the row top + d[r + 1] | see "Row texts" |
| Fact columns | centre x 140 (climate), 217 (gravity), 311 (minerals), 386 (size) | |
| Sort buttons | y 200, x 441, 501, 567 | the chosen one frame 1 |
| Restriction buttons | x 441, y 266, 289, 312, 335, 358 | on = frame 1 |
| SEND buttons | (454, 386) and (454, 413) | |
| RETURN | (454, 440) | |
| Scroll arrows | up (422, 16), down (421, 448) | |
| Scroll bar | track x 421..431, y 37..444 (frame picture at (421, 37)) | see "Scroll bar" |
| Star map | box x 443..622, y 17..132 (180 x 116) | see "Star map" |
| Scanned star text | centre x 533, box top 143 | |

## Row texts

All texts are printf-style formats of the H string table (`HESTRNGS.LBX`) and words of the E string table; the formats
come from the player's data. Fonts: font 2 (height 12) and font 1 (height 9); **no outline or shadow** on this screen
(the colonies list's outline is not used here; *verified*: the capture has no outline pixels). Every string is printed
centred (`left = centre - width / 2`, integer; width = sum of glyph widths plus the font's spacing).

**Text colours** (palette indices of the colour slots 0..7; slot 0, slots 1..7, then slot 2 is overwritten):

| State | No colony on the planet | Colony of the empire with colour `k` (b = 0xCF + 6 k) |
|---|---|---|
| 0 normal | slot 0 = 0x40, 1..7 = 0x41, slot 2 = 0x43 | slot 0 = b, 1..7 = b + 4, slot 2 = b + 2 |
| 1 pointer on the row | slot 0 = 0x40, 1..7 = 0xFF, slot 2 = 0x42 | slot 0 = b, 1..7 = b + 5, slot 2 = b + 3 |
| 2 pointer on a row that no ship can reach (only with a SEND button chosen) | slot 0 = 0, 1..7 = 0x8A, slot 2 = 0x40 | slot 0 = b, 1..7 = b + 3, slot 2 = b + 1 |

*Verified* for states 0 and 1 without owner (every pixel of the rows equal).

Per row (y0 = 39 + d[r], h2 = height of font 2, f = the font used for the name):

| Text | Position / font | Content |
|---|---|---|
| Special line | font 1, centre 61, top y0 | E string 697 + special code; only for a planet whose special byte (+0x0F) equals its star's special byte (+0x28) and is one of 4, 5, 6, 7, 10 |
| Name | fitted font, centre 61, top y0 + 50 - 2 * height(f) | the planet's name |
| Owner / guardian | font 1, centre 61, top y0 + 50 - height(font 1) - 2 | a bracketed text: the race text of the empire that has a colony on the planet (player record +0x15), or, when nobody has and a monster is in orbit at the star (ship owner byte +0x63 >= 8, mode 0, star = ship word +0x65), the monster's name from the game data by its owner number (E strings 659 for 9, 173, 246, 272, 281, 324 for 10 to 14), not the ship record's name: an English save shows the German name in the German original (*verified* 2026-12-19 for the guardian of the Orion star) |
| Climate | fitted font (width < 65), centre 140, top y0 + (50 - 2 * h2) / 2 - 4 = y0 + 9 | E string of the planet type (the colonies list's climate words) |
| Food | font 1, centre 140, top = climate top + height of the fitted font + 4 | H 0x141 with planet byte +0x0B |
| Gravity | font 2, centre 217, top = climate top (+ h2 / 2 when there is no penalty line) | the gravity word; with a penalty (> 0) H 0x142 (the percentage) in font 1 at top + h2 + 4 |
| Minerals | font 2, centre 311, top = climate top | the mineral class word; font 1 line at + h2 + 4: H 0x152 with the class's industry per worker |
| Size | font 2, centre 386, top = climate top | the size word; font 1 line at + h2 + 4: H 0x143 with the viewer's maximum population |

**Fitted font** (name, climate): start with the font and horizontal spacing 2; while the text is not narrower than the
limit (86 for names, 65 for climate words) the spacing drops by one down to 1, then the font becomes the next smaller
one (spacing back to 2); the smallest font tried is font 1 (*static*; no capture needed one).

## Scroll bar

The bar is the library's generic vertical scroll bar. Record fields (word indices): position `P` (the value of the
thumb's centre, measured **up** from the track's end), `H` thumb height, `N` listed planets, `V` = 8 visible, `F`
first row, `L` = 407 track length. Rules (*verified* for the thumb picture; the arithmetic of the arrows *verified* with
12 clicks):

- `H = L` when `N < V`, else `(V * L + V - 1) / N`.
- the thumb's top is `L - P - H / 2` below y 38; `P` is kept within `H / 2 .. L - H / 2`. At the start `P = L - H / 2`.
- the thumb is drawn as ten vertical lines x 423..432 (the clip x 421..431 cuts the last), colours 150, 149, 149, 148,
  148, 147, 147, 146, 146, 145, from the top to the bottom of the thumb; then the frame picture (13) over the track.
- one step **down**: `F + 1`; past `N - V` it becomes `N - V` and `P = H / 2`; else `P -= L / N`. One step **up**: `F - 1`;
  at 0 or below `F = 0` and `P` goes to the top; else `P += L / N`. (No scrolling when `N <= V`.) Sorting does not move
  the first row; the restrictions pull it back as above, with `P = L - ((F * 1000 / N) * L) / 1000` (not exact at the
  end of the track: *static*).
- **The bar pass** (the generic bar routine, once per drawn pass; *verified* with arrow clicks and map-star clicks):
  the bar record keeps the position `P`, the previous position `Q` (-1 before the first pass), the last committed position
  `C` and the first row `F`. A pass with `Q = -1` stores `Q = C = P`. Otherwise, when `Q != P` and `|P - C| > H / 2` the
  position is clamped to `H / 2` to `L - H / 2`, `F` is recomputed as `(L - H / 2 - P) * 10 / (L * 10 / N)` (the same
  quantity as the thumb value of one step but in tenths: **not** an exact inverse of the one-row steps), `N - 8` at
  the bottom end and at least 0, and `Q = C = P`. A smaller change leaves `Q` and `C` alone. A position that had to be
  clamped always recomputes `F` and stores `Q = C = P`. The one-row routines (arrows, keys) also store `Q = C = P`, so
  they never trigger the recomputation. A **click on a map star** sets `F` to the planet's place `i` and `P = L -
  (L / N + 1) * i`: for a place near the top the position lies above the track end and is clamped, which gives `F = 0`
  (the list does not move for the first few places, *verified*: 21 planets, a star whose first planet is the fourth);
  for a far place `P` jumps by more than half a thumb and `F` becomes the recomputed row (50 planets, place 12: `P = 299`,
  `F = 9`, *verified* from the record in memory). In a long list the planet ends above the visible rows (V202 in
  [`original-bugs.md`](original-bugs.md)): Classic keeps that, the Remake sets the first row itself and lets the bar follow (#1315).
- **Clicks and dragging** (#275, *verified* with captures of five screens): while the left button is held with the pointer over the bar's field
  (here 16 x 408 from (418, 37)), every pass sets `P` to the pointer's height above the track's end, and the bar pass above moves the
  list when `P` is more than half a thumb away from `C`. So the thumb's centre follows the pointer at once, the rows in jumps. Out of
  the field nothing moves until the pointer is back over it; the release ends it. No row reacts meanwhile. In the original a button pressed
  elsewhere and then moved onto the bar takes it as well, and so it does in Classic (#2437); the Remake wants the press on the bar.
- **Where this bar is used**: field corner, track length and visible rows: planets (418, 37), 407, 8; fleets (605, 86), 234, 5; the
  leaders' ship page (612, 45), 121, 3; fleet panel box + (192, 66), 102, 3; the special and weapon boxes of the ship design. The second
  kind, whose lower thumb end follows the pointer, is in [`colonies-list.md`](colonies-list.md) "Scroll position". The field list of
  the research dialog has arrows only, the box for loading and saving has neither.
- **Keys** (*verified* by pressing them): the digits `1` to `5` switch the five restrictions top to bottom; `-` scrolls up
  one row and `+` one row down (the thumb moves as the arrow clicks do); `C` and `O` belong to the SEND
  buttons (see "Buttons" for when) and Escape to RETURN (*verified* 2026-12-24, #920, in the table of the click fields of the running game). The sort buttons have no key. The remake accepts the digits, up / down /
  page up / page down (the script format of `--input-script` has no `+` or `-`) and Escape.

**More rows than pixels (Remake, #1796):** the original's bar moves by whole pixels a row, so by none when the list has more rows than the track pixels (fleet panel from 307 ships on, planets list from 408
planets on, the leaders' posts from 122 stars on), and its height ends at 0. Such a list has a bar of at least 8 pixels with places and rows in proportion (`ui::ScrollBar::long_list`). Shorter lists are as in the original, and so is the fleet
panel of Classic, the only one that can come so far there.

## Star map

The box x 443..622, y 17..132 shows every star: the 5 x 5 marker `15 + class` centred on `(cx, cy)`,

    cx = 443 + (x * 1000 / S) * 10 / 2811      (x = star word +0x0F)
    cy = 17 + (y * 1000 / S) * 10 / 3448       (y = star word +0x11)

with S = the whole-galaxy scale of the save (15 for 36 stars), drawn at `(cx - 2, cy - 2)` in star order. Class: 10 for a
black hole (star class 6), 8 for a brown star (class 5), the colour number of the empire that the star mark says holds the star
(colour = player byte +0x26), else 8. The mark is **not** the stored byte +0x14 of the file but the colony-derived `star_mark` (the viewer when it has a
colony at the star, else the visible empire with the most colonies, `docs/re/labels.csv`), the same as the fleets screen. *Verified* (every star
of the map equal) and *verified 2026-12-17* (1.31 EN, headless): a save whose stored marks were edited (two stars given an empire mark, the viewer's
home star cleared) opens the planets list with a byte-identical picture to the unedited save, i.e. the original redraws the marks from the colonies
before the list shows them (#155). The remake recomputes them too.

**Scanned star.** The pointer moving onto a row (its field) sets the scanned star to the star of the row's planet; a left
click on a star's 6 x 6 field of the map (from 2 left of and above its place, computed with the divisors + 1, *verified* 2026-12-25 with the field table) sets it to that star and, when more than 8 planets are
listed, scrolls the list to the star's first listed planet, with the bar pass above (*verified*; a star with no listed planet
opens the warning box, "Warning box", *verified*; with 8 or fewer planets listed a click on a star only scans it; *verified*
that the pointer resting on a map star does not scan it). It stays when the pointer leaves, and is cleared when a sort button is pressed or a restriction replaces the
list. **The row scanned last is remembered** also while the pointer is elsewhere: coming back to that same row scans nothing, so a star picked
on the map stays scanned until another row is touched (*verified* 2026-12-19, #235: first row, click on a star, first row again: still the clicked star;
second row: its star). The arrows, the bar and a restriction forget the row, a sort button too (*verified* 2026-12-27, 1.31 English, headless: the same row place touched before and
after a click on another sort button: scanned again; until then this said, from the code, that it does not). The remake does the same. On opening none is set (the remake); the opening captures of the original show the star of the row the pointer last
hovered on its way (hypothesis: the pointer moves through the screen), which is why the comparison cases move the
pointer explicitly. While one is set the map draws a hollow box 9 x 9 around the
marker (x and y from -4 to +4 around the centre) in colour `0xE2`, or in `0xD4 + 6 * k` when the star is the home star of
the empire with colour `k`, and a line under the map: font 2, colours 0x40, 0xFF, 0x43 (slots 1, 3..7 = 0xFF), centre
x 533, top `143 + (height(font 2) + 2) / 2`, with the star's name, H 0x145 in red (0xCF, 0xD3, 0xD2, 0xD3 ...) for a
black hole, H 0x94 for a star the viewer has not explored. *Verified* for a row hover (every pixel of the map and the
line equal, own and foreign star). With a SEND button chosen the line shows travel times and a route line is drawn, see
"Sending ships".

## Buttons

- Sort buttons: radio group, the chosen button frame 1. Restrictions: toggles, frame 1 when on. Both *verified*.
- SEND buttons (state from the ship check and the button-state routine): with at least one listed planet, if the viewer has
  a colony ship that is not already colonising (ship kind byte +0x11 = 1, not in transit, in orbit or ordered without a
  colonise order): the colony button is chosen (frame 2) and the outpost button has frame 1 when an outpost ship (kind 4)
  exists, else frame 0; with only outpost ships the outpost button is chosen; with neither both have frame 0.
  *Verified* for "colony ship present" (frame 2 / 0) and "no ship" (0 / 0).
- **The outpost button is dead when the list opens** (*verified* 2026-12-24, #920; a fault of the original): the check at the opening (0x99E07) writes the mark "colony ship found"
  for an outpost ship too, so the button gets no click field and no key `O`, although it is lit. With a colony ship and an outpost ship free a click on it does nothing. The fields
  are made anew when a question or notice of an order was closed; then the button and its key work. With only outpost ships the choice is right by itself. Repair: `fix.ui.planets_both_ships` (#1000; the letters
  and the line on the map below belong to it). After such a question a button that is lit without a free ship of its kind has no field either (*static*).
- Clicking an available SEND button chooses it (frame 2; the other button gets frame 1 even when it has no ship) and sets
  the send choice (0 colony, 1 outpost); clicking the chosen one makes it available again and the choice -1. The choice
  decides which ships the trip times and the row colour state 2 refer to (*verified* 2026-12-24); the line on the map see "Route line". While the hyperspace-flux event runs both are dark and
  nothing can be chosen (remake: `PlanetsListView::hyperspace_flux`, #1003). The trip planner refuses every trip then, so no route line is drawn either (*verified*, two pictures of 2026-12-24). That holds in the original for a race whose ships fly through the
  flux, too (0x9A07B asks only for the event, *static*); Classic does the same, **the Remake offers such a race its ships** (`offer_fast_ships`).
- **After every click on a row that has a ship to send** (also when a question is answered with NO) the button check runs
  again as on opening: with a free colony ship the choice is colony ships, else with a free outpost ship outpost ships, and the
  other button is lit only when it has a free ship. So after the last colony ship got its course the next row click sends the
  outpost ship, without a re-route question (*verified* 2026-12-19, #255; check 0x9a07b, called from the row scan 0x9b04d).
- **When the last free ship of both kinds gets its course** both SEND buttons are drawn dark (frame 0) and take no click, but the send choice
  stays: the line under the map still shows trip times, and a click on a row asks to re-route the nearest ship (H 0x139). No route
  line is drawn for a ship that has a course. Sorting keeps this state. A display restriction that replaces the list ends it: the
  rows are drawn as unreachable and the line shows the star's name only. Reopening the list starts without a choice (*verified*
  2026-12-19, #255; remake: `planets_list_reset_buttons`, `PlanetsListShip::passed_over`).
- RETURN leaves (*verified*).

## Sending ships (static reading, order and flow observed 2026-12-15)

**Choice.** `ship_button` is -1, 0 (colony ships) or 1 (outpost ships). On opening with a free colony ship it is 0 (the
colony button chosen), with only outpost ships 1, else -1 (*verified*). Every one of the viewer's ships of kind 1 or 4 with a
mode below 3 is in the **ship summary** (8 bytes: colony ship slot, outpost ship slot, icon id, flags); the *free* ones (in
orbit, or with a move order and no colonise order) light the SEND buttons.

**A ship that already stands at the planet's star (*verified* 2026-12-20, English 1.31, #313).** A click on a free planet of the star
where the colony ship is in orbit gives the ordinary notice with a travel time of 0 turns. No question follows, now or after any
turn (three turns ended, stardate 3500.1 to 3500.4: no question, no colony): the ship keeps its orbit and the order can be
given again. This matches the reading of the movement pass (`fleet-movement.md`, "After an arrival"): the question to settle
comes only after an arrival. **Classic keeps it** (the list lays the course, nothing settles). **The Remake** asks at once with
the colonise question of the ordered planet (R string 175 for a colony ship, 176 for an outpost ship); YES founds through the
command of the fleet panel's button (`FoundByShip`, then the landing scene), NO gives no order at all and leaves the ship as it
was (`app::send_settles_here`). The settled planet leaves the list at once; the other rows keep their planets and their order
(`ui::planets_list_view_changed`).

**Escape and the notices over the list** (*verified* 2026-12-28, English 1.31, the table of fields read after every step in
two saves, five runs, #2039; the older rule of #409, "once no ship is left", was wrong): Enter and a click always close a notice, Escape
only when the first place of the box in the table of fields holds no key ([`input-fields.md`](input-fields.md), "The first place
of a box"). The list has 9 fixed fields, then SEND COLONY SHIP and SEND OUTPOST SHIP when they have a field, one field for each
ship icon in the visible rows, 8 rows, 2 arrows, one per star, the scroll bar and RETURN (Escape). The fields are made at the
opening (without icons) and again after a box of an order. So:

- several free ships: the first notice closes with Escape. Then the icon of the ordered ship adds a field, the first place of
  the next box is the place where the last notice had its field, and this and all later notices ignore Escape;
- a single ship: its button loses its field when its icon gets one, the number stays, and every notice closes with Escape;
- the table outlives the visit. The list opens without the field of the icon, so the RETURN of the longer list before stands at
  the first place of the box: the first notice of the second visit ignores Escape, too (*verified*). The fleets and the leaders
  overwrite the places (*verified*), the map, the colonies, the races and the info screen do not; what a turn leaves is *open*: in one recorded turn a key of an
  earlier turn was still there, the same turn from a fresh load had none.

The red warning box of the list (a star without listed planets, an order that cannot be undone) puts its field into the same table (0x77433 through 0x77961): after a first
notice it ignored Escape twice, a click closed it (*verified* 2026-12-28). In the same way a question can lose its Y or N after a question answered with NO (*static*). Classic does the same
(`PlanetsFieldTable`, cleared by the fleets, the leaders and a new date); the Remake closes every notice with Escape.

**Trip planner and the nearest ship.** For every ship of the summary and every star the original runs the trip planner
(`fleet-movement.md` "The trip planner": the eta in turns and an ok flag, plus a *blocked* flag when a black hole lane
refuses the trip). A star with a listed planet that the ship reaches gets the ship as the **nearest** of its list records when
`eta + weight` is smaller than the current best; the weight is 0 for a ship in orbit, 1000 for one with a move order, 2000 for a
ship on the way, so free ships win, and the first of equals stays. The star's reach flag is set. A star nobody reaches whose
refusal was a black hole lane marks its records *blocked*. The remake's list takes the trip times from the planner
that also moves the ships (`sim::plan_move`), so that nebulae, officers and rival zones count and the message after an order names
the same turns (*verified* 2026-12-19 for a star inside a nebula: 3 turns); `save::plan_trip`, the reading from a save without the
data files, leaves those out (arrival times *verified* against the original's lines for four stars and eight rows, below).

**The line under the map** (scanned star `s`; font 2 unless noted; text colour sets neutral 0x40 0xFF 0x43 0xFF (then 0xFF), red
0xCF 0xD3 0xD2 0xD3 (then 0xD3), green 0xDB 0xDE 0xDD 0xDE (then 0xDE); *verified* pixel for pixel with the pointer on each of the
eight rows of a save with a colony ship, with a star click and for the neutral state; the strings are H numbers):

| Case | Text | Colours |
|---|---|---|
| a SEND button is chosen, `s` has a listed planet and is *blocked* | H 0x144 with the star name, **font 1**, top = 143 + height / 2 | red |
| the pointer is on a row whose star a ship reaches (the scan came from the row) | H 0x69 (one turn) or 0x6a with the nearest ship's eta and the star name; for an unexplored star H 0x14c with the eta | green |
| black hole star | H 0x145 | red |
| explored star, no send choice | the star name | neutral |
| explored star, send choice, no ship reaches it or it has no listed planet | H 0x146 + the name | red |
| explored star, send choice, reachable | H 0x150 (one turn) or 0x151 with the eta + the name (the name alone when the eta is 0) | green |
| unexplored star, no send choice | H 0x94 | neutral |
| unexplored star, send choice, unreachable | H 0x147 | red |
| unexplored star, send choice, reachable | H 0x14b (one turn) or 0x14c with the eta | green |

(The row form needs the nearest ship, so a row of a planet no ship reaches gives the star form: "cannot reach". When the choice is taken back while a row's form stands there, the line is **empty** until the pointer comes
to another row; *verified* 2026-12-24, #1001.) A row
whose planet no ship can reach is drawn in **colour state 2** while the pointer is on it and a SEND button is chosen.

**The order (click on a row with a SEND button chosen; *observed*, flow *static*).** The row's mouse field click
(`planets_list_scan_fields`) finds the nearest ship of the chosen kind of the row's planet; with none nothing happens. Otherwise
`planets_list_send_nearest` runs:

1. a second ship for a planet that already has a colonise order of that kind asks for confirmation (H 0x134, the planet's
   name); NO leaves everything unchanged;
2. a ship with a move order or on the way asks to re-route it (H 0x139 or 0x13a with the ship and the stars; *observed*:
   the confirmation box has YES and NO); a ship that already has a colonise order for the same planet gets a message instead
   (H 0x138). *Hypothesis:* H 0x139 names the old goal also when the empire has never been there (what chooses between the two sentences was not read); `fix.ui.unexplored_star_name` takes the
   sentence without a star (H 0x13a) then (#2023);
3. the trip is planned; when it is ok and the star is guarded by a monster a confirmation names the monster (H 0x13b outpost
   ship, 0x13c colony ship);
4. the ships get the move order (`set_destination`: mode 2, word 1000 + star, trip fields), a message box with a CLOSE button
   says that the ship has a course laid for the star with the eta (H 0x13d / 0x13e, *observed*), `_last_ship_moved` is set,
   the ship's **colonise order** is stored (ship word +0x24 = 1, +0x1C = the planet number: saved in the game, *verified* by
   saving after an order and reading the colonise order and the icon back), the summary and the icons are rebuilt;
5. when the trip is refused a warning box says so (the hyperspace flux text H 0x13f is the one for that event).

**Remake (2026-12-17, #184, #204):** a row click with a SEND button chosen runs the flow `send_flow` of the app: the questions of
steps 1 and 2 (confirmation boxes with H 0x134 / 0x135, 0x139 / 0x13a; the refusal message 0x138 for the same planet; the
re-route question *verified* 2026-12-19, see below), then `MoveShips{ship, star,
colonise_planet}` (step 4) and the message box after the order (H 0x13d / 0x13e with ship name, star name and eta: *verified*, the
colony screens' notice box, green text; over this screen its text ramp starts at 0xA0, see Open points) or, for
the hyperspace flux, H 0x13f. The guard question (step 3, H 0x13b / 0x13c with the star and the monster name, *observed*) comes last of the questions.

**When the order is carried out (#202, *verified live* 2026-12-17).** Not in the turn that gives it when the ship is already at the
star (no arrival, no colony after three turns). A ship that flies to the star arrives, and after that turn the original asks
whether to colonise the preselected planet; YES founds the colony (details: [`fleet-movement.md`](fleet-movement.md) "Colony ship
landing"). The remake asks and sends `ColoniseShip` ([`colonise-question.md`](colonise-question.md)).

**Undoing an order** (`planets_list_undo_send`, *verified live* 2026-12-19, #235, unless noted). A click on a row's ship icon asks whether to take
the order back (H 0x14d / 0x14e); YES sends the ship, without a planet to found a colony on, to the star it stands at, else to the nearest star with an
own colony that is not blockaded ("nearest" = the fewest turns of the trip planner, the lowest star number among equals), else to the capital (*read* for the last two); NO changes
nothing. **An order of an earlier visit cannot be taken back at once:** when the list is opened anew, ships with an order are left out of the nearest ships (0x99AFA), so the row's icon finds no
ship and a message (the warning box with the lights) says that the order cannot be undone (H 0x149 / 0x14a; *verified* 2026-12-24, #920: a ship in flight, one still at home with the order in the save, and one ordered,
list left and opened again; without leaving the list the same click asks). After every question of the list, also one answered with NO, it looks at **all** ships of the kind that is chosen then (0x9AF72): from then on
the old order of that kind can be taken back, too (*verified* 2026-12-24, #1002: two colony ships, one ordered in the visit before; a question about the other one, NO, and the icon asks).
While the question about undoing is open the line under the map shows the turns of the way back ("0 turns to" the row's star for a ship still in orbit), because the program has one place for the trip it
planned last; under every box of the list no row is lit (*verified*, same session). Classic does the same
(`PlanetsListScreen::set_original_orders`); the Remake takes back every order at any time. The ship meant is the row's nearest one of the icon's kind. **The icon has no mouse field when the list opens:** a click on it
is then a click on the row. The fields are made only after a send or undo question of the list was closed, for the rows that show an icon at that moment
(colony icon x 100 - w .. 100, outpost icon x 102 .. 102 + w; *verified* 2026-12-24, #920: 88 to 100 and 102 to 114, 11 high. The outpost ship's icon is drawn at x 18, so its field lies beside
the name, not on the picture). The remake (`app::undo_send_flow`, `ui::PlanetsListScreen::set_undo_handler`):
Classic has the original's fields, the Remake takes a click on every icon that is drawn. The remake orders since #146 and #204: a row click with a SEND button chosen sends the move command with the colonise order.

## Ship icons and map markers (*verified*)

- **Row icon.** `planets_list_ship_etas_update` stores in a list record's bytes +0x1A (colony ship) / +0x1B (outpost ship) the
  trip time of every ship of the viewer with a colonise order for that record's planet; a record with a byte >= 0 and < 128 shows
  a small ship icon: the colony ship's at the bottom of the name cell at `x = 102 - w`, `y = delta[r] + 84 - h` (`w`, `h` = the
  picture's size, `delta[r]` the row offset), the outpost ship's at `x = 18`, the same picture (*verified* 2026-12-24, #920). The picture is `PLNTSUM.LBX` entry 76 for the first empire colour (12 x 10, an opaque 8 x 6 ship
  symbol in its middle; entries 76 to 83 by empire colour: *verified* for 0 and one other, 2026-12-24). *Verified* pixel for pixel on a save
  with an ordered colony ship (the row of the ordered planet).
- **Map markers** (*verified* pixel for pixel 2026-12-19, #235, for one colony ship; outpost ships 2026-12-24, #920). Drawn in this order: route
  line, frame of the scanned star, letters, and the stars over them all. Every free ship shows the small letter c (colony ship) or o (outpost
  ship), font 0, at `(cx + 5, cy - 4)`. The code also has "oc" at `(cx + 2, cy - 4)`, but the list of ships has an entry for each ship, never one for both kinds, so with both at one
  star the letters stand on each other and with a box only the later one shows (*verified* 2026-12-24: an o alone; repair: `fix.ui.planets_both_ships` writes the "oc"). `cx, cy` = centre of the ship's star; colour slots 00 3A 3A 43 42 41 3F 3F.
  While the pointer scans a row a ship of the chosen kind can reach, a box of colour 1 (text width + 1, font height + 1; one letter: 5 x 7) stands behind
  it and the letter glows, that of the other kind too (the code asks for the chosen kind only in the "oc" that never comes, 0x9AC79): slot i shows colour slot `i + p`, kept in 1 .. 7, p = -1, 1, 3, 1, -1 ... one step a pass (p read from memory).
- **The list of the ships** (`planets_list_ship_summary_build`; 0x5D41E, 0x5DDE0, *verified* 2026-12-24 with three saves): place after place in the order of the first ship of each place in the ship table, whatever kind it
  is; at one place the warships, then colony ships, transports, outpost ships. So of a colony and an outpost ship at one star the o lies on top. Remake: `ships_by_stack`, both modes.
- **Route line, both kinds of ship free:** the original takes the line of the **other** kind (0x9BC46 asks for button state 1, "lit", where 2 is "chosen"): with colony ships chosen an outpost ship's, one pixel further right,
  and the other way round (*verified* 2026-12-24, #920 and #1001). It starts at the ship whose trip to the star was entered last as the best of its kind, because the row has one field for both kinds (+0x15): when the list
  opens the last one in the list of the ships, after a question of the list only the chosen kind is entered again (*verified* 2026-12-24, #1001: colony ship at home, outpost ship at another star; the line starts at the
  outpost ship, after an order at home). Repair: `fix.ui.planets_both_ships`, then the line is that of the chosen kind and its nearest ship.
- **Route line.** With a SEND button chosen or not (*verified* 2026-12-24, #1001: the choice taken back, the line stays; then a colony ship's, or an outpost ship's when no colony ship is free), from `(cx + 6, cy - 1)` (outpost ships `cx + 7`), so it begins under the letter's box, to the centre of the
  scanned star: the original's patterned line (galaxy-map.md "Movement lines") with the colours E2 E3 E4 E5 E4 E3 E3 E2, one step a pass; only when the
  rough distance (longer way + half of the shorter) is above 10. A pass of the list has no fixed length
  (it does not wait for the timer, measured 2026-12-19); the 110 ms noted before are the passes of the warning box ([`animation-speeds.md`](animation-speeds.md)).
  In the remake both move with the screen clock (`draw_small_map`); the data test's `look=any` accepts one of the looks.
- **The scanned star twinkles** (*verified*, same captures): its marker steps through its five pictures, one a pass; all other stars show the first.

## Warning box (*verified* pixel for pixel)

The box of a map star click without listed planets (`warning_box_show`): picture `WARNING.LBX` 0 (331 x 191, seven frames,
the light strips at x 166 to 179 and 459 to 472 step 0..6 and back, one step per pass; our frames equal the captured ones) with
its own palette part, remapped to the screen palette, drawn at the top-left corner (154, 144): the remap list is the identity,
then every colour of the picture's palette part maps to the closest screen colour by the colour search of the star popup
(`ui::ColourFinder`). The text is H 0x14f with the star name, font 4 on the remapped ramp: slot 0 = list[0xC0], slots 1 and 3 to
7 = list[0xC2], slot 2 = list[0xC1] (0xC0 comes from the text-box base colour table, 0xA0 / 0xC0 / 0xE0 by box kind and screen
group), wrapped to 226 pixels, each line centred as `210 + (226 - w - 1) / 2` and the paragraph's centre at y 239 (line pitch
18). The centre uses a floor division (a line as wide as the text area, numerator -1, starts one pixel left: *verified* with a
capture of such a line, #231). Seven lines or more are printed in font 3 ([`hall-of-fame.md`](hall-of-fame.md) section 1). The box is modal: Escape closes it, Enter as a click at the pointer; letters and the space bar do nothing (*verified* 2026-12-24, #920); a mouse click closes it and
presses nothing below it (*verified* 2026-12-28 with a sort button, a restriction and RETURN under the pointer, 1.31 English, headless; until then this said that it acts on the list, #2054). The star of
the map or the row that lies under the pointer then is scanned at once, with the right button too (*verified* 2026-12-28), without a new box (*verified*, #231; the pointer's later move onto the list row it had scanned before keeps that star, see "Scanned star").

## Verification (2026-12-15)

Headless DOSBox Staging, English 1.31 install, the sample save at stardate 3500.1 with every star marked explored (star
byte +0x33 |= 1) and, for the captures compared below, the human empire's ships removed (so no ship icons, blinking
letters or travel lines). The remake's list (`ui::PlanetsListScreen`, `--planets`) against the raw capture of the
opened list: **every pixel equal** except the mouse pointer (it is in the capture) in: the start list (with and without a
colony ship in orbit: the SEND button frames), the list sorted by each of the three buttons, with each of the enemy and gravity
restrictions switched on and the range one off, scrolled with the keys (four rows down, two up, to the end and one back; a
restriction switched after that), a hover on a row of a planet nobody owns and on one with a foreign colony (map frame, star
name, text colours), and the scroll bar through all of that (the thumb values of the original's quirks included, e.g. after
the range restriction is switched off with 21 planets and then 50). 15 captures are replayed by the data-gated test
`tests/ui/planets_list_data_test.cpp` (`OPENMOO2_PLANETS_CASES`). The order of equal keys was checked with a list of 25
planets (climate sort, many ties): it equals the original's, which the unit test `watcom_qsort` keeps as a known answer.

**Part 2 (#146, same day).** *Why clicks on the scroll arrows and map stars did not register:* not the game. The headless
harness' pointer lands 1.5 % short of the target (gain 0.645 mickeys per pixel: 7 pixels at x = 427) and its homing leaves y a few
pixels off, so the 11-pixel arrows and 5 x 5 map stars were missed; the original's field code is the same for them as for RETURN
(`mouse X Y left --exact` of the harness: gain 0.6548 and a read-back of the game's pointer variable, `original/tools/headless`).
With exact clicks: the arrows scroll one row per click (3, 21 and 21 + 2 clicks equal the captures), a click on a map star
scrolls or clamps as described and a click on a star without listed planets opens the warning box (equal to the captures; three of
the seven light frames were also compared one by one). Also equal: the eight rows of a save with a colony ship hovered one by one
(trip lines, colony button chosen), a star click with its trip line, and a save with an ordered colony ship (row icon, hovers).
Since #235 the map rectangle (route line, letters) is compared in the ship cases too.

## Open points

**Notice text shade over this screen (#205, solved 2026-12-17).** The original's notice box text over the planets list uses the
palette entries 0x34 (the light shade) and 0xDC (the dark shade); the remake used to take 0xE0 for the light one. The input of the
colour search differs, not the search: the box's text ramp is a base colour of the box's own palette that depends on the screen
under the box (`box_text_colours` 0xa64ab: 0xA0 for a notice + 3 x the screen group; the planets list is in group 0 like the
galaxy map, the colony screens in group 2, hence 0xA6 there). Ramp 0xA0..0xA2 of `TEXTBOX.LBX` looked up in this screen's palette
gives exactly 0xDC / 0x34. The remake's SEND notice now passes `ui::kNoticeTextBaseMap` (0xA0) and the SEND questions the question
ramp 0xE0 (group 0; compared below, #205). Found with the same palette (memory dump of the running original):
the light shade of 0xA6..0xA8 is 0xE0, of 0xA0..0xA2 0x34.

Not examined: the space-width reduction of the fitted font.

## Code labels (own names, `labels.csv`)

planets_list_run 0x9d252, planets_list_draw 0x9d0c6, planets_list_fields_add 0x995d1, planets_list_build 0x9a2ba,
planets_list_sort 0x9bbed, planets_list_row_print 0x9bf70, planets_list_scan_print 0x9c600, planets_list_map_draw
0x9caa0, planets_list_thumb_draw 0x9a1f0, planets_list_scan_fields 0x9b04d, planets_list_buttons_update 0x9a07b,
planets_list_ship_check 0x99e07, planets_list_pictures_load 0x9a709, planet_enemy_present 0x9aaed,
planet_gravity_penalty 0x9af07, planets_list_explored_flags 0x9bb40, galaxy_box_draw 0x90c4f, galaxy_box_star_xy
0x911d5, supply_range_ok 0xff5f8 (aux 0xff4e9, 0xff593), supply_range_ok_ext 0xff68a,
empire_range_update 0x10034d, empire_sees_all 0x79e06, star_explored_by 0x79e32, star_view_allowed 0xa44fc,
star_monster_guard 0x7a47a, planets_list_ship_summary_build 0x99afa, planets_list_eta_to_star 0x9a5e8, planets_list_nearest_ship 0x9b287,
planets_list_send_nearest 0x9b2c7, planets_list_undo_send 0x9cd24, planets_list_ship_etas_update 0x9cfa8,
planets_list_distances_reset 0x9af72, planets_list_colony_distances_set 0x9b7f1, planets_list_route_line_draw 0x9bc46,
planets_list_marker_xy 0x9a4f1, planets_list_marker_print 0x9ac79, warning_box_show 0x77433, confirmation_box_show 0x77658,
picture_remap_palette_create 0x133d16, scrollbar_draw 0xa0226, scrollbar_height 0xa00f1, scrollbar_first_item 0xa0040,
scrollbar_clamp 0xa0125, scrollbar_down 0xa015d, scrollbar_up 0xa01c6, text_centered_print 0x1210fd, font_fit_style 0x8fda1,
font_colors_set 0x8e5c5, owner_text_colors 0x9a04b, player_text_colors 0x99f38; data: `planets_list_sort_choice`
0x17A306, `planets_list_filters` 0x17A308..0x17A310, `planets_list_records` (pointer to the 28-byte records) 0x1945A0,
`planets_list_bar` (the scroll bar record) 0x18F5C4, `planets_list_scanned` 0x1919BC, `planets_list_row_delta` 0x17A2B8.
DOSBox linear address = data VA + 0x21E000.

**SEND questions compared with the original (2026-12-18, #205, *verified*).** Seven edited save copies played in the headless 1.31
original and in the remake through the real send flow (input script, whole box area compared): the second-ship question, the
re-route question, the same-planet message (three variants) and the guard questions for a colony and for an outpost ship are
pixel-equal (the second-ship box differs in 17 pixels where the original's pointer sits). Two differences were found and fixed:
the second-ship text (H 0x134 / 0x135) and the same-planet message (H 0x138) name the *star*, not the planet; and when two
ships cost the same, the one that already has the colonise order for that planet wins (observed with the ordered ship in the lower
slot, in the higher slot and farther away; so the same-planet message appears, not the second-ship question). The hyperspace flux
message **never shows** on this list: while the flux runs both SEND buttons are dark and no kind of ship is chosen (*verified* 2026-12-24, #920: the choice stays -1 before and after
a click on the button), a click on a row does nothing, and the event cannot begin while the list is open.

