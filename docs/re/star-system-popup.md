# The star system popup of the galaxy map

Status 2026-12-15 (issue #88). How the 1.31 original builds the popup that opens when a star is clicked on the galaxy
map, in own words with own names (`labels.csv`). Sources: static reading of the 1.31 EXE in Ghidra (a private copy of
the shared project) and headless DOSBox Staging 0.83.1 captures of the English 1.31 install (the colony-screen sample
save, stardate 3500.1). Pictures: [`formats/lbx-images.md`](formats/lbx-images.md); neighbours:
[`galaxy-map.md`](galaxy-map.md), [`colony-screen.md`](colony-screen.md). No game data and no game texts here (string
numbers only).

**Marks:** *verified* = reproduced against raw captures (every pixel compared, by a throw-away Python compositor and
by the remake's data-gated test); *static* = read in the code only; *hypothesis* = guess.

## Which popup, where

- The popup is a **moveable box** drawn on the main screen (screen 0) with the map window as clip rectangle
  (22,22)-(527,421). All pictures are `BUFFER0.LBX`; the box is **347 x 273** (picture 73). Box slot 0 of the popup
  box table is the system popup (`popup_boxes`, #77).
- **Position (static + verified for two stars):** from the clicked star's screen position (sx, sy):

  | sx | sy | box x | box y |
  |---|---|---|---|
  | < 253 | < 200 | 527 - 347 = 180 | 421 - 273 = 148 |
  | < 253 | > 200 | 180 | 22 |
  | > 253 | < 200 | 22 | 148 |
  | otherwise (also sx = 253 or sy = 200) | | 22 | 22 |

  *Verified* for all four rows (2026-12-24, the box's place read from memory for eight stars): stars at (150, 74), (143, 387), (490, 345), (469, 189) and others.
- **Explored or not** (the system-visibility check, static + *verified* 2026-12-20 #272: the viewer's explored bit **or** an all-seeing viewer, player byte +0x8BA or the lore byte +0xE75, and the star is not a black hole; the galaxy map still names such stars in brackets): an
  explored star shows the system view below; an unexplored one the *description variant*: the same frame, title =
  H string 363 (verified), and below the title a paragraph with H string `15 + star class` (class 4 = the red star
  of the capture; verified for that class). If the viewer has met an empire that owns a colony there, the title is
  the format string 362 with the star name (*verified* 2026-12-24: such a star beside one without a colony, both unexplored).

## Layers in drawing order (explored star, verified unless marked)

All coordinates relative to the box origin (bx, by). Palette: the screen's, unchanged, except colours 192..255 which
the popup overwrites for the planet sprites (below).

1. **Frame** `BUFFER0` 73 at (0,0): borders, the black starfield, the title bar, the bottom bar with the CLOSE button.
   No palette part.
2. **Sun** `BUFFER0` 83 + star class (sprite sizes 32x34 .. 35x36) at
   `x = bx + (347 - sprite height) / 2`, `y = by + (273 - sprite width) / 2` (the original mixes up width and
   height; same result for every class that is as wide as high within one pixel). Drawn *after* the planets instead
   when the planet of orbit slot 0 has an orbit frame (see below) in 0..2 or 12..15 (static).
3. **Planets** in the order of ascending sprite y (the table is sorted by it), each: ring, then planet.
   - **Orbit position:** angle `a = ((star * 7 + stardate10) * 5311 / (orbit * 100 + 150 + star)) % 360` (integers,
     truncating; `stardate10` = stardate x 10, 35001 at 3500.1, star = star number). All 32 bits of the date count (*verified*
     2026-12-27, the original's routine 0xEBEEB in the emulator with dates up to 100000; the Remake and Classic do the same, #1604). Radii in tenths of a pixel per
     orbit 0..4: x 464, 704, 949, 1199, 1423; y 242, 372, 502, 632, 751 (`orbit_radii_table`). `dx = rnd10(cos(a) * rx)`,
     `dy = -rnd10(sin(a) * ry)` with `rnd10(v) = (v + 5) / 10` for v >= 0 and `-((5 - v) / 10)` otherwise (after the
     original's own +5 / -5 bias on cos / sin). The original's sin/cos are table based: `r * round(65536 * sin(a))`
     rounded with `(t + 0x8000) >> 16`, quadrant folded (the table equals `round(65536 sin)` for 0..89 degrees, 90 is
     special-cased). Frame number of the light direction `f = (a * 32 + 192) / 360`, 32 becomes 0.
     Verified: the model reproduces the three planets' stored positions (read from the running game) exactly.
   - **Planet size and sprite box:** run-time table `planet_dim_table` by size 0..4 = 19, 20, 22, 22, 24 pixels (gas
     giants use index 4); sprite top-left relative to the box: `(172 + dx - dim/2, 135 + dy - dim/2)`. Verified
     (the orbit-0 planet and its marker exactly, two more by a colour fit).
   - **Ring:** `BUFFER0` 77 + orbit (288x154, frame 0) at (29, 59); all rings share that top-left corner, the
     ellipses are centred on the sun. A ring is drawn **per planet** (gas giants and normal planets), so empty orbits
     show no ring (verified: a star with planets in orbits 0, 2, 3 shows exactly those three rings).
     **Pierced:** the planet's sprite frame (every pixel that is not 0) is grown by two pixels along rows and
     columns (all pixels with |dx| + |dy| <= 2, a diamond; two passes of a 4-neighbour outline) and cut out of the
     ring before the ring is drawn. The cut takes **the frame the picture was drawn in last**: the one of the pass before, or the present
     one when another planet of the box has already shown the same picture in this pass (*verified* 2026-12-20, #235: planet frames 8, 11, 12 and 13 of one
     planet, whose outlines differ by one pixel at the top, and a star with two planets of the same kind). On the leaders screen the cut always has the present frame (*verified*, five pictures; cause not known), and so it has in the
     choice of a target for a battle (one recording decides it, a second one fits both rules; *hypothesis* for other stars). Verified: the whole box of two captures is pixel-equal with this rule (a square
     grow of radius 2 left 16 wrong pixels at the corners).
   - **Planet picture:** `BUFFER0` 92 + 5 * type + size (type = climate 0..9, the colony's own effective type
     when the planet is an own colony; size 0..4), frames 39/40 (a rotation); gas giant 142; asteroid field: picture
     91 (288x154, frame = orbit number) at (29, 59) and no ring (static). The frame shown is
     `frame_counter % frame_count`, where the popup frame counter is a global counter that the popup's draw increments (mod
     32000) on every pass, so the rotation phase of a still capture is arbitrary (static + verified by fitting the
     frame of three planets).
   - **Light and colours:** the sprite's pixel values below 22 index the sprite's own 22-colour palette part, values
     of 22 and above are ordinary screen colours (32..143 in the samples). The 22-colour parts of all planets of the
     system are collected, reduced to 64 colours by a quantiser (a median-cut quantiser, not reproduced) and
     written to screen colours **192..255** (the quantiser is reproduced exactly, see "Palette quantiser"); the sprite is drawn through that mapping. A shading mask picture
     (`BUFFER0` 143 + min(size, 4), 31 raw 31x31 frames, frame = the light direction `f`, clamped to 30) darkens it:
     mask value m (1..10) draws the colour that is **nearest** (squared distance over the 6-bit components, first
     index wins) to the planet colour scaled by `(100 - p[m-1]) / 100` with `p` = 0, 4, 9, 15, 22, 30, 39, 48, 56, 64
     (run-time table `shading_percent_table`; the static EXE holds 10, 20 .. 100, which the game overwrites), searching
     the original's colour search (see "Palette quantiser"); m = 0 leaves the colour. Verified: 376 of 376 shaded pixels of
     one planet exact with the live palette.
4. **Markers** (own colony / outpost of any empire, `BUFFER0` 35 + colour and 43 + colour, 8x7, colour = the
   owner's empire colour 0..7): top-left `(172 + dx - dim/2 - 8 + 2, 135 + dy - dim/2)` for a colony (colony byte +6
   is 0) and `... - 8` for an outpost (colony byte +6 non-zero; static). Verified for the own colony (exact).
5. **Title** (verified pixel for pixel): font 4, horizontal spacing 2, colour slots (60, 65, 64, 65, 65, 65, 65, 65),
   shadow = one pass at (+1,+1) before the text, colour 61 for glyph pixels of slots 1..7 and colour 60 (the text's own slot 0 colour) for glyph pixels of slot 0. The text is H string 362 with the star name, centred:
   `left = 173 - width / 2` (integer, width = sum of advance + spacing), `top = (20 - (font height + 1)) / 2 + 17`
   (font height 15 gives 2 + 17 = 19). Strings wider than 265 pixels use font 3 and are fitted to 305 pixels: spacing 2, then 1, then the next
   smaller font (verified for spacing 1 on the planet choice, #255).
6. **Description paragraph** (unexplored star, verified pixel for pixel on one capture, star class 4): font 3,
   spacing 2, colour slots as the title's, left at `bx + 25`, line pitch 15, maximum width 296, first line top
   `by + 49 + (182 - lines * 15 - 1) / 2` (the row more is seen with an even number of lines only: *verified* 2026-12-20 with four lines, #235). Lines break at spaces (the paragraph printer, `lbx-text.md`); every line but
   the last is **justified** to 296 pixels: the surplus (296 minus the natural width, spacing of the last glyph
   included) is shared equally by the gaps and the remainder goes to the first gaps one pixel each; the last line is
   left aligned.

## Verification (2026-12-15)

Headless DOSBox Staging 0.83.1 (ids 11/12), English 1.31 install, sample save at stardate 3500.1. The remake's
`ui::draw_star_system_popup` (data-gated test `tests/ui/star_system_popup_data_test.cpp`, cases in a local file)
against two raw captures: the explored star (own colony in orbit 0, planets in orbits 2 and 3): all 87,081 compared
pixels of the 347x273 box equal (the fleet icon strip was ignored then); the unexplored star: all
93,451 pixels equal. The test tries every value of the frame counter (0..1599, one planet rotation phase each) and
keeps the best, because the counter's value at the time of a capture is arbitrary (here 104: 24 of 40 frames for
two planets, 26 of 39 for the third).

The star special line (a wormhole star's right-aligned line at the bottom right) is drawn since #235, see `leaders-screen.md` "System display"; its place in the popup is *verified* 2026-12-24 (last column box + 328, rows
box + 219 to 225: the formula there).

## Hover and details (issue #104, 2026-12-15, headless DOSBox 0.83.1, English 1.31, sample save)

*Verified* = pixel-equal with raw captures by the remake's data test (cases `hover=` / `only=`, three planets).

- **Which planet is hovered:** each planet icon is a mouse field; the id of the field under the pointer (a global "scanned icon"
  value) selects the planet; the popup draw routine then draws, after the markers, the brackets and the
  info box of that planet (static; the draw order is verified), and the title last. **The field** (*verified* 2026-12-23
  with two recorded turns, #235; read at 0xA1C74): as wide as the picture plus one pixel, but not at its place: top-left
  `(174 + dx - dim/2, 137 + dy - dim/2)`, two pixels right and down, in every box; on the leaders screen one pixel left and up of the
  picture (*static*). **An asteroid belt** has no field: when no other field is under the pointer, the nearest of seven ellipses
  around `(171, 134)` counts (0xEBFCB: the five orbits and two guard lines with the radii 22.5 x 11.8 and 165.0 x 87.3), so a belt
  answers along its whole orbit. The remake's `ui::popup_orbit_at` gives the same orbit for all but some 200 of 66,531 points (they lie on
  the border between two orbits: the original looks its angles up in a coarse table). **On the leaders screen**
  (*verified* 2026-12-24, the scanned orbit 0x1CDB40 read on a grid of places) the ellipses lie round (477, 151), the middle of the star box at its place there,
  while the sun is drawn at (467, 107): a belt answers 10 pixels right of and 44 below its picture. Classic keeps that (`kLeadersBeltShift`), the Remake looks round the sun.
- **The first box after the program starts** can name a belt that is not under the pointer (#1034, *verified* 2026-12-25, memory and pictures): the scanned number (0x1919C0) is
  cleared when the box opens, then looked for once **before the new box is drawn**, so round the corner of the box drawn last (0x1919E6, 0x1919E8), which is 0, 0 at the
  start of the program. Star at (215, 173), box at (180, 148): number 2 with the corner 0, 0, none with the corner of the box itself; the corner put back to 0, 0 in memory
  brings the text back. It is looked for again when the mouse moves. So a later box can do it as well, when the box before stood at another corner; not seen with 36 stars
  one after the other. Classic does the same (`popup_belt_by_corner`), the Remake does not. *Open:* 0x1CDB40, the number of the leaders screen above, holds a constant here.
- **Brackets (verified):** `BUFFER0` 75 (35 x 35, picture values 78, 80, 81 only) with its top-left at
  `(172 + dx - 17, 135 + dy - 17)` relative to the box (centred on the planet). The three values are recoloured: for a planet
  without colony screen colours 11, 13, 14 (the grey ramp 6.. plus value - 73; verified twice for one planet, a second
  planet showed every shade 2 lower: the ramp pulses, see "Hover texts and the pulse"); for a colony see "Details, part 3".
- **Info box (verified):** top-left at box + (15, 49); text at box + (19, 54), font 2, horizontal spacing 1, line pitch 13,
  colour slot 1 = colour 67, slot 0 = colour 60. Width = widest line + 10, height = 12 + 13 x (lines - 1) + 7 (four lines 58,
  five lines with the special-building line 76). Background: every pixel below the box is replaced by the colour nearest to
  50 % of it (the same colour search as the planet shading, whose order by red decides between equally near colours: *verified*, #263). Frame, outer: top and right colour 66, bottom and left
  colour 63; inner: left and bottom 64, top and right 65 (colour numbers of the 59..69 blue ramp).
- **Lines** (the text routine measures first, then prints; strings are the player's own data, E = string archive of the
  data's language, H = help-string archive, numbers only): (1) planet name = star name + roman rank among the system's
  planets (orbit order; always the numeral, also for a capital: the word that other screens write instead of "I" does not stand here, *verified* 2026-12-24), then for a colony
  `" (" + owner's race name` and `")"` or H 353 for an outpost; (2) size and climate `"size, climate"` (E 683/480/371/360/323
  for tiny..huge; E 539, 719..723 etc. for climates, see code); (3) no colony: H 354 `"%d max pop"` with the viewer's maximum
  population; colony: H 385 `"%d / %d pop"` (colony byte +10, maximum); (4) richness E (684, 423, 685, 450, 686), followed by a
  comma and the gravity word (E 687..689) unless the gravity is normal (*verified* 2026-12-19, #255); (5) planet special byte +0xF other than 0 and 11: E 697
  + value; special buildings of the colony (building ids 41, 40, 8, 26, 27, 42, 47 in this order, one line each, +5 px gap before
  the first) print the building's name (see "Details, part 3"; the planet special then comes after them). Gas giants (H 351) and
  asteroid fields (H 352) show one line only (*verified* 2026-12-24).
- **Maximum population:** the planet-maximum routine for the viewer, with traits and technologies
  (`save::fill_viewer_populations`, #250). On a settled planet it is the largest limit of the races living there, with the technology and the building of the
  colony's **owner** (0xE0B4F), so the number of a foreign colony can tell of them. The original does the same, so it is no fault of ours (#1388).
- **CLOSE button (verified, #250):** the hover state does not change the picture. While the left button is held on it,
  `BUFFER0` 82 frame 1 (67 x 23) is drawn at box + (263, 236); it goes back while the pointer is off the button and lights
  again when it returns. The box closes when the button is released on it; releasing outside keeps the box open.
- Fleet strip, gate icons, special-building line, bracket colours and the quantiser: see "Details, part 3".

## Details, part 3 (issue #104, 2026-12-15, headless DOSBox 0.83.1, English 1.31)

Method: edited saves (ships of several owners at the home star, gate bytes, building flags, empire colours, "sees
everything" byte) loaded in the original, popups opened and hovered by pointer moves, raw captures compared with the
remake's `draw_star_system_popup` (data test, cases `ignore` / `hover` / `only`); static reading of the draw routines
(Ghidra). *Verified* = pixel-equal.

- **Fleet strip (verified):** the original's icon list (the galaxy map's fleet icon records) is walked in list order;
  every record whose head ship has star field = this star and mode below 3 (i.e. the fleets in orbit: icon slots 0, 2, 3;
  ordered fleets, whose star field is 1000 + target, and travelling ones are not) fills the strip slot of its owner
  (owner 0..14, monsters included), a later fleet of the same owner overwrites the slot. The icon is `BUFFER0` entry
  273 + picture number (the empire's colour 0..7, 8, monsters 9..14; the same numbers as the map icons), frame 0, at
  `x = box + 18 + advance`, `y = box + (25 - height) / 2 + 236`, where the advance grows by `width + 3` for **every**
  record taken (also one that a later fleet of the same owner overwrites) and the icons are drawn in owner order.
  Only fleets the viewer sees are in the list (the galaxy map's visibility rules).
  **The list order:** when at least one fleet is travelling (slot 5), the original sorts the records by slot number,
  highest first, with a C `qsort` (comparator on the slot field): in-transit icons, then slot 3, 2, 1, 0; verified with a
  14-record list (ties stayed in fleet order; the sort is that of the map's icons, which moves ties from 16 records on: [`galaxy-map.md`](galaxy-map.md) "Icon order"). Without a travelling fleet the list is the fleet order. (The galaxy map's draw order, "first entry on top",
  follows the same list: the remake's map keeps the unsorted fleet order, see #113.)
- **Gate icons (verified):** star byte +0x3F non-zero: `BUFFER0` 33 at box + (221, 243); star byte +0x40 non-zero:
  `BUFFER0` 21 at box + (209, 244), or (221, 244) when the first gate is absent. Drawn after the strip. Hover texts of the
  gate icons and fleet icons (a framed box in the top left of the box listing the owner's fleet label and ship counts by
  class for the strip, a gate label with the owners' names for gates; text in the empire's colour) were captured but not
  reproduced; the hovered icon is also drawn highlighted.
- **Special building lines (verified):** for a planet with a colony (any owner, outposts included) the box lists, after the
  richness line, one line per building the colony has among the ids 41, 40, 8, 26, 27, 42, 47, in this order, with
  5 extra pixels above the first; then the planet's special (if any, 4 extra pixels when no building line precedes it,
  static). Shown only if the viewer has a colony at the star, or a visible fleet of its own there, or the "sees
  everything" byte. "Has a colony" is the viewer's bit in star byte +0x38 (*verified* 2026-12-19 with a save where only this bit differs); in the saves of the game it always agrees with the colonies. The names are the building table's name pointers, which the game fills from the name list
  `TECHNAME.LBX` (the entry of the data's language): the name of building id k is list item 295 + k (index 295 is the
  "no building" item; the runtime name pointers of all 49 ids form one contiguous block that starts at item 295; items 295 and 343 are the first and last in English and German).
- **Bracket colours (verified, one capture per colour):** no brackets for asteroid fields. For a colony the owner's colour
  decides: colour 0 draws the picture values as they are (78, 80, 81; this ramp pulses with the 7-frame bracket picture, see "Hover texts and the pulse"), colours 1..7 map the values (78, 80, 81) to screen colours 102/104/105, 114/116/117,
  37/39/40, 67/69/70, 151/152/154, 47/48/50, 90/92/93. A planet without colony: the grey ramp (11, 13, 14).
- **Palette quantiser (verified: three systems with 66 collected colours pixel-equal):** every present planet (orbit
  order) adds all colours of its picture's palette part, duplicates kept. With more than 64, a median cut runs on the 6-bit
  values: start with one cube of all colours; repeat until 64 cubes: take the cube with more than one colour that has the
  widest range on any axis (first cube wins ties); axis = the longest range (red wins ties with green and blue, green with
  blue); stable sort of its colours ascending along the axis; weight of each colour = the larger gap to its neighbours
  along the axis (the end colours: the one gap), at least 1; walk from the first colour, subtracting weights from half the
  total (less the first weight), until it is not positive; the colours up to there stay, the rest form the new cube; both
  cubes shrink to their bounding boxes. Result colour = the middle of the bounding box per channel (integer). Fewer than
  64 colours are used as they are. The remap of a picture colour and the shading use the original's colour search:
  palette entries ordered by red (equal reds by index), colour 0 skipped, candidates inside a window of the red, green and
  blue values (first +-10, widening by 10 per round, up to 25 rounds), nearest by squared distance below 13000, first of
  equals; this equals the earlier "nearest of 32..255" in the verified cases and fixes the rest. The red window is not
  tested per entry (*static* 2026-12-17, #205): only the entries 0..254 are sorted (255 is never a candidate), each red value
  1..63 has a start pointer = its first entry or, when no entry has that red, the start pointer of the red below; the
  candidates are the run from the start of the window's low red to the start of its high red (red 64 = the end). So the run
  can begin below the window and end before the last red inside it (with the planets list's palette 9 of 2486 picture
  colours of the boxes and planets get another colour than a plain window test would give). `ui::ColourFinder` does this.
  **An asteroid field counts too (verified 2026-12-19, #263):** it adds the 22 colours of the planet picture its climate and size
  bytes would give (`92 + 5 * climate + size`), although that picture is never drawn. Without them a few dark colours of the other planets
  and of a box over the star box differ (152 pixels in one system).

**Speed (*verified* 2026-12-19, #276, 1.31 English, counted against the BIOS timer for 12 seconds each):** one pass per timer tick, 18.2 a second, with the pointer still or on a planet, also for the system display of the leaders screen; the planet frame counter goes up by one in each, so a planet with 40 frames turns once in 2.2 seconds. The lights of a warning box take one step in two ticks (9.1 a second, measured on the map's box). The remake takes both from `ui::PassClock`, never from the number of drawn pictures.

## Hover texts and the pulse (issue #138, 2026-12-15, headless DOSBox 0.83.1, English 1.31, edited saves)

*Verified* = pixel-equal with raw captures by the data test (cases `ship=` / `gate=`, 10 captures).

- **Bracket pulse (verified):** the bracket picture (`BUFFER0` 75) has 7 stored frames, a ramp that gets darker and lighter
  (frame 0 and 6 are the brightest, values 78/80/81; frame 3 the darkest). The picture routine advances the picture's frame
  counter after every draw (wrapping to the loop frame 0 at the frame count), and the counter survives between draws, so
  the brackets pulse once per redraw while a planet is hovered. Values 73..81 are recoloured as before: colour 0 keeps them,
  colour k uses colour base + value - 73 with the base table {73, 98, 110, 32, 62, 148, 45, 85} (the earlier "ramps for the
  other colours" were single captures at arbitrary frames); a planet without colony uses 6 + value - 73. (14 snapshots of one
  hovered planet showed five frames and a 7-frame ramp; the colour bases agree with the fleet text colours.) The residual
  bracket pixels of earlier cases are **explained (verified 2026-12-17, 1.31 EN, headless, #138):** they came from the game's own mouse pointer
  (drawn into the capture) covering a bracket corner and from the arbitrary frame phase of the capture. With the pointer parked at the lower
  right edge of the hovered colour-0 planet's field (only that corner covered and ignored) two captures of the same hover are pixel-equal in the
  rectangle round the planet and its four brackets (0 differing pixels each, planet frame counter 24 / 16): the remake's brackets at pulse
  frame 0 and at frame 2 respectively, so the colour-0 pulse is exactly the 7-frame picture (frames 0 and 6 brightest) and the earlier
  "two steps lower" colour-0 captures were just other frames. The data test takes the keyword `phases` to search the bracket frame with `only`.
- **Mouse fields:** a strip icon's field is its picture rectangle (both edges inclusive). The gate fields: starting from
  x = 239 (relative to the box) the field of the first gate (byte +0x3F) spans x-12 .. x+3 and y 249 .. 264, then x drops by
  12 for the next one (byte +0x40, the same place when the first is absent). Fields of the first gate win where they overlap;
  they win over planets. (Measured by sweeping the pointer over both; edges within +-1 pixel.)
- **Hovered fleet icon:** the strip icons have 8 frames; a non-hovered icon is reset to frame 0 before every draw, the hovered
  one is not and so plays its frames (frame 1 first, then one more per redraw). Two captures of the same hover differ in the
  icon (verified), the frame order is read from the code.
- **Fleet tooltip (verified):** darkened box (same darkening and frame as the planet info box) at box + (15, 49), width =
  widest text + 10, height = rows x (font height + 1) + 5 (rows = title + lines); font 2, spacing 1; text colour slot 0 = the
  empire colour's base, slots 1..7 = base + 5 (the base table above). Title at (18, 54): the H string 355 with the owner's race
  name; then one line per kind at x + 3, line pitch font height + 1, each only when its count is above 0: the six hull classes
  (singular name = TECHNAME item 542 + class, plural item 551 + class; `"%2d %s"`), colony ships (H 356 / 357), outpost ships
  (358 / 359, ship kind 4), transports (360 / 361, kind 2). Counts: every ship of the owner at the head ship's position in modes
  0..2; kind 0 counts by hull class (classes above 5 as 5), kinds 1, 2, 4 as named, kind 3 not at all. The plural colony ship
  line passes no count to the original's formatter and prints a stack leftover number: the first four bytes of the previous line (the last class line, else the title) as a little-endian 32-bit integer (verified exactly, #167, [`original-bugs.md`](original-bugs.md) section 3; Classic with the fix option off reproduces it, otherwise the remake prints the count).
- **Monster fleets (owner 8 and up, verified):** one line, the head ship's name (16 bytes), colour slot 0 = 110, slots 1..7 = 115;
  box height = font height + 5.
- **Gate tooltip (verified):** text colour from the viewer's empire colour (slot 0 base, slots 1..7 base + 6), font 1, spacing 1.
  The text is a label (H 379 for the +0x3F gate, H 380 for the +0x40 gate; both end in " (") followed by the names of the empires
  whose bit is set in the star byte, joined by ", ", the last two characters cut and ")" appended: for the +0x3F gate the race names,
  for the +0x40 gate the leader names. It is wrapped as a paragraph at the width of the label + 2, line pitch = font height + line
  gap (11 px), box at (15, 49), width = widest line + 13, height = lines x pitch + 5, text at box + (5, 3).
- Own names for the routines: see `labels.csv` (`fleet_tooltip_print`, `gate_tooltip_print`, `system_ship_icons_draw`, ...).

## Interaction (static + observed)

- **The clicked planet is the framed one** (*verified* 2026-12-28, 1.31 English, headless, two planets whose fields overlap, four owners): the planet in front has the first field of
  the table, for the pointer and for the click (0x113FB9, 0x11CEF5). Does it belong to somebody else or to nobody, nothing opens, whatever lies behind it. A belt has no field of its own, but a click
  on open space of the picture counts for the belt whose orbit the pointer names (0x899AB): the notice of an own outpost there came at three places far from the picture.
- A click on a planet icon of an own colony opens the colony screen, RETURN there comes back to the box; on an own **outpost** a notice opens over the box, H 0xD9 with
  the planet's name (*verified* 2026-12-27, #1648); the CLOSE button and Escape close the box.
  Space and a click on empty space of the map do nothing (verified, #117); a right click on a planet opens its facts (below), elsewhere inside nothing. **The map stays usable (verified 2026-12-19, #242):** other stars, fleets,
  the bottom bar, the pictures of the right panel and the zoom answer while the box is open, see `galaxy-map.md` "With a box open" (the earlier note that the box is modal was wrong).
  A click on a ship icon in the strip at the bottom opens the fleet panel of that empire's ships at the star (verified with an own fleet). Clicks on
  planets of other empires, their outposts and uncolonised planets do nothing visible (*verified* 2026-12-24: a foreign capital, a free planet, a gas giant and a belt clicked; the click handler only treats
  planets whose colony is the viewer's).
- **The box can be dragged by its title** (*verified* 2026-12-24, places read from memory; 0x91349), and so can the fleet panel. While the button is held the box follows the pointer. With the **left** button it stays
  whole inside the map window: x 22 to 527 - width, y 22 to 421 - height. With the **right** button the star box may go down until only its title is left: y up to 421 - 43; it
  stays there, cut off by the window, so the map below is free. The fleet panel stays whole with both buttons (*verified*). The next star's box, and the same one after
  another screen, open at the usual place again; the panel stays where it was put (*verified*). A press counts on the title: the rectangle from the box's corner to
  + (347, 47), + (198, 35) for the small panel (*verified*, field table). While a box is held the map's background stands still (0x84DB2): no glowing name, every fleet icon at its first picture, only the frame's picture of the TURN button (*verified* with two pictures). Letting the box go over a button clicks nothing (*verified* 2026-12-25 over TURN and COLONIES), unlike every other press that ends on a button. Classic does all this (`ui::BoxDrag`, #986);
  the Remake's boxes stay where they open.
- **Stars under a fleet or monster icon (verified by the independent test, #117):** a click on a star whose icon covers the
  star centre does not open the popup; the icon wins. The remake's galaxy map has `GalaxyMapScreen::set_icon_hit`; the map's
  fleet icons (#108) must install their rectangles there.
- **Language (#116):** the popup texts come from the string archives of the data's language (the E-string archive of that
  language marks it: ESTRGERM, ESTRFREN, ESTRSPAN, ESTRITAL; none = English), see `Assets::h_strings` / `e_strings`.

## Facts of a planet (right click, #250)

*Verified* with 9 planets: all numbers equal; the boxes equal in every pixel but the see-through corners. The two over the system with
an asteroid field once differed in the dark rows of the fill; since the asteroid field's colours count (above, #263) they are equal too.

A right click on a planet (not on a gas giant or an asteroid field) opens the title box over the map
([`colonies-list.md`](colonies-list.md) "Boxes of the list"): title H 0x178 with the planet's name as the lists write it, then six rows:
H 0x170 the viewer's maximum population, H 0x171 food per farmer (half units cut off), H 0x172 industry per worker, H 0x173
research per scientist, upkeep (H 0x174 and "--" for none, 0x18A above 0, 0x189 below) and worker output (H 0x176 and "--",
0x18B above 0, 0x18C below). Labels start at box + 45, numbers end at + 314, "--" at + 317, percentages at + 327; without
any percentage the second column sits 10 pixels further left.

The numbers (`sim::planet_prospects`) are those of an average colonist without buildings:

- industry 1, 2, 3, 5, 8 by richness plus the race's pick, at least 1, plus 1 with one technology; research 3 (8 on a planet
  with special 11, 5 with special 10) plus pick, plus 1 with one technology; food = the climate's value plus pick, 0 on a
  planet that grows nothing unless a technology allows farming there. A water race counts climates 4 and 6 as 8, and 5 and 8 as 9.
- upkeep: the climate's surcharge (25 or 50 percent), none for a tolerant race.
- **worker output uses a simpler rule than the game itself:** on a planet of gravity 0 25 percent less, of gravity 2 50 less; a
  race used to gravity 0 loses nothing there but 25 on gravity 1, a race used to gravity 2 nothing there and 25 on gravity 0. For the last one that is what the economy takes, too; it is the
  **planets list** that writes 50 there (*verified* 2026-12-24, #653, [`original-bugs.md`](original-bugs.md) V175).

## Guard panel (#250)

A visited black hole never shows planets. With star special 9 (a guard) the box shows a panel instead of the description
(*verified* with an edited save: special and visited byte set): `MAINPUPS.LBX` 0 at box + (5, 47), its inside filled with
colour 0, the title (E 706) centred at panel + (222, 10) in font 1, the description centred in a column of 205 pixels at
+ (120, 23), lines 11 apart. The guard's picture is entry 16 + star number mod 5 at + (4, 4); these entries are empty 1 x 1
pictures in the player's data, so the left part stays black. Without a guard the description of the star class is shown.

## Code labels (own names, `labels.csv`)

system_popup_open 0x83669, system_display_popup_draw 0xa31da, system_display_planets_draw 0xa30fd,
planet_with_pierced_ring_draw 0xa2d7c, sun_draw 0xa3025, system_display_border_draw 0xa30c5, colony_marker_draw 0xa2c11,
outpost_marker_draw 0xa2d2d, system_display_title_print 0xa4c41, empty_system_text_print 0xa573b,
system_display_load 0xa404e, orbit_display_xy 0xebeeb, popup_position 0x8574e, remap_gray_palettes_calc 0xa5050,
planet_remap_draw 0xa512e / 0xa53dc, reduced_palette_group_add 0x13aae9, reduced_palette_compress 0x13ac01,
palette_reduce 0x139af3 (data: system_display_table 0x18b184, planet_dim_table 0x191ec2, shading_percent_table 0x17a3e0, orbit_radii_table
0xeb4c1, sine_table 0x138405, popup_frame_counter 0x19187a).
