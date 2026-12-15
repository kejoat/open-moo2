# The galaxy map (main screen): layers, coordinates, sprites

Status 2026-12-13 (issue #61). How the 1.31 original draws the static parts of its galaxy map, in own words with own
names (`labels.csv`). Sources: static reading of the 1.31 EXE in Ghidra (a private copy of the shared project) and
live memory reads; **verified** = reproduced pixel for pixel against raw DOSBox captures (headless DOSBox Staging
0.83.1, English 1.31 install, test config) by the remake's C++ code (`src/ui/galaxy_map.cpp`, data-gated test
`tests/ui/galaxy_map_data_test.cpp`). Pictures: [`formats/lbx-images.md`](formats/lbx-images.md); save fields:
[`formats/save.md`](formats/save.md) ("Galaxy block after the ship table"). No game data here.

## Screen layout and coordinates (verified)

- The map window is the screen rectangle **(22, 22) to (527, 421)**, inclusive (506 x 400 pixels). Everything of the
  map is drawn with this clip rectangle; the frame picture around it is drawn with the whole screen as clip.
- Galaxy coordinates (the star table's x/y, 30 units per parsec) become screen pixels per axis as
  `screen = (g - view) * 10 / scale + 21`: the difference is a 16-bit value, the division truncates toward zero
  (signed), and 21 is the screen position of the view's top-left corner. `scale` is 10, 15, 20 or 30 (tenths of a
  galaxy unit per pixel); `view` is the galaxy point at the window's corner.
- The galaxy's extent and its largest scale depend on the star count (set at a new game, stored in the save):

| Stars | Extent (galaxy units) | Whole-galaxy scale | Zoom cap |
|---|---|---|---|
| up to 20 | 506 x 400 | 10 | 0 |
| up to 36 | 759 x 600 | 15 | 1 |
| up to 54 | 1012 x 800 | 20 | 2 |
| up to 72 | 1518 x 1200 | 30 | 3 |

  At the whole-galaxy scale the extent fills the map window exactly (759 * 10 / 15 = 506).
- **After loading a save the map shows the whole galaxy**: scale = the whole-galaxy scale, view (0, 0), starfield
  offsets 0. The view fields the save also holds are not used (verified: a save made while zoomed in, scale 10 and
  view 264,199, reloads as scale 15, view 0,0, and its screen equals the screen of the unzoomed save).
- **Sprite step** (size of star sprites and nebula pictures, 0 = largest .. 3): the step of the current scale (10 -> 0,
  15 -> 1, 20 -> 2, else 3), but at most the zoom cap. So a small galaxy always uses the largest sprites; zooming in
  on a larger galaxy makes the sprites larger.

## Layers in drawing order (verified unless marked)

The map is redrawn every main-loop pass; the static background (steps 1-5) is drawn once after a change and the rest
on top of it every pass.

1. **Base palette** `FONTS.LBX` palette 0 (entry 1).
2. **Starfield**: `STARBG.LBX` 0, 1 and 2, three 640x480 layers drawn in this order, each **four times** at its
   offset (ox, oy), (ox - 640, oy), (ox - 640, oy - 480), (ox, oy - 480) so it tiles when shifted; clip = map window.
   The offsets are 0 after a load. A view change moves them by one, two and four units of the change for layers 0,
   1 and 2, wrapped to 0..639 / 0..479 (a parallax effect; static reading, the direction rule is not clear yet and
   not reproduced). Observed after one zoom-in: all three offsets (22, 22); the remake reproduces that capture
   with these offsets.
3. **Frame**: `BUFFER0.LBX` 0 at (0, 0) (640x480 with a transparent hole over the map window); its palette part
   sets colours 0..191; clip = whole screen.
4. Wormhole lines and the lines of relocated fleets (not reproduced yet).
5. **Nebulae**: `STARBG.LBX` 6 + 4 * kind + step (12 kinds x 4 sizes, entries 6..53) with the **top-left corner** at
   the nebula's converted coordinates; clip = map window. Then the **star names** (section "Star names", verified)
   and the panel readouts (texts, not reproduced yet).
6. **Black holes** (stars of spectral class 6): `BUFFER0.LBX` 184 + step, centred on the star (see below); clip = map
   window; animated: 16 frames, a counter advances every pass and the frame is counter / 2 (static; two black
   holes of one capture showed frames 2 and 3, so the holes are not in step; the remake draws frame 0 for now).
   They are drawn whatever the position (the clip cuts them).
