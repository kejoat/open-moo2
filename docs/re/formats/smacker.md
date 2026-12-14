# Smacker 2 video (`.LBX` intro and ending clips)

The ten to eleven clips of the game are Smacker 2 streams stored under the extension `.LBX` (not LBX archives, see
[`lbx.md`](lbx.md), "Variants"). This page describes the format **as our decoder implements it** and the facts of our
files. Code: `src/formats/src/smk.cpp`, `openmoo2/formats/smk.hpp`; tool: [`../../tools/video.md`](../../tools/video.md);
survey of the clips and the plan: [`../../design/videos.md`](../../design/videos.md); which clip plays when:
[`../videos.md`](../videos.md).

## How it was written (clean room)

Only public format descriptions were used (the MultimediaWiki page "Smacker" and the format facts in the survey of
`design/videos.md`) plus our own files, and a one-time, local, throw-away comparison with a third-party decoder (see
"Verification"). **No source code of any other Smacker decoder was read or copied.** Facts marked *(measured)* were
found by experiment on our files; the hypotheses below were checked in the same way.

## Supported subset

SMK2 only, flags 0 (no ring frame, Y-interlace, Y-doubling), 8-bit audio, tracks 0 to 6 either raw or Huffman-packed.
Everything else (SMK4, flags, 16-bit audio, Bink-style audio, widths or heights that are not multiples of 4, above 4096)
gives the error code `unsupported` or `bad-header` with the offset and the value. All 11 clips of the game use exactly
this subset.

## Layout (little-endian)

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | signature `SMK2` |
| 4, 8, 12 | 4 each | width, height, frame count |
| 16 | 4 | frame rate, signed: > 0 milliseconds per frame, < 0 hundredths of a millisecond, 0 = 100 ms. The game's clips: -7692 = 76.92 ms (13 fps) |
| 20 | 4 | flags (must be 0) |
| 24 | 7x4 | largest unpacked audio buffer per track |
| 52 | 4 | size of the Huffman tree block in bytes *(measured: this field, not the one after it)* |
| 56 | 4x4 | sizes of the four unpacked tree tables (not used by the decoder) |
| 72 | 7x4 | per track: bit 31 packed, bit 30 present, bit 29 16-bit, bit 28 stereo, bits 27-26 Bink-style audio, bits 23-0 sample rate |
| 104 | 4 x frames | frame sizes; bit 0 = key frame, bit 1 reserved, the size is the value with the low 2 bits cleared |
| | 1 x frames | frame types: bit 0 palette record present, bit n+1 audio chunk of track n present |
| | tree bytes | the four Huffman trees (MMap, MClr, Full, Type) |
| | | the frames |

## Bit reading and trees

Bits are read starting at the least significant bit of each byte. A serialized tree is: one presence bit (0 = absent,
every decode then gives 0 without reading bits), the tree, one closing 0 bit. A node is one bit: 1 = inner node (first
the subtree of branch 0, then branch 1), 0 = leaf followed by its value. 8-bit trees (audio, and the low and high byte
trees) have 8-bit leaf values. The four video trees have 16-bit leaves: they are stored as a low-byte tree, a high-byte
tree and three 16-bit "escape" values, and each leaf value is read as one low-tree symbol plus one high-tree symbol <<
8. A leaf equal to escape value k means "recent value slot k" (below). A tree with a single leaf reads no bits per
symbol. Limits: depth 256, 256 or 65536 leaves. *(measured: the trees do not consume their whole block; 3845 of
215888 bits are unused in one clip, so "consumes exactly" is not a validity test.)*

**Recent-value slots:** per video tree three slots (initially 0). When a symbol is decoded: a leaf that is an escape
returns the slot's value, other leaves return their value; if the result differs from slot 0, slot 1 moves to 2, slot
0 to 1 and the result becomes slot 0. *(measured: the slots are reset to 0 at the start of every frame.)*

## Frame

