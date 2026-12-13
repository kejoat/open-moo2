# openmoo2-viewer

The asset viewer (milestone M2, issue #55): an SDL3 window that browses the data you imported from your own copy of Master of
Orion II (archives, entries) and shows pictures, animations, palettes and fonts. It also has a window-less mode that draws a
whole game screen from a short layout file and compares it with a DOSBox capture (the exit check of M2). Code: `src/viewer/`.

**Copyright:** the viewer only reads. Everything it shows is game data; `--snap` and `--out` PNG files are game pictures: never
commit or publish them. It refuses to write into the data folder.

## Why a separate binary

`viewer` and `app` are both layer 6 ([ADR 0005](../decisions/0005-architecture-and-determinism.md)); the viewer may use `formats`,
`content`, `render` and `platform` (the layer check in `scripts/ci/check_layers.py` passes) but not `app`. A separate program
`openmoo2-viewer` (not `openmoo2 --viewer`) keeps the game free of browsing code and tool-only dependencies and lets the viewer be
shipped with the fan tools; it uses the game's own window, canvas and scaling code (`platform`, `render`). Texts and sounds
(issue #54) plug in without changing the viewer: see "Hooks" below.

## Start

```
openmoo2-viewer [--data DIR] [--open ARCHIVE[:ENTRY]] [--window WxH] [--fullscreen] [--no-vsync]
openmoo2-viewer --headless --data DIR --open MAINMENU.LBX:0 --keys p,5 --snap out.png      # no window, scripted
openmoo2-viewer --data DIR --compose SPEC --compare CAPTURE.png [--diff diff.png] [--out composed.png]
```

`--data` defaults to the importer's folder (`$OPENMOO2_DATA_DIR`, else the per-user data folder, see [`import.md`](import.md));
a folder with `*.LBX` files (an installed game works too) is enough. The window shows the 640x480 canvas at the largest
whole-number factor that fits, centred with black bars (the Classic rule of ADR 0004; F11 toggles fullscreen). `--headless` uses
the dummy video driver and the software renderer (nothing appears, no sound; use it for scripts and tests).

Scripted runs: `--keys` takes a comma-separated list of key names (`up down left right pgup pgdn home end enter backspace esc
space tab f1 f11`, one letter or digit, and `plus` / `minus` for the zoom keys `=` / `-`). Headless runs show **3 frames** by
default (`--frames N` changes it); `--snap` writes the canvas after the last frame, or the last picture drawn before a key
(`esc`, `q`) ended the program. Headless runs are not time-driven: **every rendered frame is one animation step** (100 ms),
so `--keys space --frames 30` plays 30 frames of an animation, whatever the speed of the machine.

## Keys (F1 shows the general keys and those of the current view)

| Key | Does |
|---|---|
| Up Down PgUp PgDn Home End | move in a list / scroll |
| Enter | open the archive or entry |
| Backspace, Esc | back (Esc in the archive list quits) |
| `[` `]` | previous / next entry |
| H | hide the status line and overlays (picture exactly as drawn at 640x480) |
| F1, F11, Q | help, fullscreen, quit |

Per view:

| View | Keys |
|---|---|
| Picture (image, animation) | Left Right frame; Home End first/last; Space play/pause; `0`-`9` font palette n; P O next/previous palette; G grey ramp; E embedded palette part on/off; A frame alone / composed; T checker or black backdrop; `=` (`plus`) / `-` (`minus`) zoom 1-8; Z auto zoom; L loop rule (memory / stream) |
| Palette entry (12,544 bytes: colours + 20 cursors) | arrows select a colour (6-bit and 8-bit values in the status line); C next cursor |
| Font file (entry 0 of `FONTS.LBX`) | PgUp PgDn font 0-5; Tab glyph sheet / sample text; sheet: arrows select a character; sample: Up Down outline style 0-5 |
| anything else | hex dump (Up Down PgUp PgDn Home End) |

The status line shows archive, entry, size, frame, palette, zoom and the loop rule; a long state wraps onto a second or third
line (the bar grows, nothing is cut off). An unknown archive name (`--open`) lists the nearest archive names, as in
`no archive 'PIC.LBX' in '...'; did you mean PICS.LBX?`. Font sample texts wrap at the window edge. Notes on what is exact:

- Pictures use the screen palette of the game: pick the base palette (font palette n of `FONTS.LBX`, for example 5 for the
  main menu, 9 for new game) and the embedded palette part of the picture is laid over it (`E` toggles it). The viewer cannot
  know which palette a screen uses; the per-screen list is in [`../re/formats/lbx-palettes.md`](../re/formats/lbx-palettes.md).
- Delta animations show the composition of frames from the last key frame, as the game does; `A` shows the stored pixels only.
- Playing runs at 10 frames per second (the viewer's own choice; the game's timing is not measured). The two loop rules are
  the hypotheses of [`../re/formats/lbx-images.md`](../re/formats/lbx-images.md) ("Frame advance"), not yet seen on screen.
- Translucent pictures (blend classes `0xF0..0xFF`) are approximated: the blend colour is mixed with the backdrop and the closest
  palette colour is taken (marked `translucent~`); the game's own metric is not known yet.
- Videos (`*.LBX` that start with the Smacker magic) are listed but not opened. Texts and sounds show as a hex dump until #54 adds views.

## Exit check: screen compositions (`--compose`)

A composition file lists the layers of one game screen in drawing order; the viewer draws them into a 640x480 canvas with the
same decoders the viewer uses and compares every pixel with a raw DOSBox capture (a 640x480 PNG; DOSBox Staging writes 6-bit
colours as `round(v*255/63)`, as the viewer does). No window is needed, so the check runs in tests and on the owner's PC.

```
palette 5                                 # font palette n of FONTS.LBX (entry n + 1)
layer MAINMENU.LBX:1                      # picture entry; its palette part is applied to the screen palette
layer MAINMENU.LBX:0:49                   # ... frame 49 composed from the key frame
layer MAINMENU.LBX:5:1@415,172            # ... frame 1 at x,y;  add "alone" to draw the stored pixels only
text font=1 colours=208,215 @492,433 "Version 1.31"      # style=N outline=I for outlined text
cursor 0 @320,240                         # mouse cursor n of the base palette entry
ignore 50,388,290,32                      # rectangle left out of the comparison
size 640 480                              # optional
```

Output: `<capture>: N of 307200 pixels equal, D differ, I ignored, U not covered by any layer`; exit code 0 when no pixel differs
(and some were compared), 1 otherwise, 2 for a bad command line. `--diff` writes a picture with the differing pixels in red, `--out`
the composition itself.

The two reference compositions of [`lbx-images.md`](../re/formats/lbx-images.md) are in
[`viewer-compositions/`](viewer-compositions/): **main menu 307,200 / 307,200 pixels equal** and **race selection 297,920 equal,
0 differ, 9,280 ignored** (the two shadowed description lines are game text and are not reproduced here). Verified 2026-12-13
with the 1.31 English install and raw captures of headless DOSBox Staging 0.83.1. The data-gated tests
(`tests/viewer/viewer_data_test.cpp`) repeat this when `MOO2_LBX_DIR`, `OPENMOO2_CAPTURE_MAINMENU` and `OPENMOO2_CAPTURE_RACESEL`
are set (owner's PC only, never on the runner VMs).

## Hooks for texts and sounds (issue #54)

`ViewerModel::register_provider(EntryViewProvider{name, accepts, create})` (header `openmoo2/viewer/model.hpp`): `accepts`
looks at an `EntryContext` (catalog, archive, index, bytes, guessed type), `create` returns an `EntryView` that draws into the
640x480 canvas and its palette (`draw`), takes keys (`on_key`, return true if used), time (`tick`) and gives the status text and
help lines. Providers registered later are asked first; the picture, palette and font views and the hex dump follow. Sounds
play through the audio layer, which the viewer may link (layer 6 > 4) once it exists.

## Tests

`tests/viewer/`: PNG reader and inflate, key mapping, loop rules, browsing model (navigation, views, hooks), compositions and
the compare mode end to end, the command line and the headless window loop (offscreen, no sound), all on synthetic data; the exit
check above is data-gated.