7. Gate icons, fleets, the movement line of the selected fleet, the highlighted star name (not reproduced yet).
8. **Stars** (classes 0..5) in star-table order: `BUFFER0.LBX` 148 + 6 * class + size + step (six sprites per class,
   sizes 33, 29, 25, 23, 21 and 17 pixels square; star size 0 = large .. 2 = small), frame 0, centred; only stars
   whose centre lies strictly inside the window border (21 < x < 527 and 21 < y < 421); clip = map window.
   Occasionally a star "twinkles": it plays its 5 frames, each for two passes, then returns to frame 0. The star to
   twinkle is picked with a random source of the drawing code, **not** the game's generator (static; the RNG state
   stays unchanged while the map is shown, which the turn harness relies on).

## Star names (verified 2026-12-15, issue #74)

Drawn once per background redraw, after the nebulae and before black holes and stars (so sprites cover names), for
every star that is not a black hole, **whatever its position** (the clip rectangle = the map window cuts them per
pixel: a zoomed-in view shows "ak" of a name whose star is left of the window).

- **Which stars:** the name is shown when (a) the star has a **derived owner** (below) that is one of the empires 0..7,
  in the colour of that owner's empire colour (player race block +0x11, 0..7); or (b) the viewer has explored the star
  (bit n of star +0x33 for empire n): plain colour; otherwise nothing. Checked with save variants (colony of an unmet
  empire, explored and unexplored stars, an unset owner byte; all as expected). Not reproduced: the highlighted
  (mouse-over) variant, which brightens the colours and can show an extra line when several empires share a system,
  and the viewer-is-omniscient case (viewer player +0xE75 or +0x8BA non-zero: every star is named, the names of stars
  the viewer has not explored in a different form; only static, hypothesis). An upper-case form is made for stars where
  every colony belongs to another empire than empire 0 (static reading of the preparation routine, hypothesis).
