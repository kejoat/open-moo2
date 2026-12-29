# The game menu: saving, loading, the settings page, leaving a game

Status 2026-12-19 (issues #236, #233). The menu behind the GAME button of the 1.31 original with its three further pages, and
the load list of the main menu. Sources: headless DOSBox Staging captures of the English 1.31 install (2026-12-18 and 19),
the pictures of `GAME.LBX` and the program code. Marks: *verified* = seen in the running game, *file* = read from the data,
*static* = read from the code, *hypothesis*. No game texts here: texts are named by their number in the H strings.

## Opening and leaving (*verified*)

The GAME button of the galaxy map (or the key G; Escape does nothing there) opens the menu as a dialog over the map, with the
map's palette (palette 0). With the "animations" switch on, the panel slides out of the upper frame (below). Escape leaves
from every page; so does a left click beside the panel. A button is drawn pressed, with orange lettering, while it is held and acts on the release. Nothing is
highlighted under the pointer.

## The help box (*verified*)

The **right button** on an option or a button opens its help box; beside the panel, on every page, the one about leaving the menu; it
never closes the menu. Areas, records and the look of the box: [`help-areas.md`](help-areas.md).

## The slide (*verified* 2026-12-24, every place of the panel recorded while the menu opened and closed)

14 steps; step n moves the panel by height x n / 100 (whole number), the last one to its place: y -354, -347, -336, -321, -303, -281, -255, -225, -191, -154, -113, -68, -19, 25. The panel
hangs above its place by what is missing and only the part below the frame is drawn. It runs when the menu opens and backwards when
it closes to the map (18, 11, 0, -15 .. -369); going from page to page does not slide (*static*).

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
C; while a name is typed all letters go to the name. Main menu: C, L, N, M, H, Q, Escape; C and L have no field and no sound while their line is grey (*verified* 2026-12-28).

## Volumes

A click or drag on a bar sets position 0..155; volume = position x 100 / 155 (whole number), and below 6 it is off and stored as 0 (*verified* 2026-12-24 for both bars: positions 0, 8
and 9 give off and 0, position 10 on and 6, 77 gives 49, 154 gives 99). Music that was off starts again with a track of the everyday screens. Opening the page
puts the bar at volume x 155 / 100. Letting the sound bar go plays sound 0x21 as a sample, not when it is off (*verified*).
**A bar is a field like the buttons** (*verified* 2026-12-28, 1.31 English, headless, both values read at every step): it follows the held pointer only while that is on it and keeps its value off it; reached with the
button held from beside or from the other bar it follows as well. Let go beside the panel the menu closes, on SETTINGS its page opens, on RETURN the game goes on, wherever the button went down.

## The settings page

Thirteen switches, changed by a click on the line (*verified*). They are stored in the game's settings file, not taken from a loaded
save. The "meaning" column is *static* unless marked.

| # | Meaning | Default |
|---|---|---|
| 0 | the turn summary opens after a turn | on |
| 1 | wait for a click after the turn's movements | on |
| 2 | show the moves of other empires: **without effect**, nothing reads the byte (below) | off |
| 3 | the star system box and the fleet box over the map grow when they open (0x70875, 0x83669, 0x8a6c2; the help boxes never do) | off |
| 4 | a fleet panel opens with its ships chosen | on |
| 5 | animations: the menu's slide, the landing scene, the pictures of the audience, the council and the news ("Animations" below) | on |
| 6 | a star with an own colony opens the colony at once | off |
| 7 | lines from stars that send their new ships elsewhere | on |
| 8 | events as news broadcast; off = a plain text box (settings byte +9) | on |
| 9 | endless build orders leave the list when something else is ordered | off |
| 10 | automatic saving | on |
| 11 | the turn summary opens for serious reports only (settings byte +0xC, [`turn-reports.md`](turn-reports.md) section 4) | off |
| 12 | ship initiative in battles (a rule of 1.31) | off |

### The switches

The switches are 13 bytes of the settings block at 0x191BDC (block offset 0x2E of the settings file): switch 0 and 1 at +0 and +1, switch 2 .. 12
at +3 .. +0xD; +2 is the option for random events of a new game. Compared in the running game 2026-12-19 (1.31 EN, headless, #259),
each with the switch on and off:

| # | On | Off |
|---|---|---|
| 1 | one turn per click | turns follow each other ("Turns without waiting") |
| 2 | nothing: the byte is only read by the page itself, by the defaults and by a function key of the map (*static*) | the same |
| 3 | a frame grows to the box ("Growing boxes") | the box is there at once |
| 4 | the fleet panel opens with the ships chosen | with none chosen |
| 5 | "Animations" | still pictures |
| 6 | a click on a star opens the colony the player looked at last there, else the first one in orbit order (no outpost); the star keeps the orbit per empire (star +0x17; not written by a colony opened from the colonies list, *verified* 2026-12-23) | the star box |
| 7 | [`galaxy-map.md`](galaxy-map.md) "Relocation lines" | no such lines |
| 8 | the studio ([`turn-reports.md`](turn-reports.md) section 2) | a titled box per story; the random draw for the opening line is left out, too |
| 9 | OK in the build screen deletes endless orders that stand before another one | it asks first |

With switch 6, an orbit that was noted is only checked for its owner: an outpost that took the place of a lost colony gives the
notice about an outpost instead of a screen (*static*). A new game that starts with the switch on notes the home colony.

### Turns without waiting (*verified* 2026-12-19)

With switch 1 off a turn after which nothing is to be seen is followed by the next one. Between them a small box (H 0xE9, font 3, in the colours of
the player's empire) tells the empire's name and the new stardate, with the TURN button drawn pressed (`BUFFER0.LBX` 12 at
(544, 441)). The run stops at

- any report, question or box of the turn,
- the mark "something to look at" of the player (byte per empire at 0x1A3124, in the save 0x31FC9 + empire),
- a fleet of another empire whose star (the one it orbits or flies to) holds a colony of the player,
- a key or a mouse button.

Seen: 3500.2 to 3500.7 without a click; the remake with another game 3500.2 to 3501.2, then a leader's offer stopped it.

### Growing boxes (*verified* 2026-12-19 and 12-20)

With switch 3 on, the star box and the fleet panel (not the help boxes) start as a frame at the star's place or at the fleet icon (+3, +3): ten
steps in which the far corner runs to the box's place and the size goes up by a tenth each, then the frame around the box's place, then the box. The
frame is 3 pixels thick, its colours 14, 16 .. 28 wander up and down at random ("crackle"); the draws come from the game's generator, which is put
back afterwards, so the game does not change. All eleven steps of a star box and of a fleet panel are equal pixel for pixel (2026-12-20, #235; recorded
while they ran, 234 pictures of 53 openings). The whole growth takes about 0.15 to 0.2 s: one step per screen refresh. The fleet panel does not
grow again after an order: it changes in its place, from one picture to the next (*verified* 2026-12-26, recorded). A star box that is replaced by a click on another star goes away and the new one grows (seen in the same recording). While the frame grows the map shows only the frame's picture of the TURN button (three pixels at (544, 443); done in the remake, #235).

### Windows that move the map (*verified* 2026-12-24 and 2026-12-26 for the tax box and the offer of a leader, the others read in the code)

Some windows belong to a star, and one routine opens them all over the map (0xC702E): the **tax box** (the star of the home world), the **offer of a leader** after a turn,
the notice of a **new level** of a leader (his post, else the home world), the **report of an arrival**, the **choice of a planet** for a colony or outpost ship, the
**choice of the target** of an attack, the window of a **beaten colony** (not while bombs fall) and the **demand of the monster**. When the map is zoomed in, it jumps so that the star comes to the
middle, as far as the galaxy reaches (0x8238B):

- the star is in sight (0x8A188): always, also with the growing boxes off;
- it is not: only with them on (switch 3, byte 0x191BE0) and only for the first such window (word 0x17B1C2 < 1; 0x17B1C4 says that the window lies over the map).

The window then grows out of the star when switch 3 is on. **Nothing moves the map back.** The three starfields follow by one, two and four times the way. The leader's star has nothing to do with
him: the routine takes the number of a colony (the capital, else a drawn one) for the number of a planet. A click on a star, a fleet or the freighters does not move the map
(*verified*). The box of a star opens elsewhere and only grows. The offer was watched on 2026-12-29 ten times ([`leaders-screen.md`](leaders-screen.md) "The star of the offer after a turn", #2277).

Classic does all this (`open_at_star` in `src/app/src/settings_effects.cpp`), the lot of an empire without a capitol included (#2277); `fix.ui.map_stays` (on in "Recommended", #818) leaves the map where it is. The
Remake has its own camera and never moves it.

### Animations (*verified* 2026-12-19 unless marked)

With switch 5 off:

- **Audience:** no entrance; room and hologram stand on their first picture, text and menu are there at once (0 pixels differ).
- **Council:** the chamber stands on its first picture; the heads and banners still move (*static*). In the ceremony the congratulating figures are
  **not shown at all**, only their words (0 pixels differ).
- **News studio:** it stands on its first picture (0 pixels differ). The invaders' room does the same (*static*, 0x14BFD).
- **The menu's slide and the landing scene** are left out.
- The scientist with a finished research field stands still, without the opening and closing (*static*); the remake has no such screen.

## Saving and loading (*verified* unless marked)

Ten slots, files `SAVE1.GAM` to `SAVE10.GAM` in the game's folder; slot 10 is the automatic one. The second line shows the star date (with a point
in German too, unlike the map's comma; German capture) and
the file's date and time (month H 0xBE..0xC9). A file that cannot be read shows a fixed mark in both lines. A save without a name gets
H 0xCB with its number.

- **Load page:** a click on a used slot loads at once, without a question. The LOAD button loads the slot used last (nothing happens
  when there is none). An empty slot answers with a warning box (H 0xB2), a damaged one with H 0xB3, a network game with H 0xB4; the list
  stays open behind the box.
- **Save page:** a click on a slot starts typing its name behind the text shown there, also behind the text of an empty slot. The first
  backspace clears the whole old text. At most 30 characters and 200 pixels. Left, Right and Delete work, Home does not. Enter saves and
  closes the menu. Escape goes back to the main page without saving. The SAVE button saves the typed slot, else the slot used last.
  So a name typed into an empty slot is saved with that text in front of it (*verified* again 2026-12-23, three saves). Classic does the same; the
  *Remake* starts an empty slot with an empty line (#453).
- **A slot with a damaged file** (*verified* 2026-12-24: files of zeros, with a wrong format number, empty) is written over without a word. Its name
  field starts with the mark for damaged files, and the new save keeps that mark as its name, typed letters behind it, although it is sound. Classic does
  the same; the *Remake* starts with an empty line (#597).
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

**Main menu:** Continue loads slot 10 and is grey when that slot holds no game it can continue; Load is grey when no slot is used
(*static*; both grey without any save: *verified*).

## Verification

`tests/app/game_menu_data_test.cpp` draws the pages with the same saves, file dates and steps and compares them with the captures pixel by
pixel (reference suite `ui-game-menu`).

## Two keys of the map for the slot used last (*verified* 2026-12-24)

On the map **Alt + F10** asks whether to save into the slot used last and **Alt + F9** whether to load it (0x80715, 0x807A6; H 0xCC and 0xCD in the question box, with the slot's number
and the name of its save in quotation marks). The number counts from 0, so slot 1 is "0": a slip of the original. Y saves or loads at once, N leaves everything as it was. The slot is
the byte 0x191BF1 (settings +0x15; after a load from the main menu it was that slot); both keys do nothing while it is out of 0 to 9 (*static*). A network or modem game gets H 0x20 instead of the load
(*static*). A save keeps the name of the slot, a file that is missing or cannot be read is called an empty slot (0x11C83, *static*). Classic does the same
(`app::ask_about_last_slot`, #951). The Remake has no such keys: F5 and F9 save and load at once there.
