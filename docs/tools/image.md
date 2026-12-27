# openmoo2-tool image

Reads the picture entries (sprites, backgrounds, animations) of the `.LBX` files of your own copy of Master of Orion II:
lists their headers and writes frames as PNG files. Implementation: `src/formats/picture.*` (decoder) and
`src/cli/src/gfx_commands.cpp` (commands, with the PNG writer `src/cli/src/png.cpp`); the format is described in
[`../re/formats/lbx-images.md`](../re/formats/lbx-images.md). Conventions (`--json`, exit codes, no prompts):
[`README.md`](README.md).

**Copyright:** the exported PNG files are game data: never commit, publish or share them. The tool writes only into
`--out`, refuses an `--out` folder that is the folder of one of the source files (`output-in-source-folder`) and never
modifies its input.

## Commands

```
usage: openmoo2-tool [--json] image info FILE [ENTRY]
usage: openmoo2-tool [--json] image export FILE ENTRY --out DIR [--frame N | --frames] [--palette FONTFILE:N]
                     [--with-palette LBXFILE:ENTRY]... [--force] [--dry-run]
```

- **info**: header of every entry that looks like a picture (or of `ENTRY`): size, frame count, loop frame, key-frame
  interval, flags, frame coding (`rle`, `raw`), complete-frames and translucent marks and the palette part
  (`start+count`) if there is one. An entry that is not a picture is an error when named. The listing leaves out entries of other types and shows one that looks like a picture but cannot be read as `not a picture (...)`.
- **export**: writes frame `N` (default 0), or every frame with `--frames`, as `DIR/<NAME>_<entry:04>_<frame:03>.png`
  (8-bit RGBA, transparent pixels have alpha 0). Delta animations are composed as the game shows them (from the last key
  frame; complete-frame pictures stand alone). An existing file is an error (`output-exists`) unless `--force`;
  `--dry-run` lists the files and writes nothing.
  - **Colours:** the base palette is palette `N` of a font archive (`--palette FONTS.LBX:5`; palette `N` is archive
    entry `N+1`, see [`palette.md`](palette.md); the default is a grey ramp), then the palette parts of the
    `--with-palette LBXFILE:ENTRY` pictures (repeatable, applied in the order given), then the picture's own palette part.
    6-bit values are widened as `round(v * 255 / 63)` (the game's screenshots). Pixels 0xF0..0xFF of translucent
    pictures become the blend colour of the font archive of `--palette` (alpha = its percentage; the game mixes them
    with the screen).

Examples:

```
openmoo2-tool image info MAINMENU.LBX
openmoo2-tool --json image info MAINMENU.LBX 0
openmoo2-tool image export MAINMENU.LBX 0 --out out/menu --palette FONTS.LBX:5 --with-palette MAINMENU.LBX:1 --frame 49
openmoo2-tool image export BUFFER0.LBX 161 --out out/star --frames --palette FONTS.LBX:0
```

## Exit codes

| Code | When |
|---|---|
| 0 | ok |
| 1 | file missing or not an LBX, entry or frame out of range, entry is not a picture or malformed, output exists, output folder is the source folder, output cannot be written |
| 2 | invalid command line (missing argument or `--out`, unknown option, `FONTFILE:N` malformed) |

## JSON (`--json`)

`info`: `{"file", "entry_count", "pictures": [{"index", "width", "height", "frames", "loop_frame", "key_interval",
"flags", "coding": "rle"|"raw"|"screen"|"invalid", "complete_frames", "translucent", "palette_part": null |
{"start", "count"}}]}`.

`export`: `{"file", "what", "out", "dry_run", "files": [{"path", "size"}], "bytes", "game_data": true}` (`size` is 0 with
`--dry-run`).

Error codes: `usage`, `file-not-found`, `bad-index`, `output-exists`, `output-in-source-folder`, `io`, `no-palette-part`,
`not-an-archive`, the LBX codes of [`lbx.md`](lbx.md) and the graphics codes `too-short`, `not-a-picture`, `too-large`,
`offset-table`, `frame-offsets`, `palette-part`, `frame-overlap`, `frame-too-short`, `frame-truncated`,
`run-past-width`, `unsupported-coding`, `bad-palette-entry`, `bad-font`, `glyph-truncated`.

## Library

`openmoo2/formats/picture.hpp`: `parse_picture()`, `decode_frame()` (as the game shows it), `decode_frame_alone()`,
`for_each_frame()` (streaming), `decode_frames()`; pictures larger than 1,048,576 pixels are refused. Errors are
`Expected<T, GfxError>` values. Tests: `tests/formats/gfx_test.cpp` (synthetic entries, mutation robustness),
`tests/cli/gfx_tool_test.cpp`, the libFuzzer target `tests/fuzz/gfx_fuzz.cpp` (ctest `fuzz-smoke.fuzz_gfx`) and the
data-gated `tests/formats/gfx_data_test.cpp`: set `MOO2_LBX_DIR` to your game folder (and `MOO2_GFX_DIGESTS` to the
output of `py -3 -I original/tools/lbxgfx.py digest <dir>` to compare every frame, palette and glyph with the Python
reference) and run `openmoo2_tests "[gfx][data]"`.