1. **Palette record** (frame type bit 0): first byte = length in 4-byte units (the record is padded to 4). Then a
   run of entries until 256 are set: `1xxxxxxx` keep the next (x+1) entries unchanged; `01xxxxxx s` copy (x+1) entries
   from the previous palette starting at index s; `00......` a new colour of three bytes **red, green, blue**
   *(measured: this order)*, 6 bits each. A run that passes entry 255 is `bad-palette`. A 6-bit value v is widened to
   `v*4 + v/16` *(measured: values 0, 4, ..., 60, 65, ..., 255; this differs from the rounded scaling used for the
   game's own palettes, e.g. 15 gives 60 here, 61 there)*.
2. **Audio chunks** for the tracks whose type bit is set, in track order: a 4-byte length (including itself), then the
   data. Raw tracks: the bytes are unsigned 8-bit PCM. Packed tracks: 4 bytes unpacked size, then a bit stream: present
   bit, stereo bit, 16-bit bit (must be 0), one 8-bit tree per channel, the start value of each channel (stored
   **last channel first**, 8 bits), then one coded delta per remaining sample, channel by channel in turn, added
   modulo 256. The output starts with the start values. *(measured on all clips, including the stereo ones: the byte
   order of stereo output is left, right, left, right ...; the audio of every clip equals the reference byte for byte.)*
3. **Video:** 4x4 blocks left to right, top to bottom, on top of the picture of the previous frame. Per run: one Type
   symbol: bits 0-1 block type, bits 2-7 run-length index (0-58: index + 1 blocks, 59: 128, 60: 256, 61: 512, 62:
   1024, 63: 2048), bits 8-15 the colour for solid blocks. Run is cut at the end of the picture. Block types:
   - 0 mono: a MClr symbol (low byte = colour for map bit 0, high byte = colour for bit 1), a MMap symbol = 16-bit pixel
     map, bit 0 = top left, row by row, least significant bit first *(measured)*;
   - 1 full: per row two Full symbols: the first holds the pixels 2 and 3 (low byte, high byte), the second the pixels
     0 and 1 *(measured: right half first)*; four rows top to bottom;
   - 2 void: keep the previous picture;
   - 3 solid: the whole block in the colour of the Type symbol.

## Errors

`not-smk`, `truncated`, `unsupported`, `bad-header`, `bad-tree`, `bad-frame` (video data ends early), `bad-palette`,
`bad-audio`, `bad-index` (frame out of range); every message names the file, the byte offset and the values.
The decoder keeps a view of the caller's file bytes (the caller keeps them alive) and needs well under 1 MB of state
per clip besides the file.

## Facts of our files

All 11 clips (10 in the English 1.31 install, `SIMTEX` from a second edition set): see the table in
[`../../design/videos.md`](../../design/videos.md) section 1. Additionally *(measured 2026-12-14)*: every frame of
every clip decodes without error (8518 frames in 21 files of two installs); 13 fps; one packed audio track; the
total audio length of each clip is within 3 % of frames x frame time x sample rate x channels.

## Verification

2026-12-14, owner's PC, one time and local: every clip was decoded by our C++ decoder and by a reference decoder
already on the PC (FFmpeg 9.1, gyan.dev full build, installed by the owner; used only to produce raw RGB and PCM for
comparison, its output is never stored in the repo). Result: all frames pixel-identical (palette applied) and the
audio byte-identical for all clips. The data-gated test `smk: every frame and the audio of the player's clips decode`
(needs `MOO2_LBX_DIR`, optional `MOO2_SMK_EXTRA_DIR`; with `MOO2_SMK_REF_DIR` holding `<NAME>.rgb` and `<NAME>.u8` it
repeats the comparison) runs on the owner's PC only. Synthetic unit tests (`smk_test.cpp`, builder in
`smk_builder.hpp`) and the fuzz target `fuzz_smk` (`tests/fuzz`, seeds from `make_smk_seeds.py`) run in CI.
