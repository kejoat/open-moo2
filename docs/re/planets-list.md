# The planets list screen: planets, restrictions, sorting, scrolling, star map

Status 2026-12-15 (issue #133). How the 1.31 original builds its planets list (screen id 0x20 of the screen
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
row clicks order ships. **The remake is read-only**: it draws the SEND buttons in their state but does not offer them
(see "Open points").

## Opening and leaving

- From the galaxy map a left click on the PLANETS button of the bottom bar (the button is part of the frame picture; the
  rectangle used by the remake, x 85..158, y 428..473, is read from captures: the original's mouse field was not
  examined) *verified* (opening). The screen sets the current screen to the map again when RETURN is clicked
  (*verified*).
- The screen's variables (sort button, restrictions) are program globals that survive leaving the screen; the remake starts
  every opening with the start values (sort 0, only the range restriction on), which is what a fresh game shows.
- The screen changes no game data except ship orders (not offered by the remake).

## Which planets, in which order

- **Listed** = every planet slot (in slot order, at most 360) that has all of:
  1. planet kind 3 (a real planet; asteroid fields and gas giants have the kinds 1 and 2),
  2. is not a colony of the viewer (owner of the planet's colony = the viewer) and is not an outpost of anybody (colony
     byte +6 non-zero); a colony of another empire stays listed,
  3. its star is explored by the viewer (star byte +0x33, bit of the viewer) or the viewer is **omniscient** (player byte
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
  formula in "Scroll bar". *Static*; the equal-count rule is the code's (the remake follows it).
- **Sorting** (three buttons, sort variable 0..2): a C library `qsort` over the 28-byte records, descending by
  - 0: planet type (byte +8; a higher number first),
  - 1: industry per worker of the mineral class (the economy table `economy.mineral_industry`: 1 2 3 5 8),
  - 2: the viewer's maximum population on the planet (`econ_planet_max_pop_for_player`).
  Ties are **not stable**: the order is whatever the library's sort leaves; the remake reproduces that sort exactly
  (`sim::watcom_qsort`: shell sort with the gaps 3 and 1 below 16 elements, else three-way partition with a pivot of
  median of 3 / 9). *Verified* for all three buttons on a list of 21 planets (capture after each button; pixel
  equal). Pressing another sort button sorts the list as it is (not from planet order) and forgets the scanned star.
- **Gravity penalty** (the `-NN%` line below the gravity word): for the viewer's race, with low-gravity pick (player byte
  +0x8A9), high-gravity pick (+0x8AA), else "normal" race, and the planet's gravity 0 low, 1 normal, 2 heavy:
  50 for (low-gravity race, heavy) and (normal race, heavy) and (high-gravity race, low); 25 for (low-gravity race, normal)
  and (normal race, low); else 0. *Verified* (a row of a normal race on a low-gravity planet shows 25).
- **Range** (switch 5): the **extended range** is `3 * R / 2` (integer) parsecs, R = player word +0x324 (the ship range
  in parsecs; set by a routine that picks the best researched range technology; value 4 at the start). A star is in
  range of an empire when it has a colony or outpost there (star byte +0x38, bit of the empire), or some star where the
  empire has a colony lies within the range and the lane between them is not blocked (star bits +0x1F..+0x27: bit `s` of
  the other star's lane bits is the lane to star `s`; blocked lanes are skipped), or the star's wormhole partner (byte
  +0x29) is explored by the empire and is in range as before. The test is
  `dx^2 + dy^2 <= (30 * range)^2` with star coordinates in 30ths of a parsec. The viewer's range counts; so does that of
  every empire the viewer has an alliance with (player byte +0x627 + empire = 2), with the viewer's own range value.
  *Static* and *verified* for the start values (the capture lists the planets of the own and the nearest stars; with the
  switch off 51 planets appear).
- **Name** of a planet: the star's name, a space and a roman numeral, the planet's place among the star's planets (the
  number of occupied orbit slots up to and including its own), as in the colonies list. *Verified* (ten rows).

## Layout and pictures (all verified, Classic 640 x 480)

Picture entries of `PLNTSUM.LBX` (84 entries): 0 background (640 x 480, **carries all 256 colours** of the screen palette),
1..3 the sort buttons (60, 66, 57 wide, 24 high; frame 0 normal, frame 1 chosen), 4..8 the restriction buttons (183 wide,
20..22 high; frame 0 off, frame 1 on), 9 and 10 the SEND buttons (156 x 23 and 157 x 25, three frames: 0 unavailable,
1 available, 2 chosen), 11 and 12 the scroll arrows (11 x 19, 12 x 19), 13 the scroll bar's frame (13 x 409), 14 RETURN
(156 x 25), 15..25 the star markers of the map (5 x 5, five frames; frame 0 is drawn unless a star is blinking),
26..75 the planet pictures (`26 + type * 5 + size`; sizes 0..4 tiny to huge, 18..28 pixels), 76..83 small marker
pictures by empire colour (the colony and outpost ship icons of the rows, not drawn by the remake).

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
| Owner / guardian | font 1, centre 61, top y0 + 50 - height(font 1) - 2 | a bracketed text: the race text of the empire that has a colony on the planet (player record +0x15), or, when nobody has and a monster is in orbit at the star (ship owner byte +0x63 >= 8, mode 0, star = ship word +0x65), the monster's name (the remake takes the ship record's name; *verified* for the guardian of the Orion star) |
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
- **Keys** (*verified* by pressing them): the digits `1` to `5` switch the five restrictions top to bottom; `-` scrolls up
  one row and `+` one row down (the thumb moves as the arrow clicks do); the data also holds the letters `C` and `O` (the SEND
  buttons) and Escape (RETURN), *static*. The sort buttons have no key. The remake accepts the digits, up / down /
  page up / page down (the script format of `--input-script` has no `+` or `-`) and Escape.

