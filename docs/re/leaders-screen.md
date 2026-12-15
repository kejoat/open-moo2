# The leaders screen: panels, pages, skill lines, star map

Status 2026-12-15 (issue #151). How the 1.31 original builds its leaders screen (screen id 0x1D of the screen dispatcher; the
screen of the LEADERS button of the main screen), in own words with own names (`labels.csv`). Sources: static reading of the
1.31 EXE in Ghidra (a private copy of the shared project) and headless DOSBox Staging 0.83.1 captures of the English 1.31 install
(instance ids 17 and 18), compared pixel for pixel with the remake. Sibling screens: [`planets-list.md`](planets-list.md) (same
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
hires an offered leader, assigns a leader to a ship or a star, sends one back to the pool or dismisses one. **The remake is
read-only**: it draws every button in its state and offers none of the actions (see "Open").

## Opening and leaving

- From the galaxy map a left click on the LEADERS button of the bottom bar (the rectangle used by the remake, x 313..386,
  y 428..473, is read from captures: the original's mouse field was not examined) *verified* (opening). A click on RETURN and the Escape key
  leave to the map; the Enter key does nothing *verified* (headless, screen id read from memory).
- The page is a program global that survives leaving the screen. **A new game's first opening shows the colony page**
  (*verified* on a freshly loaded save). Coming from the colony screen it opens on the colony page and shows the star of that
  colony (*static*). The remake always opens on the colony page and shows the capital's star.
- Keys (*verified*): `s` shows the ship officers page, `c` the colony page. A click on a tab field did not switch the page in
  the headless harness (the first click after a screen change only shows a tooltip, later clicks did not register either); the
  fields are hidden fields at (156, 11) and (9, 11), as wide as the tab pictures.

## Which leaders are listed

*Verified* by captures with offers, idle, working, travelling, limbo leaders.

- A **leader record** is listed on the page of its kind (record byte +0x23: 0 ship officer, 1 colony leader) when its **employer**
  (+0x3A) is the viewer and its status (+0x39) is 0, 1, 2, 3 or 4 (not the pool 0xFF, not dead 0xFE). The first **four** in record order
  fill the panels, so a fifth leader of a kind is not shown.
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
frame), 21 + record the portrait (73 x 88), 88 + skill / 2 the skill icons (16 x 16, 27 of them), 115..129 small ship icons (animated),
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
| HIRE / POOL / DISMISS / RETURN | (313, 441), (388, 441), (463, 441), (538, 441) | dull HIRE when no leader of the page is offered; dull POOL and DISMISS when the page lists nobody |
| Star arrows | prev (327, 205), next (568, 205) | in the background; they step through the viewer's colony stars |
| Star line | centred at x 466, top 210 | page 1 only, see "Texts" |

## Panels

For panel `s`: `top = 34 + 109 s`, `y = top + 4`, left x of the text 92, width 204.

| Text | Position / font | Content |
|---|---|---|
| Name | font 3, spacing 1, outline style 4 (outline colour 0), left = (160 - width) / 2 + 22 + 92, top `y` | rank word + a space + the record's name. Rank word = E string 776 + level (ship officers) or 782 + level (colony leaders), level 0..5 |
| Cost lines | font 0, colour slot 0 = 0x3B, `y` and `y` + height(font 0) | offered (status 4): "N BC" right-aligned at x 294 + 1, under it H 0x108 right-aligned the same; others: upkeep "N BC" (H 0x10A when it is 0) and under it H 0x109, both **left**-aligned at 294 - width(H 0x109) |
| Status line | fitted font (start font 2, spacing 2, width < 74, no smaller than font 1, outline style 4), centred at x 49, top = top + 97 + max(0, 12 - (height + 12) / 2) | status 0: H 0x10B; status 2: H 0x10C; status 1: the ship's or star's name; status 4: H 0x10D with 30 - age, colours red |
| Arrival turns | font 2 heavy outline (style 5), red colours, centred at x 8 + 83 / 2 on the portrait, top = top + 45 - height / 2 | H 0x12F with the turns left, only status 1 and turns > 0; four horizontal lines the text's width: y - 4 colour 0x81, y - 3 colour 0x4B, y + h colour 0x4B, y + h + 1 colour 0x81 |
| Skill line k | row y = `y` + 16 + 17 k; icon at (94, row - 4); name at x 116 | name = E string of the skill's row (see "Skill lines") + a space; font 3, spacing 1, outline style 4 |
| Skill value | right-aligned at x 293 + 1 on the row | the format of the skill's row |

The monetary unit is printed by language: English and the other languages but German "BC", German "MC" (static: the original picks a
3-byte unit string by language; the remake prints "BC").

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
with the row's format: 0 "N%", 1 "+N", 2 "+N%", 3 "-N%", 4 "-NBC", 5 the fixed text "+10BC", 6 "+15BC" (the two wealth skills). The
icon is skill / 2 of the 27 skill pictures. *Verified* (every skill shown in the captures: 9 different skill rows, levels 0..4).

## Texts

H string numbers: 0x108 / 0x109 / 0x10A (cost lines), 0x10B, 0x10C, 0x10D (status lines), 0x12F (arrival turns), 0x92 and 0x93 (the
star line with a colony leader that is on the way: one turn / several turns); E strings: the rank words (776..781 ship, 782..787
colony), the skill names (the numbers are the 5th column of `leaders.skill`).

**Star line (page 1)**: fitted font (start font 3, spacing 2, width < 203, min font 1, colours normal), centred at x 466, top 210:
the star's name; with the viewer's colony leader at the star (star byte +0x42 + empire = the record) "name (leader)" when it has
arrived (+0x37 = 0), else H 0x92 / 0x93 with (name, leader, turns). *Verified* for no leader and for "one turn"; "several turns"
static.

## Star map

The same routine as the planets list ([`planets-list.md`](planets-list.md) "Star map") with the box x 306, y 235, w 318, h 169:
`cx = 306 + (x * 1000 / S) * 10 / (506000 / 318)`, `cy = 235 + (y * 1000 / S) * 10 / (400000 / 169)`, the 5 x 5 marker `130 + class`
drawn at (cx - 2, cy - 2), clipped to the box. *Verified* (every star of three saves). On page 1 the **chosen star** gets a hollow box
(x cx - 5 .. cx + 5, y cy - 6 .. cy + 5) in colour `0x6E + flash`, where the flash value counts up and down with the frames (2 on
entering; 4 in the captures) *verified* except the animation; a star that is displayed but not chosen is boxed in 0x1E (*static*).
The original also draws a small fleet icon beside a star where the viewer has a fleet (a 6 x 5 picture up and right of the
star): **not drawn by the remake**.

## Verification

Captures of the English 1.31 install, headless, pointer at (330, 10) (or on the panel for the hover case), compared with
`tests/ui/leaders_screen_data_test.cpp` (`OPENMOO2_LEADERS_SCREEN_CASES`, `MOO2_LBX_DIR`):

| Case | What | Result |
|---|---|---|
| `live2` colony page | two offers (ages 29 and 3), one leader on the way (1 turn), the fourth panel empty | 0 pixels differ outside the ignored regions |
| `live2` colony page, pointer on panel 0 | hover colours | 0 |
| `live2` ship page | one idle officer, three empty panels, HIRE dull | 0 |
| `var` colony page | idle, working, offer (age 0), limbo leader; ranks 0..3, skill values | 0 |
| `var` ship page | idle, working (turns 0), travelling (turns 4), offer; ranks 1, 2, 4 | 0 |
| `start` colony / ship page | nobody listed: dull POOL, DISMISS and HIRE | 0 |

Ignored regions: the capture's mouse pointer, the system display / ship icon grid box (x 300..629, y 10..199; not drawn),
the flashing star box and the fleet marker (x 436..455, y 258..281), and one pixel of the Spy skill icon whose stored value 255
shows as grey (138, 138, 146) in the capture where the palette 0 of `FONTS.LBX` has white (the screen palette differs from palette
0 in index 255; the cause is not known).

## Open

- **System display** of the colony page (the box (300, 12) shows the star system: sun, orbit rings, planets, ship icon) and its two
  arrow buttons: the same widget as the star system popup but another layout; not drawn.
- **Ship icon grid** of the ship page (15 big ship icons with the scroll bar) and the small ship icons and lines on the map: not drawn.
- **Actions**: HIRE (the first offered leader, the hire popup), POOL (send the selected leader back), DISMISS (with a confirmation
  box), assigning a leader to a ship (click the ship icon) or a star (click the star), the arrows' star cycling, the scroll bar: not
  offered. The routines are `leaders_screen_run` and `leaders_screen_fields_check` (labels).
- The flash animation of the chosen star box (the remake draws the entry value 2).
- Help texts of a skill (a right click on a skill line); the German monetary unit.
