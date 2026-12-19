# The game menu: saving, loading, the settings page, leaving a game

Status 2026-12-19 (issues #236, #233). The menu behind the GAME button of the 1.31 original with its three further pages, and
the load list of the main menu. Sources: headless DOSBox Staging captures of the English 1.31 install (2026-12-18 and 19),
the pictures of `GAME.LBX` and the program code. Marks: *verified* = seen in the running game, *file* = read from the data,
*static* = read from the code, *hypothesis*. No game texts here: texts are named by their number in the H strings.

## Opening and leaving (*verified*)

The GAME button of the galaxy map (or the key G; Escape does nothing there) opens the menu as a dialog over the map, with the map's palette (palette 0). With the
"animations" switch on, the panel slides out of the upper frame (below). Escape leaves from every page; so does a left click
beside the panel. A button is drawn pressed, with orange lettering, while it is held and acts on the release. Nothing is
highlighted under the pointer. A right click opens the help box of the place under the pointer (also beside the panel) and never closes
the menu; the remake has no help boxes yet.

The **right button** on an option of the settings page opens a help box for it (title and text from the help records); beside
the dialog it opens a help box about leaving it. Any click closes a help box. The box is the text box of the colony screens
(`TEXTBOX.LBX`, [`build-screen.md`](build-screen.md) "Boxes"): x 130, centred vertically, height = text block + 85, the text block
13 pixels a line + 8; title in font 4 at (20, 12) from the corner, text in font 2 from (20, 44), both left-aligned, body (18, 36, 14),
shade (0, 14, 0) in 6-bit values.

**The slide** (*static*): 14 steps; step n moves the panel by height x n / 100 (whole number), the last one to its place. The panel
hangs above its place by what is missing and only the part below the frame is drawn. It runs when the menu opens and backwards when
it closes to the map; going from page to page does not slide.

## Pictures of `GAME.LBX` (*file*; panels 279 x 378, over the map at (144, 25) *verified*)

| Entry | Size | What |
|---|---|---|
| 0 | 279 x 378 | main page: six button places, two dark volume bars |
| 1-6 | 91 x 28 (27) | its buttons, two frames (up, pressed): save, load, new game, quit, settings, return |
| 7 | 155 x 12 | a lit volume bar of ten segments, drawn cut to the volume |
| 8, 29, 30, 31 | 279 x 378 | settings page with the title and the switch column; they differ in where a line divides the list. 1.31 shows 29 (no line, *verified*) |
| 9 | 22 x 12 | the switch: off, on (blue); its line to the text belongs to it |
| 10 | 75 x 20 | the settings page's button, two frames |
| 11, 14 | 279 x 378 | load page, save page |
| 12, 13, 15 | 68 x 21 (22) | their buttons, two frames: load, cancel, save |
| 16-18 | small | mark of a save: one player, several at one computer, network or modem |
| 20-25 | | the load list of the main menu: panel, two buttons, three marks, in the main menu's palette 5 |
| 27, 28 | 91 x 28 | dimmed buttons for loading and a new game (shown in network games, *static*) |

No panel carries colours of its own. The German edition has the same pictures with English lettering. The load list of the main
menu lies over a full-screen picture (`MAINMENU.LBX` entry 21) and is centred on the screen.

## Places (offsets in the panel, *verified*)

| Part | Place |
|---|---|
| buttons of the main page | (40, 43), (147, 43), (40, 88), (147, 88), (40, 307), (151, 307) |
| volume bars (music, sounds) | x 62, y 194 and 216; a position 0..155 is shown by as many lit columns |
| option n (0..12) | switch (26, 41 + 17 n), text x 52 and 2 lower in font 2, letter spacing 1; the key in a second column 150 further right |
| button of the settings page | (97, 338) |
| buttons of the lists | load (37, 337), save (37, 338), cancel (171, 338) |
| slot n (1..10) | x 29, y 24 + 31 (n-1), clickable 198 x 25; name in font 2 at x 32 (save page 36); second line 14 lower in font 1: star date at x 32 (save page 34), file date 100 further right; mark at x 228, 12 lower |

List text has slot 0 = 0x56, body 0x5B, light 0x59; the slot used last is brighter (0x59, 0x7E, 0x5B). In the main menu: 0xFE / 0xFF,
brighter 0xFB / 0xFC.

## Keys (*verified*)

Main page: S, L, N, Q, O and Escape. Settings page: A, ALT + F1..F8 for the options that show a key. Load page: L, C. Save page: S,
C; while a name is typed all letters go to the name. Main menu: C, L, N, M, H, Q, Escape.

## Volumes

A click or drag on a bar sets position 0..155; volume = position x 100 / 155, and below 6 the sound is off (*static*). Opening the page
puts the bar at volume x 155 / 100. Letting the sound bar go plays sound 0x21 as a sample (*static*).

## The settings page

Thirteen switches, changed by a click on the line (*verified*). They are stored in the game's settings file, not taken from a loaded
save. The "meaning" column is *static* unless marked.

| # | Meaning | Default |
|---|---|---|
| 0 | the turn summary opens after a turn | on |
| 1 | wait for a click after the turn's movements | on |
| 2 | show the moves of other empires | off |
| 3 | help boxes open with an animation | off |
| 4 | a fleet panel opens with its ships chosen | on |
| 5 | animations: the menu's slide, the landing scene | on |
| 6 | a star with an own colony opens the colony at once | off |
| 7 | lines from stars that send their new ships elsewhere | on |
| 8 | events as news broadcast; off = a plain text box (settings byte +9) | on |
| 9 | endless build orders leave the list when something else is ordered | off |
| 10 | automatic saving | on |
| 11 | the turn summary opens for serious reports only (settings byte +0xC, [`turn-reports.md`](turn-reports.md) section 4) | off |
| 12 | ship initiative in battles (a rule of 1.31) | off |

## Saving and loading (*verified* unless marked)

Ten slots, files `SAVE1.GAM` to `SAVE10.GAM` in the game's folder; slot 10 is the automatic one. The second line shows the star date and
the file's date and time (month H 0xBE..0xC9). A file that cannot be read shows a fixed mark in both lines. A save without a name gets
H 0xCB with its number.

- **Load page:** a click on a used slot loads at once, without a question. The LOAD button loads the slot used last (nothing happens
  when there is none). An empty slot answers with a warning box (H 0xB2), a damaged one with H 0xB3, a network game with H 0xB4; the list
  stays open behind the box.
- **Save page:** a click on a slot starts typing its name behind the text shown there, also behind the text of an empty slot. The first
  backspace clears the whole old text. At most 30 characters and 200 pixels. Left, Right and Delete work, Home does not. Enter saves and
  closes the menu. Escape goes back to the main page without saving. The SAVE button saves the typed slot, else the slot used last.
- An empty slot whose text was not touched gets the name "ruler, race, number of colonies" (the word from H 0xBC / 0xBD), cut to 36
  characters.
- **There is no question before a save is overwritten.**

## Leaving a game (*verified*)

| Button | Question | Yes |
|---|---|---|
| new game | H 0xBA | the options screen of a new game; the running game is not saved |
| quit | H 0xBB | the game is written to slot 10, then the program ends |

Both use the question box over the page; N closes it (Escape did not). H 0xB9 is the message when saving is not allowed (*static*).

## Automatic saving

Before a turn ends whose star date x 10 is a multiple of 4, the state before the turn goes to slot 10 under a fixed name, when switch 10
is on ([`turn-sequence.md`](turn-sequence.md)). Only games of one player and at one computer.

**Main menu:** Continue loads slot 10 and is grey when that slot holds no game it can continue; Load is grey when no slot is used (*static*).

## Verification

`tests/app/game_menu_data_test.cpp` draws the pages with the same saves, file dates and steps and compares them with the captures pixel by
pixel (reference suite `ui-game-menu`).

**Not examined:** the greyed main menu without saves, the single steps of the slide, two further key routines of the map that ask
before saving or loading a numbered slot (H 0xCC, 0xCD).

## The help box (*verified*)

The text box of the colony screens (`TEXTBOX.LBX`, [`build-screen.md`](build-screen.md) "Boxes"): x 130, centred vertically,
height = text block + 85. The text block is 13 pixels a line + 8. Title in font 4 at (20, 12) from the box's corner, text in font 2
from (20, 44), both left-aligned, body (18, 36, 14), shade (0, 14, 0).