## Star map

The box x 443..622, y 17..132 shows every star: the 5 x 5 marker `15 + class` centred on `(cx, cy)`,

    cx = 443 + (x * 1000 / S) * 10 / 2811      (x = star word +0x0F)
    cy = 17 + (y * 1000 / S) * 10 / 3448       (y = star word +0x11)

with S = the whole-galaxy scale of the save (15 for 36 stars), drawn at `(cx - 2, cy - 2)` in star order. Class: 10 for a
black hole (star class 6), 8 for a brown star (class 5), the colour number of the empire whose home star it is (star byte
+0x14 below 8, colour = player byte +0x26), else 8. *Verified* (every star of the map equal).

**Scanned star.** The pointer moving onto a row (its field) sets the scanned star to the star of the row's planet; a left
click on a star's 6 x 6 field of the map (at the marker's top-left) sets it to that star and, when more than 8 planets are
listed, scrolls the list to the star's first listed planet (the original shows a message box when it has none; *static*
for the click: the harness' clicks on the map did not register; *verified* that the pointer resting on a map star does not
scan it). It stays when the pointer leaves, and is cleared when a sort button is pressed or a restriction replaces the
list. On opening none is set (the remake); the opening captures of the original show the star of the row the pointer last
hovered on its way (hypothesis: the pointer moves through the screen), which is why the comparison cases move the
pointer explicitly. While one is set the map draws a hollow box 9 x 9 around the
marker (x and y from -4 to +4 around the centre) in colour `0xE2`, or in `0xD4 + 6 * k` when the star is the home star of
the empire with colour `k`, and a line under the map: font 2, colours 0x40, 0xFF, 0x43 (slots 1, 3..7 = 0xFF), centre
x 533, top `143 + (height(font 2) + 2) / 2`, with the star's name, H 0x145 in red (0xCF, 0xD3, 0xD2, 0xD3 ...) for a
black hole, H 0x94 for a star the viewer has not explored. *Verified* for a row hover (every pixel of the map and the
line equal, own and foreign star). With a SEND button chosen the line shows the travel time of the nearest ship and a
line is drawn from that ship to the star (not modelled).

## Buttons

- Sort buttons: radio group, the chosen button frame 1. Restrictions: toggles, frame 1 when on. Both *verified*.
- SEND buttons (state from the ship check and the button-state routine): with at least one listed planet, if the viewer has
  a colony ship that is not already colonising (ship kind byte +0x11 = 1, not in transit, in orbit or ordered without a
  colonise order): the colony button is chosen (frame 2) and the outpost button has frame 1 when an outpost ship (kind 4)
  exists, else frame 0; with only outpost ships the outpost button is chosen; with neither both have frame 0.
  *Verified* for "colony ship present" (frame 2 / 0) and "no ship" (0 / 0).
- RETURN leaves (*verified*).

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
Clicks on the scroll arrows and on map stars did not register in the headless harness, so those were not compared.

## Open points

Not examined or not drawn: the ship orders (SEND buttons, clicking a row with a ship chosen, the "cannot reach" colour
state 2, the travel time line, the line from the ship on the map, the blinking colony / outpost letters on the map and the
colony / outpost ship icons at the rows' bottom corners of planets with ships on the way), clicking a star on the map
(scrolls the list to its first planet; *static*), dragging the scroll thumb, the keys of the original, the event that
blocks the SEND buttons (hyperspace flux), the exact format of the name line of the scanned star (two strings), the
original's mouse field of the PLANETS button, the space-width reduction of the fitted font.

## Code labels (own names, `labels.csv`)

planets_list_run 0x9d252, planets_list_draw 0x9d0c6, planets_list_fields_add 0x995d1, planets_list_build 0x9a2ba,
planets_list_sort 0x9bbed, planets_list_row_print 0x9bf70, planets_list_scan_print 0x9c600, planets_list_map_draw
0x9caa0, planets_list_thumb_draw 0x9a1f0, planets_list_scan_fields 0x9b04d, planets_list_buttons_update 0x9a07b,
planets_list_ship_check 0x99e07, planets_list_pictures_load 0x9a709, planet_enemy_present 0x9aaed,
planet_gravity_penalty 0x9af07, planets_list_explored_flags 0x9bb40, galaxy_box_draw 0x90c4f, galaxy_box_star_xy
0x911d5, star_in_ship_range 0xff5f8 (aux 0xff4e9, 0xff593), star_in_ship_range_ext 0xff68a,
player_range_update 0x10034d, empire_sees_all 0x79e06, star_explored_by 0x79e32, star_view_allowed 0xa44fc,
star_monster_guard 0x7a47a, scrollbar_draw 0xa0226, scrollbar_height 0xa00f1, scrollbar_first_item 0xa0040,
scrollbar_clamp 0xa0125, scrollbar_down 0xa015d, scrollbar_up 0xa01c6, text_centered_print 0x1210fd, font_fit_style 0x8fda1,
font_colors_set 0x8e5c5, owner_text_colors 0x9a04b, player_text_colors 0x99f38; data: `planets_list_sort_choice`
0x17A306, `planets_list_filters` 0x17A308..0x17A310, `planets_list_records` (pointer to the 28-byte records) 0x1945A0,
`planets_list_bar` (the scroll bar record) 0x18F5C4, `planets_list_scanned` 0x1919BC, `planets_list_row_delta` 0x17A2B8.
DOSBox linear address = data VA + 0x21E000.