- **Derived owner** (verified 2026-12-15, issue #91): the original does **not** use the owner byte stored in the save
  (star +0x14, often 255 for colonised stars in edited saves); before drawing it recomputes the byte for every star
  (a routine with several callers; run at the load in the observed case): it counts the colonies per empire (planet of each of the five
  orbit slots -> colony -> owner byte) but only for the viewer itself and for empires the viewer has met (player +0x584 +
  n non-zero); the viewer owns the star when it has a colony there, otherwise the empire with the most colonies (the
  lower number on a tie), otherwise none (255). Seen in the running original: a save whose colonised stars all had owner
  byte 255 had every byte set to the colony owner after the load. Names of such stars equal the capture (owner colours,
  all stars); the remake derives the same in `sim::galaxy_view` from `Star::colonies`.
- **Font by map scale:** 10 -> font 3, 15 and 20 -> font 2, 30 -> font 1 (static, the 10, 15 and 30 cases checked).
  Horizontal spacing is set to 1 for every font; outline style 4 (all eight neighbours, see
  [`formats/lbx-fonts.md`](formats/lbx-fonts.md)).
- **Colours** (palette indices of colour slots 0 and 1; fonts 1..3 use no other slot): plain 1 and 12; outline 2, but
  the outline of slot-0 pixels is 1. Per empire colour number 0..7 (slot 0, slot 1): (74, 79), (99, 104), (111, 116),
  (12, 22), (63, 67), (149, 154), (46, 51), (86, 91), read from captures with all eight colours set by save variants.
- **Position:** width w = sum of glyph widths + 1 per glyph; left = star x + 1 - w / 2 (integer); top = star y + half
  the star sprite's width (33, 29, 25, 23, 21, 17 by size + step, as for centring) - star size (0..2). In the **whole
  galaxy view** (scale = whole-galaxy scale) a name with left < 22 is moved to left = 22 and one reaching past
  x 527 to left = 528 - w; zoomed in there is no such moving.
- **Zero-width glyphs** (verified 2026-12-15, issue #92): codes the font has no picture for (width 0, for example codes
  of 0x80 and above, such as the umlaut codes a player can type into a name) add `0 + spacing` to the width w as for
  every code, and inside the map they also advance the pen by the spacing (checked with names with leading and middle
  high codes). A name that is **moved to the border** (left = 22 or 528 - w) is drawn **without** that advance: the
  glyphs after a zero-width code sit one pixel (the spacing) further left per such code, the position `left` itself is
  computed from the full w. Trailing codes change nothing visible. Eight captures (one or three codes, leading, middle,
  trailing, both borders) and the six of the tester equal after the change. Unexplained why the original differs
  (the routines read in the disassembly use the same width tables); not checked: a zoomed-in name cut by the window
  edge (no moving there).
- **Not explained:** 25 pixels in one capture (scale 10 save, a name at the right border over a star) show a pattern
  of the original where the remake draws the name outline; the case ignores that rectangle.

Reproduced by `draw_galaxy_map` (`src/ui/src/galaxy_map.cpp`) with the text drawer `render::draw_text`
(`src/render/src/text.cpp`); the data-gated test compares eleven captures (strict: two with five empire colours;
text-pixel mode `textonly=1` for explored-star captures that also show wormhole lines, which are not drawn yet): all
equal, among them the live zoomed capture (scale 10, view 264, 190).

**Centring:** a star or black-hole sprite is placed at `centre - (w - 1) / 2` on both axes, `w` = its width (the
original keeps a run-time table of these widths: 33, 29, 25, 23, 21, 17 for stars, 39, 33, 33, 24 for black holes,
i.e. width - 1 for the 40, 34, 34, 25 pixel black-hole sprites; both give the same offsets).

**Clipping** follows the picture blitter's rules, which differ from a plain masked copy when a picture is only partly
inside the clip (stored 0 bytes become transparent, the right edge is cut per run): see
[`formats/lbx-images.md`](formats/lbx-images.md) "Drawing and clipping". Example on the map: a starfield run that
starts on column 527 is not drawn although 527 is inside the window (seen in the captures as black pixels there).

Not on the map screen: the `BUFFER0.LBX` entries 92..147 (31x31 animations with a palette part 0+22) are not the
galaxy-map stars (earlier notes said "star sprites BUFFER0 92.."; the map uses 148..187).

## Verification (2026-12-13)

Remake (`openmoo2 --headless --classic --load ... --snap`, or the free function `ui::draw_galaxy_map`) against raw
DOSBox captures of the original showing the same save. A 36-star game (one nebula, no black holes), English 1.31:

| Capture | Map state | Result |
|---|---|---|
| save loaded (stardate 3500.1) | whole galaxy, scale 15 | 304,917 / 307,200 pixels equal; all others are things not drawn yet: panel readouts (stardate, money, food, ...), the TURN button edge, the star name of the home system, a fleet marker, the mouse pointer |
| a save made while zoomed in, loaded | whole galaxy (the saved view is ignored) | identical to the row above |
| live after zooming in | scale 10, view (264, 199), starfield offsets 22 | 305,111 / 307,200 equal; every pixel of the map window equal (stars and the nebula cut by the window border included); the rest are the panel readouts and the pointer |
| three test variants of the save: whole-galaxy scale 20 / 30 / 10 with zoom cap 2 / 3 / 0, four nebulae of other kinds (some crossing the window border, one at galaxy 0,0), two stars turned into black holes | whole galaxy at scale 20 / 30 / 10 (sprite steps 2 / 3 / 0) | every pixel equal outside the texts, the fleet marker, the pointer and the two black holes; the black holes match one animation frame exactly at the computed place (frames 2 and 3 of the 16 in the same capture), the remake draws frame 0 |

The variants show that the original takes the map scale after a load from the whole-galaxy scale field of the save
and the sprite step from the zoom cap, and they cover raw nebula pictures (step 3) and clipped nebulae on all four
borders. Not yet covered by captures: real galaxies of 20, 54 and 72 stars (the variants keep the 36-star layout),
twinkling and the black-hole animation timing, scrolling (starfield offsets other than 0 and 22).

## Code labels (own names, `labels.csv`)

galaxy_star_names_draw 0x88cb7, galaxy_star_name_prepare 0x85c8a, galaxy_star_name_print 0x87768, font_select 0x120bb5,
font_text_width 0x12066f, galaxy_map_draw_background 0x84a95, galaxy_map_redraw 0x84555, galaxy_starfield_draw 0x8500f, galaxy_nebulae_draw
0x84f8f, galaxy_black_holes_draw 0x83bf9, galaxy_stars_draw 0x85550, galaxy_star_draw_one 0x83b02,
galaxy_star_sprite_load 0x81cd3, galaxy_star_screen_pos 0x85b93, galaxy_star_visible 0x8a188,
galaxy_starfield_scroll 0x8590a, galaxy_map_size_init 0x8cf09, galaxy_size_class 0x798d2, nebula_pictures_load
0x8da07, map_scale_down 0x7926c, map_zoom_level 0x79917; data galaxy_view_scale 0x191992, galaxy_view_x/y
0x19198c/0x191990, galaxy_whole_scale 0x1919a0, galaxy_zoom_cap 0x19197c, galaxy_extent_x/y 0x191a0c/0x191a0a,
nebula_count 0x191f0d, nebulae_ptr 0x18b068, starfield_offsets 0x191980.., star_sprite_widths 0x18b1ac; blitter
clip_rect_set 0x128ab6, clipping_enable 0x12b634, clipping_disable 0x12b65c, picture_blit_rle_clipped 0x1489f4,
run_copy_nonzero 0x148605, picture_blit_raw_clipped 0x14861d. DOSBox linear address = data VA + 0x21e000; the
heap tables (stars, nebulae) are at the linear address the pointer holds.
