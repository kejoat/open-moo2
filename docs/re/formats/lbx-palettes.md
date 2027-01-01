# Palettes (font archives, picture palette parts, screen palette)

Status 2026-12-13 (issue #45). Tool: [`original/tools/lbxgfx.py`](../../../original/tools/lbxgfx.py) (`palette`,
`png --palette`), tests `original/tools/tests/test_lbxgfx.py`. Marks as in [`lbx-images.md`](lbx-images.md)
(verified = reproduced DOSBox screenshots pixel for pixel; static = read from the 1.31 EXE). No game data here.

C++ port (issue #49): `src/formats/src/palette_entry.cpp`, tool commands in [`docs/tools/palette.md`](../../tools/palette.md); the data-gated test compares every decoded frame, palette and glyph with `lbxgfx.py digest`.

## Where the game takes its colours (verified)

The 256-colour VGA palette on screen is built from two sources:

1. **Base palettes in the font archive.** The font archive of the current language (`FONTS.LBX`; the French, German,
   Italian and Spanish sets have their own `FONTS?.LBX` with the same layout) holds the fonts in entry 0 and one
   palette per further entry: **palette `n` = entry `n + 1`**. `FONTS.LBX` has 13 palettes (0..12), `IFONTS.LBX` 4.
   A screen loads a range of colours of one palette (static: the loader copies colours `first..last` of palette `n`
   and marks them for upload).
2. **Palette parts in pictures** (flag 0x10, [`lbx-images.md`](lbx-images.md)): drawing such a picture replaces its
   colour range. Full-screen backgrounds usually carry 0+256 or 0+192, portraits 128+128.

The EXE holds no palette of its own except a 16-colour default set for the built-in fallback cursor (static). There
are no separate palette entries (the old `palette?` guess of 768-byte entries never matched).

Palette per screen (static: constant arguments of the palette-load calls; *verified* where marked):

| Palette | Screens |
|---|---|
| 0 | galaxy map (all 256 colours when the map is entered; when it is redrawn only 0..173) (*verified*) |
| 1 | colony screens, colony summary |
| 3 | tactical combat |
| 4 | ship design |
| 5 | main menu, start-up (*verified*) |
| 6 | planet summary |
| 8 | fleets, leaders |
| 9 | new-game settings, race selection, tech #145 (*verified* for race selection) |
| 11 | multi-player and hot-seat |
| 12 | hall of fame |
| 0 or a caller value | turn summary, colony combat pop-up, generic fades |

## Palette entry (12,544 bytes; verified)

| Offset | Size | Content |
|---|---|---|
| 0 | 256 x 4 | colours: per colour one byte (1 in every file; the run-time "changed" mark), then red, green, blue as 6-bit VGA values 0..63 |
| 1024 | 20 x 576 | 20 mouse cursors of 24 x 24 pixels, row by row; value 0 = transparent, other values = colour indices |

- Drawing rules (top-left on the mouse, no hot spot, 0 transparent, clipped at the screen edge; screens choose a cursor number 1..20 through their mouse-field tables): [`../mouse-pointer.md`](../mouse-pointer.md) (verified).
- Cursor 0 is the normal pointer (verified: main menu and race selection show cursor 0 of the screen's palette at the
  mouse position, 226 of 226 pixels). The other cursors belong to modes: which, stands in [`../mouse-pointer.md`](../mouse-pointer.md) "What the numbers mean".
- Every palette entry carries its own copy of the cursors in its own colours, and some entries also other shapes (palette 3 the battle's, palette 10 other questions; *file*, 2026-12-24).
- The colour byte layout (mark, r, g, b) is also the in-memory screen palette: a 1 KiB array of 256 x 4 bytes (static).

Palette 0 (the metal dialogs) holds three colours twice below 192: 75 and 190, 120 and 179, 151 and 187. A window of one's own can put its colours on 190, 187 and 179 without taking one from a
picture (*read*, 2027-01-01).

## Composition rule (verified)

`screen = base palette (range loaded by the screen)`, then each drawn picture with a palette part overwrites its range,
in drawing order. Examples verified on screen:

- Main menu: palette 5, then the background picture's part 0+256 (so palette 5 matters only for the cursor and text
  colours shown before the background is drawn).
- Race selection: palette 9 (colours 0..127 used by the frame, buttons, text) + the race picture's part 128+128.
- Galaxy map: palette 0 + the frame picture's part 0+192 (equal to palette 0 for 0..191).

## 6-bit to 8-bit (verified)

The VGA DAC takes 6-bit values. DOSBox Staging 0.83.1 raw captures show `round(v * 255 / 63)` (`(v * 255 + 31) // 63`),
for example 12 -> 49, 14 -> 57, 11 -> 45; the simple `v * 4 + v / 16` gives values one lower for some colours (80,000
pixels of the main menu differed with it). A remake should use the rounded form to match captures (or decide per
renderer; the original hardware DAC output is analogue).

## Palette effects (static, overview)

The support library also has palette fades, tints, colour cycling of ranges (not used for the stars of the map: they never change, [`../galaxy-map.md`](../galaxy-map.md)),
gradients and the blend tables of [`lbx-images.md`](lbx-images.md) ("Translucent pixels"). They change the screen palette at
run time and are not stored in the files; their details are open.

## Open questions

- Which screens use the 4 palettes of `IFONTS.LBX` (*hypothesis*: the installer/setup program or the multiplayer
  lobby).
- Colour cycling ranges and speeds. (The cursor number per screen and mode, the hot spot and how the pointer is drawn: [`../mouse-pointer.md`](../mouse-pointer.md), #84.)
