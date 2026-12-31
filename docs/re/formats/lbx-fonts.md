# Fonts (entry 0 of the font archives)

Status 2026-12-13 (issue #45). Tool: [`original/tools/lbxgfx.py`](../../../original/tools/lbxgfx.py) (`font`,
`decode_glyph()`, `render_text()`), tests `original/tools/tests/test_lbxgfx.py` (synthetic font). Marks as in
[`lbx-images.md`](lbx-images.md). No game data here.

C++ port (issue #49): `src/formats/src/font.cpp`, tool commands in [`docs/tools/font.md`](../../tools/font.md); the data-gated test compares every decoded frame, palette and glyph with `lbxgfx.py digest`.

The font archives (`FONTS.LBX`, language sets `FONTS?.LBX`, `IFONTS.LBX`) hold the fonts in entry 0 and palettes in
the other entries ([`lbx-palettes.md`](lbx-palettes.md)). The old guess "13 glyph blocks of 12,544 bytes" of
[`lbx.md`](lbx.md) was wrong: those are the palettes.

## Entry 0 layout (verified)

| Offset | Size | Content |
|---|---|---|
| 0x0000 | 16 x 4 | blend colours: percent, red, green, blue per entry (used for translucent picture pixels, [`lbx-images.md`](lbx-images.md)) |
| 0x0040 | 9,052 | font block, below |
| 0x239C | rest | glyph data; glyph offsets count from here |

Font block (offsets from 0x40):

| Offset | Type | Content |
|---|---|---|
| 0 | 1,324 bytes | run-time copy of the selected font (colour slots, style, spacing, the 256 widths and offsets of the current font); the loader reads it from the file but every font selection overwrites it (zero in `FONTS.LBX`, leftovers in `IFONTS.LBX`) |
| 1324 | s16 x 8 | glyph height (rows) per font |
| 1340 | s16 x 8 | horizontal spacing: pixels added after every glyph |
| 1356 | s16 x 8 | vertical spacing: line feed = height + vertical spacing |
| 1372 | u8 x 6 x 256 | advance width per font and character code |
| 2908 | u32 x 6 x 256 | glyph offset per font and character code, from the glyph data start (0x239C of the entry) |

Six fonts (the height/spacing tables have eight slots, the last two are 0). Run-time part (static, for the remake): 8
current colour slots at +0, glyph height at +8, outline style at +10, three stored sets of 8 colours (first, second,
third) at +12/+20/+28, current height/line feed/vertical/horizontal spacing at +36..+42, current widths at
+44, current offsets at +300.

`FONTS.LBX` (1.31 English, tool): heights 6, 9, 12, 13, 15, 23; horizontal spacing 1, 1, 2, 2, 2, 3; vertical spacing
1, 2, 1, 2, 2, 3. Font 0 has 255 glyphs (codes 0..254; see "Font 0 above 0x7E"), fonts 1..5 have 126 glyphs with width > 0. A selection copies
only codes 0..254 (static), so code 255 is never drawn.

## Glyph coding (verified)

A glyph has exactly `height` rows; each row is a byte sequence:

| Byte | Meaning |
|---|---|
| 0x80 | end of row (next row starts at column 0) |
| 0x81..0xFF | skip `b & 0x7F` pixels (transparent) |
| 0x01..0x7F | one pixel drawn with colour slot `b - 1` |
| 0x00 | one blitter draws the byte before slot 0 (*static*), a second blitter leaves the pixel transparent; no glyph in the files uses it |

- Glyph values used (tool): fonts 1-3 use slots 1-2, font 4 slots 1-3, font 5 and the `IFONTS` font 0 slots 1-8
  (shaded letters). Font 0 of both files draws up to 109/747 pixels right of its advance width (no clipping).
- The advance after a glyph is `width + horizontal spacing`; glyphs with width 0 are never drawn by the game (some
  have an offset at the end of the data).
- Colour slots come from the code, not from the file: selecting a font with one colour fills all 8 slots with a colour
  from a small table in the EXE; selecting it with a style passes 8 colour indices; a third variant maps them through
  the remap table of the current picture (static). Verified: "Version 1.31" on the main menu is font 1 with slots 1 -> 208,
  2 -> 215 (117 of 117 pixels); the race description on the race screen is font 2 with slots 1 -> 120, 2 -> 124.

### Control codes inside strings (static)

Codes 1-4 switch between the three stored colour sets (1 = first, 2 and 4 = second, 3 = third); 13 and 20 start a new line (x back to the
start, y + line feed); 21 and 0 end the string; 25 and 29 take the next byte as a column (x = start + value); others
below 32 are printed as glyphs. Justified printing spreads the remaining width over
the spaces and the gaps between characters (rule and order: [`../info-screen.md`](../info-screen.md) "Drawing").

### Font 0 above 0x7E

*Read* in the font files (2026-12-31, `FONTS` of 1.31 and 1.40b23, `FONTSG`, `FONTSF`, `FONTSS`, `FONTSI`): in font 0 every code from 0x7F to 0xFE is 8 pixels wide. 21 to 24 of these 128 codes
are empty (0x95 to 0x9C in every file), the others hold pictures without a meaning, other ones in each language's file. In the fonts 1 to 5 these codes have the width 0. The game's own texts use none of these codes but for
two bytes of an older Spanish help. A program that adds signs of its own must not take one of these codes for free.

Of the letters each language uses ([`lbx-text.md`](lbx-text.md), table of codes) font 0 lacks one: the Spanish o with an accent (`}`) is 1 pixel wide and empty. The original leaves a gap there (*verified* 2026-12-30, #1871).

## Outline styles (verified for the styles 1 and 4: race sentences, names on the map; the others static)

A styled string is drawn several times with all colour slots set to the outline colour (slot 0 may get a separate
outline colour), then once normally at (x, y). Passes by style:

| Style | Outline passes at (dx, dy) |
|---|---|
| 0 | none |
| 1 shadow to the lower right | (+1,+1), (0,+1), (+1,0) |
| 2 shadow to the upper left | (-1,0), (-1,-1), (0,-1) |
| 3 thick shadow to the lower right | style 1, then (+2,+2), (+1,+2), (+2,+1) |
| 4 outline | style 1, style 2, then (+1,-1), (-1,+1) (all eight neighbours) |
| 5 thick outline | as 4, plus (+2,+2), (+1,+2), (+2,+1), (+2,0), (0,+2) |

Verified: the two description lines of the race selection screen = font 2, style 1, outline colour 0 (black): the
model reproduces all their pixels (the whole screen 307,200 / 307,200 equal).

## Used on the galaxy map (verified 2026-12-15, #74)

Star names: font 1, 2 or 3 by map scale, horizontal spacing forced to 1, style 4, outline colour 2 and 1 for the
outline of colour-slot-0 pixels: [`../galaxy-map.md`](../galaxy-map.md) "Star names". The outline of slot-0 pixels
therefore has its own colour (the "separate outline colour for slot 0" above is confirmed). C++: `render::draw_text`.

## Open questions

- Which code selects `IFONTS.LBX` and the language sets; the default single-colour table of the EXE.
- Paragraph layout (word wrap, exclusion areas) is a separate support module, not analysed.
