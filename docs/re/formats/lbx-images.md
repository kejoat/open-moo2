# LBX picture entries (sprites, backgrounds, animations)

Status 2026-12-13 (issue #45). Tool: [`original/tools/lbxgfx.py`](../../../original/tools/lbxgfx.py) (`info`, `png`,
`survey`), tests `original/tools/tests/test_lbxgfx.py` (synthetic entries only). Container: [`lbx.md`](lbx.md); palettes:
[`lbx-palettes.md`](lbx-palettes.md); fonts: [`lbx-fonts.md`](lbx-fonts.md). Own wording; no game data here.

C++ port (issue #49): `src/formats/src/picture.cpp`, tool commands in [`docs/tools/image.md`](../../tools/image.md); the data-gated test compares every decoded frame, palette and glyph with `lbxgfx.py digest`.

Marks: **verified** = observed in the running original (headless DOSBox Staging 0.83.1, 1.31 English install, test
config, 2026-12-13): the decoded pictures, composed with the decoded palettes, reproduce DOSBox screenshots pixel for
pixel (section "Verification"). **Static** = read from the 1.31 EXE in Ghidra (draw routines of the support library),
not yet seen on screen. **Tool** = holds for every entry of the data sets named.

## Header (verified)

All little-endian. One picture per LBX entry.

| Offset | Type | Field |
|---|---|---|
| 0 | u16 | width in pixels |
| 2 | u16 | height in pixels |
| 4 | u16 | current frame: run-time state of the animation player, 0 in every file |
| 6 | u16 | frame count `n` (>= 1) |
| 8 | u8 | loop frame: where the animation continues after the last frame |
| 9 | u8 | key-frame interval `k` (0 = only frame 0 is a key frame), see "Frames" |
| 10 | u8 | 0 in every file (static: a group count of the in-memory form, unused here) |
| 11 | u8 | flags, below |
| 12 | u32 x (n+1) | frame offsets from the entry start; the last one equals the entry size |
| 12+4(n+1) | | optional palette part (flag 0x10), then frame data |

Flags (byte 11):

| Bits | Meaning | Status |
|---|---|---|
| 0-1 | frame coding: 0 = RLE sprite, 1 = raw bitmap, 2 = screen-sized background (no entry uses it), 3 = invalid (the game stops with an error) | coding 0 verified, 1 tool + static |
| 0x04 | complete frames: every frame is complete and is drawn alone (see "Frames") | verified: the pressed buttons of all screens equal in every pixel (2026-12-22 and 23, [`../input-fields.md`](../input-fields.md)) |
| 0x08 | translucent: pixel values 0xF0..0xFF are blend classes, not colours (see "Translucent pixels") | verified: whole screens with such pictures equal (colony, races, battle effects: reference suite) |
| 0x10 | palette part present right after the frame offset table | verified |
| 0x20 | other end-of-animation rule (below) | verified (oracle, 2026-12-24) |

The old header guess of [`lbx.md`](lbx.md) ("u16 0, u16 frames, u16 ?, u16 flags 0x1000") is this layout read as
words: the "flags 0x1000" word is byte 10 = 0 and byte 11 = 0x10 (palette part).

### Palette part (flag 0x10, verified)

| Offset (from the end of the offset table) | Type | Field |
|---|---|---|
| 0 | s16 | first colour index `s` |
| 2 | s16 | colour count `c` (`s + c <= 256`) |
| 4 | 4 bytes x c | per colour: one byte (0 in the files), then red, green, blue as 6-bit VGA values (0..63) |

Frame 0 starts directly after the part in every file (tool). When the game draws the picture, colours `s..s+c-1` of
the screen palette are replaced (only the ones that differ are marked for the next palette upload, static). Seen
parts: 0+256 (full-screen backgrounds), 0+192, 128+128 (race pictures), 192+64, 149+43, 0+22 (galaxy-map stars),
and a few others. Most pictures have no part and use the screen palette as it is (palettes: [`lbx-palettes.md`](lbx-palettes.md)).

## Frame coding

### RLE sprite (coding 0; verified)

```
u16  ignored by every draw routine (1 in the files)
u16  first row y0 (rows above it are transparent)
then records of two u16 (count, value), until the current row reaches the height:
  count == 0      : go down `value` rows, back to column 0
  count  > 0      : skip `value` pixels (transparent), then copy `count` pixel bytes (colour indices),
                    then one pad byte if `count` is odd (the next record starts at an even offset)
```

- Columns are relative: a skip counts from the end of the previous run in the same row.
- Pixel bytes inside a run are copied as they are, **including 0**: transparency comes only from skips and from rows
  that are jumped over (verified: the main-menu pictures).
- Every frame in the files ends with the record (0, 1000); any row jump past the bottom ends the frame. A frame whose
  first row is already below the picture is empty (667 such frames, tool).
- After the end record there can be unused bytes up to the next frame offset (0 to 6 bytes; zeros or copies of the
  end record; tool): a decoder must stop at the end record, not at the frame end.
- The draw routine does not clip runs to the picture width (it trusts the data); no file has a run that passes the
  width (tool).

### Raw bitmap (coding 1; tool + static)

`width * height` bytes, row by row, no frame header; value 0 is transparent (not drawn). 43 entries in 1.31
(for example the smallest nebula size of `STARBG.LBX`).

### Frames and animation (verified)

- **Delta frames:** an RLE frame stores only the pixels that change, and the game draws it over what the previous
  frames left on screen. So frame `i` as seen = frames `j..i` drawn in order on a blank picture, where `j` is the last
  key frame (`j = 0` if the key interval `k` is 0, else `j = (i / k) * k`). Verified: frame 49 of the main-menu
  animation is an 8-byte frame (draws nothing) and the screen shows the composition of frames 0..49 exactly. The
  static routine that turns a picture frame into a flat bitmap composes the same way, starting at the key frame.
- **Complete frames (flag 0x04):** each frame is complete and is drawn alone over the background (static: the button code
  draws frame 1 directly when the flag is set, and draws frame 0 then frame 1 when it is not). 1,695 pictures carry
  the flag, 1,237 of them RLE with more than one frame (mostly buttons: normal and pressed); in 620 of these a frame
  drawn alone differs from the composition, so the flag matters (tool).
- **Frame advance** (*verified* 2026-12-24: the program's own drawing routine 0x12A478 run ten times each on seven made-up headers): after drawing, the frame counter (header +4 in memory) counts up. Pictures in memory:
  without flag 0x20 the counter returns to the loop frame (byte 8) when it reaches the frame count; with flag 0x20
  frames 0..loop frame repeat, and frames after the loop frame (reached only when the code sets the counter) play
  once and stay on the last frame (a loop frame that is the last frame just goes round). Streamed animations (next point) differ (*static*): without 0x20 they stop on the last
  frame; with 0x20 they return to the loop frame (to 0 when the loop frame is the last frame).
- Large animations (640x480, for example the race intros `SR_*`) are streamed from the file frame by frame by a
  second player that uses the same header and the same draw routines (static).

### Translucent pixels (flag 0x08; verified)

In translucent pictures, pixel values 0xF0..0xFF are not colours but blend classes: the screen pixel under it is
replaced by `table[v - 0xF0][old colour]`. The 16 tables are built at run time from 16 blend colours stored in the
font archive (first 64 bytes of entry 0, see [`lbx-fonts.md`](lbx-fonts.md)): per blend colour (percent `p`, red,
green, blue), every palette colour `x` maps to the palette colour closest to
`((x.r * (100 - p) + r * p) / 100, ...)` (integer division per channel); `p = 0` keeps the colour, `p = 100` maps all
to the colour closest to (r, g, b). Blend colour 0 is forced to 50 % black at run time whatever the file holds. The
closest-colour search (read 2026-12-15, #93; the remake's `render::closest_colour`) works on the 6-bit palette: colour
0 is never chosen; it looks at a box around the wanted colour that starts at +-10 per channel and grows by 10 per pass
(low side to 0, high side up to 63; the red range excludes its upper limit, the other two include theirs), for at most 25
passes (then it returns 0); in the first pass that has candidates it takes the one with the smallest squared distance
(distances from 13,000 up are ignored), the first one in a palette list sorted by red winning a tie. `p = 0` keeps the
colour, `p = 100` maps every colour to the closest one to the blend colour itself. *Verified 2026-12-15:* the remake's
tables reproduce the shadow pads of the colony screen's buildings and satellites in 6 captures (82-97 % of the pad pixels
equal, the rest lies over roads and plants, which are not drawn yet). The table follows the screen palette, so it is
rebuilt after every palette change. The reference decoder writes blend pixels as the blend colour with alpha = `p`.

## Drawing and clipping (verified 2026-12-13, #61)

The picture draw routine (`picture_draw`) clips against a rectangle with **inclusive** corners (x1, y1, x2, y2;
`clip_rect_set` limits it to the screen: negative corners become 0, corners at or past 640 / 480 become 639 / 479)
when clipping is switched on (`clipping_enable` / `clipping_disable`). Per picture:

- **completely outside** the rectangle (x > x2, y > y2, x + w - 1 < x1 or y + h - 1 < y1): nothing is drawn;
- **completely inside**, or clipping off: the fast blitter; RLE runs are copied with every stored byte, **0 included**
  (raw frames always skip 0);
- **partly inside**, raw frame: a plain copy of the intersection, 0 skipped;
- **partly inside**, RLE frame (`picture_blit_rle_clipped`), run by run:
  - left = max(x, x1), top = max(y, y1); right = x2 if x2 < x + w, else 639; bottom = y2 if y2 < y + h, else 479;
    the last processed row is min(y + h, bottom);
  - a run is dropped when its row is above `top`, or when the column **before its skip** is at or right of `right`
    (the column is then not advanced, so the rest of that row is dropped too);
  - a run that starts left of `left` loses its first left - x bytes;
  - a run that reaches past `right` keeps right - x + 1 bytes, but only when right - x > 0: a run that **starts
    exactly on `right`** draws nothing, although that column is inside the rectangle;
  - bytes of value **0 are not written** (`run_copy_nonzero`), unlike the unclipped path.

The galaxy map shows both effects: starfield runs that start on column 527 (the map window's right edge) stay black,
and stars and nebulae cut by the window border match only with these rules (`docs/re/galaxy-map.md`). The C++ port is
`render::draw_sprite` (`src/render/sprite.cpp`), which keeps the runs of a frame (`formats::for_each_rle_run`)
because a decoded pixel mask cannot tell where a run starts. Translucent pictures have their own blitters (not read
yet).

## Survey (tool, 2026-12-13)

`py -3 -I original/tools/lbxgfx.py survey <dir>` decodes every frame of every picture entry (and the palette and font
entries). Picture entries are the entries the header guess of `lbx.py` calls `image`/`image-anim`.

| Data set | LBX files | Pictures | Frames | Failed | Palette entries | Font files |
|---|---|---|---|---|---|---|
| 1.31 English install (`original/install/1.31-en`) | 373 | 6,532 | 30,929 | 0 | 17 | 2 |
| digital-a snapshot | 373 | 6,532 | 30,929 | 0 | 17 | 2 |
| `v1.31-fr` reference set | 418 | 6,537 | 30,936 | 0 | 69 | 6 |
| `v1.30-de` | 418 | 6,534 | 30,932 | 0 | 69 | 6 |
| `v1.1` | 354 | 6,299 | 29,566 | 0 | 17 | 2 |

1.31 English: coding 0 in 6,489 pictures, coding 1 in 43; flags 0x00 2,439, 0x08 2,129, 0x04 969, 0x14 487, 0x24 195,
0x10 175, 0x30 39, 0x0C 31, 0x01 34, 0x20 16, 0x05 6, 0x18 5, 0x1C 4, 0x15 3. Key interval 4 in 386 pictures (combat
ships and similar), 0 elsewhere. The other entries are not graphics (text tables 3,775, WAV 96, empty 38, text 28,
record tables 7, the `ELEBLST2` entry, 2 pick-cost tables, 10 Smacker videos).

## Verification (2026-12-13)

Headless DOSBox Staging 0.83.1 (instance 6, `original/tools/headless`, test config), 1.31 English install, fresh
start. Raw DOSBox captures (640x480 RGB) compared pixel by pixel with pictures decoded by `lbxgfx.py`, composed with
the palettes of [`lbx-palettes.md`](lbx-palettes.md) and scaled to 8 bits as `round(v * 255 / 63)`. Positions were
found by searching for the exact match; helper scripts stay in `local/`.

| Screen | Layers (archive:entry:frame @ x,y) | Result |
|---|---|---|
| Main menu | font palette 5, `MAINMENU` 1 (palette part 0+256), `MAINMENU` 0 frame 49 (50 delta frames), two greyed buttons `MAINMENU` 5 @415,172 and 8 @415,195, text "Version 1.31" font 1 @492,433, mouse cursor 0 of palette 5 @320,240 | **307,200 / 307,200 pixels equal** |
| Race selection (race 3 highlighted) | font palette 9, `RACEOPT` 0, race picture `RACESEL` 18 @54,63 (palette part 128+128), its frame `RACESEL` 0 @48,58 drawn after it, title `RACESEL` 33 @366,52, 14 buttons `RACESEL` 1-14 @(351 or 477, 90+48 row) (race 3 frame 1), two text lines font 2 with a one-pixel shadow, cursor 0 @476,397 | **307,200 / 307,200 pixels equal** |
| Galaxy map, first turn | font palette 0, `BUFFER0` 0 (frame and panels, palette part 0+192), starfield `STARBG` 0, two nebulae `STARBG` 47 @27,63 and @295,51 (drawn after the starfield), star `BUFFER0` 161 frame 0 @317,81 | all static layers equal except where the animated stars, the texts and the markers lie on top; the checked star 296 / 296 |
| Galaxy map of a loaded save (#61) | composed from the save by the remake: font palette 0, starfield `STARBG` 0-2 (tiled, clipped to the map window), frame `BUFFER0` 0, nebula, stars `BUFFER0` 148.. centred, original clip rules | every pixel equal except the texts, a fleet marker and the pointer (304,917 / 307,200); zoomed-in capture: the whole map window equal ([`../galaxy-map.md`](../galaxy-map.md)) |

The C++ viewer (`openmoo2-viewer --compose`, [`../../tools/viewer.md`](../../tools/viewer.md), issue #55) reproduces the main menu (307,200 / 307,200) and the race selection (all pixels outside the two description text lines) from the layer files in [`../../tools/viewer-compositions/`](../../tools/viewer-compositions/), with the C++ decoders of #49.

Not checked on screen: raw-bitmap frames. (Complete frames, flag 0x20: see "Frames and animation"; the map has no colour cycling.)

## Planet and race pictures (read in the files of 1.31 English, 2027-01-01)

- `CMBTPLNT.LBX`: six entries for each of the ten climates in the usual order (toxic to gaia): the globe in five sizes (56, 80, 108, 134 and 150 wide), then a picture of 1 x 2 whose palette part
  (32 colours from 224 on) belongs to them. These are the largest and best globes.
- `PLNTSUM.LBX` 26 to 75 and `COLSYSDI.LBX` 11 to 60 hold the same ten climates in five sizes of 13 to 28 dots; `PLANETS.LBX` has three landscapes of 640 x 480 for each climate.
- No picture was found for gravity or for the classes of minerals: the screens write them as words (looked through by size and kind of the planet archives, not every archive).
- `RACESEL.LBX` 15 to 27 are the portraits of races 0 to 12 (290 x 322, palette part of 128 colours from 128 on), 28 a fourteenth one for a race of one's own. They also use colours of base
  palette 9 below 128: without them dark places turn pink.

## Open questions

- 2,169 pictures carry the flag of translucency, 2,077 of them contain values 0xF0..0xFF (tool); in pictures without the flag those values are ordinary colours. Equal reds are sorted by their index
  ([`../star-system-popup.md`](../star-system-popup.md) "Palette quantiser", verified).
- Coding 2 (screen background) is never used by the files, its layout is
  not described here.
- The u16 at the start of RLE frames (1 in all but the raw frames): role unknown, ignored by the code.
- Palette parts with a first byte other than 0: none seen; the run-time copy adds 1 to the colour word and then sets
  the first byte to 1 (a "changed" mark), so a value of 0xFF there would carry into red (*hypothesis*, never in the data).
