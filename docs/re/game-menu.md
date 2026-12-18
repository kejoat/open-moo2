# The game menu, the settings dialog and the help boxes

Status 2026-12-18 (issue #233). How the 1.31 original draws its game menu and settings dialog, as far as the remake's added
screens need it. Sources: headless DOSBox Staging captures of the English 1.31 install and the pictures of `GAME.LBX`.
Marks: *verified* = seen in the running game (2026-12-18), *file* = read from the data. No game texts here.

## Opening and leaving (*verified*)

The GAME button of the galaxy map opens the menu as a dialog over the map, without a fade and with the map's palette
(palette 0). One of its buttons opens the settings dialog at the same place. Escape leaves either; so does a left click
beside the dialog (the settings are kept). A button is drawn pressed, with orange lettering, while it is held and acts on
the release. There is no highlight under the pointer.

The **right button** on an option opens a help box for it (title and text from the help records); beside the dialog it opens a
help box about leaving it. Any click closes a help box.

## Pictures of `GAME.LBX` (*file*; 279 x 378 panels drawn at (144, 25), *verified*)

| Entry | Size | What |
|---|---|---|
| 0 | 279 x 378 | the menu: six button places, two dark volume bars (the first at (62, 194), the second 22 lower) |
| 1-6 | 91 x 28 (27) | its buttons, two frames (up, pressed) |
| 7 | 155 x 12 | a lit volume bar of ten segments, drawn cut to the volume (*verified*: at (62, 194) in the panel) |
| 8, 29, 30, 31 | 279 x 378 | settings panels with the title and the switch column; they differ in where a line divides the list (29: no line) |
| 9 | 22 x 12 | the switch: off, on (blue); its line to the text belongs to it |
| 10 | 75 x 20 | the settings dialog's button, two frames, at (97, 338) in the panel |
| 11, 14, 20 | 279 x 378 | further panels (load and save) |
| 12, 13, 15, 21, 22 | 68 x 21 (22) | their buttons, two frames |
| 27, 28 | 91 x 28 | dimmed menu buttons: the same face, darker |

None of the panels carries colours of its own: they belong to palette 0. The German edition has the same pictures with
English lettering.

## The settings dialog (*verified*)

Panel (144, 25); rows 17 apart; the switch of row n at panel (26, 41 + 17 n), the text at panel x 52 in font 2 with a letter
spacing of 1 (the font's own is 2). Text colours in 6-bit values: body (63, 34, 0); outline on all sides black, around the
shade pixels (15, 5, 0). A hot key stands in a second column.

## The help box (*verified*)

The text box of the colony screens (`TEXTBOX.LBX`, [`build-screen.md`](build-screen.md) "Boxes"): x 130, centred vertically,
height = text block + 85. The text block is 13 pixels a line + 8. Title in font 4 at (20, 12) from the box's corner, text in font 2
from (20, 44), both left-aligned, body (18, 36, 14), shade (0, 14, 0).
