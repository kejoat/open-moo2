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

  Verified: star at (244,104) gave (180,148); star at (461,130) gave (22,148). The other rows are static.
- **Explored or not** (the system-visibility check, static; hypothesis that it is the explored bit of the viewer): an
  explored star shows the system view below; an unexplored one the *description variant*: the same frame, title =
  H string 363 (verified), and below the title a paragraph with H string `15 + star class` (class 4 = the red star
  of the capture; verified for that class). If the viewer has met an empire that owns a colony there, the title is
  the format string 362 with the star name (static).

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
     truncating; `stardate10` = stardate x 10, 35001 at 3500.1, star = star number). Radii in tenths of a pixel per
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
     ring before the ring is drawn. Verified: the whole box of two captures is pixel-equal with this rule (a square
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
     written to screen colours **192..255**; the sprite is drawn through that mapping. A shading mask picture
     (`BUFFER0` 143 + min(size, 4), 31 raw 31x31 frames, frame = the light direction `f`, clamped to 30) darkens it:
     mask value m (1..10) draws the colour that is **nearest** (squared distance over the 6-bit components, first
     index wins) to the planet colour scaled by `(100 - p[m-1]) / 100` with `p` = 0, 4, 9, 15, 22, 30, 39, 48, 56, 64
     (run-time table `shading_percent_table`; the static EXE holds 10, 20 .. 100, which the game overwrites), searching
     colours **32..255** of the current palette; m = 0 leaves the colour. Verified: 376 of 376 shaded pixels of
     one planet exact with the live palette.
4. **Markers** (own colony / outpost of any empire, `BUFFER0` 35 + colour and 43 + colour, 8x7, colour = the
   owner's empire colour 0..7): top-left `(172 + dx - dim/2 - 8 + 2, 135 + dy - dim/2)` for a colony (colony byte +6
   is 0) and `... - 8` for an outpost (colony byte +6 non-zero; static). Verified for the own colony (exact).
5. **Title** (verified pixel for pixel): font 4, horizontal spacing 2, colour slots (60, 65, 64, 65, 65, 65, 65, 65),
   shadow = one pass at (+1,+1) before the text, colour 61 for glyph pixels of slots 1..7 and colour 60 (the text's own slot 0 colour) for glyph pixels of slot 0. The text is H string 362 with the star name, centred:
   `left = 173 - width / 2` (integer, width = sum of advance + spacing), `top = (20 - (font height + 1)) / 2 + 17`
   (font height 15 gives 2 + 17 = 19). Strings wider than 265 pixels use font 3 and are fitted to 305 pixels (static).
6. **Description paragraph** (unexplored star, verified pixel for pixel on one capture, star class 4): font 3,
   spacing 2, colour slots as the title's, left at `bx + 25`, line pitch 15, maximum width 296, first line top
   `by + 49 + (182 - lines * 15) / 2`. Lines break at spaces (the paragraph printer, `lbx-text.md`); every line but
   the last is **justified** to 296 pixels: the surplus (296 minus the natural width, spacing of the last glyph
   included) is shared equally by the gaps and the remainder goes to the first gaps one pixel each; the last line is
   left aligned.

## Verification (2026-12-15)

Headless DOSBox Staging 0.83.1 (ids 11/12), English 1.31 install, sample save at stardate 3500.1. The remake's
`ui::draw_star_system_popup` (data-gated test `tests/ui/star_system_popup_data_test.cpp`, cases in a local file)
against two raw captures: the explored star (own colony in orbit 0, planets in orbits 2 and 3): all 87,081 compared
pixels of the 347x273 box equal (the fleet icon strip of the bottom bar is ignored); the unexplored star: all
93,451 pixels equal. The test tries every value of the frame counter (0..1599, one planet rotation phase each) and
keeps the best, because the counter's value at the time of a capture is arbitrary (here 104: 24 of 40 frames for
two planets, 26 of 39 for the third).

Not examined / not reproduced: the planet **hover** state (red corner brackets around the planet, a darkened text
box at the top left with name, size, population, richness and special lines; seen in a capture, drawn by the
planet-info routine), the fleet icons in the bottom bar (and their texts), gate icons, the star special line, the
monster variant, the CLOSE button's pressed state, the exact order of the 64-colour quantiser.

## Interaction (static + observed)

- A click on a planet icon of an own colony opens the colony screen; the CLOSE button (and Escape/right click, static)
  closes the box. What a click on other planets does is not verified (static: only own colonised planets open the
  screen, others select the planet).

## Code labels (own names, `labels.csv`)

system_popup_open 0x83669, system_display_popup_draw 0xa31da, system_display_planets_draw 0xa30fd,
planet_with_pierced_ring_draw 0xa2d7c, sun_draw 0xa3025, system_display_border_draw 0xa30c5, colony_marker_draw 0xa2c11,
outpost_marker_draw 0xa2d2d, system_display_title_print 0xa4c41, empty_system_text_print 0xa573b,
system_display_load 0xa404e, orbit_display_xy 0xebeeb, popup_position 0x8574e, remap_gray_palettes_calc 0xa5050,
planet_remap_draw 0xa512e / 0xa53dc, reduced_palette_group_add 0x13aae9, reduced_palette_compress 0x13ac01,
palette_reduce 0x139af3 (data: system_display_table 0x18b184, planet_dim_table 0x191ec2, shading_percent_table 0x17a3e0, orbit_radii_table
0xeb4c1, sine_table 0x138405, popup_frame_counter 0x19187a).
