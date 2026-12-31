# Mouse pointer (issue #84)

Status 2026-12-15. Own words, own names; no game data. *Verified* = observed in the running original (DOSBox Staging
0.83.1 headless, 1.31 English install, 2026-12-15); *static* = read from the 1.31 EXE (Ghidra); *hypothesis* = guess.
Code: `src/ui/pointer.*`, `ui::Screen::pointer_cursor`, app main loop. Format of the images:
[`formats/lbx-palettes.md`](formats/lbx-palettes.md) (20 images of 24 x 24 per palette entry of the font archive).

## How the original shows the pointer

- **The game never uses the DOS mouse driver's own cursor.** It reads the mouse position from the driver and draws one
  of the 20 images itself. The images come from the palette entry the current screen loaded (`palette_load` keeps a
  pointer to entry + 0x400), so every screen's pointer uses that screen's palette indices (*verified* with the pictures of the main menu and the map, below).
- **Position (verified):** the image's top-left pixel sits on the mouse position, **at an odd column on the even one to the left of
  it** (177 -> 176; rows are not rounded; *verified* 2026-12-24 with 14 places on two screens, #1018), for all of the 20 images; which point of it
  counts for a click is another matter ("Which point counts"). Only the picture is rounded: the position in memory stays odd, and a click counts there
  (PLANETS, columns 91 to 154: a click at 91 opens the list, one at 90 does not). The galaxy map with the mouse at (98, 374): all 576 pixels of the 24 x 24 box equal
  "image 0 through palette 0 where the image index is not 0, the frame behind it elsewhere".
- **Transparency (verified):** image index 0 is transparent; every other index is written as the palette colour.
- **Clipping (verified):** only the part inside the 640 x 480 screen is drawn (width = min(24, 640 - x), height =
  min(24, 480 - y)); with the mouse at (626, 463) exactly 14 x 17 = 238 pixels matched. The driver range keeps the
  position inside the screen, so the original never draws at negative positions.
- **Overlay, not part of the picture (static):** the frame is composed in a clean
  buffer, a copy of it receives the pointer and goes to the screen; the pointer is never stored in the picture. The
  remake draws it on the presented canvas after the screen picture, so `--snap` stays pointer-free.
- Start position (static): the centre of the screen, (320, 240).

## The pictures of each screen

*Read* 2026-12-27 (every call of `palette_load` and of 0x12E1E0, 1.31 English) and *verified* the same day for the screens marked "live": the 576
bytes at `mouse_cursor_images` in the running game were compared with the player's files (#1752).

| Screen | Pictures of the pointer |
|---|---|
| galaxy map and the boxes over it (live) | palette 0 |
| colony screen, build screen, colonies list (live), landing | palette 1 |
| battle | palette 3 |
| ship design | palette 4 (number 1 as in palette 0) |
| main menu, load screen | palette 5 |
| planets list (live) | palette 6 |
| fleets (live), leaders (live) | palette 8 (number 1 as in palette 0) |
| new game, race selection | palette 9 |
| hot seat and the screens of a game with several people | palette 11 |
| score, hall of fame | palette 12 |

Eight screens have a picture of 24 x 24 of their own, the one that also carries the screen's colours; 0x12E1E0 writes it over number 1 of the palette's
pictures: race relations `RACES.LBX` 4 (live), information `INFO.LBX` 1 (live), council `COUNCIL.LBX` 0, news `EVENTS.LBX` 0, the room of the invaders
`ANTAROOM.LBX` 0, laboratory `SCIENCE.LBX` 0, the choice of a research field before the scientist `TECHSEL.LBX` 13, audience `DIPLOMAT.LBX` 0 to 12 by race. The pointer
in recorded pictures of the news, the laboratory and that choice equals them in every pixel (*verified* 2026-12-27; council, room and audience are *read*). The race report loads nothing and keeps the pointer of the race
relations. In all of them it is the same steel blue pointer; that of the hall of fame differs most.

The remake: `ui::pointer_of_palette` and `ui::pointer_of_picture`. A screen that sets its palette also has to set these pictures, or those of the
screen before are drawn in its colours.

## Which image where: the mouse-field tables

A screen registers a **table of mouse fields** with a routine that takes (table pointer, record count); all screens
call it (124 call sites, 24 distinct static tables; 3 callers build the table at run time). Record, 12 bytes:

| Offset | Size | Content |
|---|---|---|
| 0 | u16 | **cursor number**: 1..20 = image number - 1 of the palette entry, 0 = no pointer drawn |
| 2 | s16 | **the point of the picture that counts**, right and down from the mouse position: 0 = the corner, 12 = the middle. 0 in all 24 static tables (*file*, 2026-12-25), 12 only in the battle's |
| 4, 6, 8, 10 | s16 | x1, y1, x2, y2 inclusive screen rectangle |

After every mouse move the routine at 0x123ea7 (own name `mouse_field_hit_test`) walks the table and keeps the **last**
record that contains the position; the cursor number of that record is the pointer to draw (verified in memory:
a table of one whole-screen record `1, 0, 0, 0, 639, 479` on the main menu, the galaxy map, the planet list and the star
popup of the galaxy map; static: the field test and the drawing of a battle add the word at +2 to both coordinates). No field hit = cursor number 0 = no pointer.

State variables (data object, own names; DOSBox linear = VA + 0x21E000 on 1.31 English, verified):
`pointer_x` s16 0x1b3a38, `pointer_y` s16 0x1b3a36, `mouse_cursor_number` s16 0x1b3a3c, `mouse_field_table` ptr 0x1b1204,
`mouse_field_count` s16 0x1b1224, `mouse_cursor_images` ptr 0x1b3900.

### Static tables (VA, records as `cursor number: rectangle`)

| Table | Content | Used by (code addresses of the callers) |
|---|---|---|
| 0x174f00 | 1: whole screen | the default of nearly every screen (54 callers: main menu, galaxy map, lists, popups, ...) |
| 0x174f82 | 1: whole screen | race selection (0x5d03c) |
| 0x174f0c | **20 (blank image)**: whole screen | ship design (0x6b9b2), colony screen (0xc097a, 0xc0abc): pointer hidden |
| 0x174f4a, 0x178164, 0x178178, 0x178cb0, 0x178e62, 0x178ea8, 0x178ebc, 0x17a8c0, 0x17c49a, 0x17c522 | 0: whole screen (or empty) | start-up and intro sequences, clip playback, turn end, text-only moments; the start-up default |
| 0x179fe8, 0x17a018, 0x17a048 | 2 whole screen; 17 / 18 / 16 in one box (15,52)-(319,233); 17 or 1 in (447,383)-(517,405); 1 in (345,428)-(625,458) | the fleets screen while RELOCATE asks for the start, the goal, and F5 for the goal of all (callers 0x73980-0x75180) |
| 0x17a175 | 6 in (22,22)-(526,420) (the galaxy map window), 1 on the frame strips around it | the map while a zoom is chosen (caller 0x86188) |
| 0x17a1b1 | 2 whole screen, 18 in the map window | the map while F4 asks for the new goal (caller 0x825a8) |
| 0x17a208 | 18 whole screen, 1 on the frame strips | the map while F9 measures (caller 0x8ab6d) |
| 0x17a28c | 19: whole screen | the leaders screen while a leader is to be picked (callers 0x92d72-0x94c1d) |
| 0x17a765 | 18 in (199,324)-(465,472), 16 in (476,10)-(632,306) and (10,10)-(188,471), 1 elsewhere | build screen with a picked queue slot (0xb1458): set, but the captures show the normal pointer (*verified* 2026-12-19, #253) |
| 0x17a795, 0x17a7a1 | 16 / 17 whole screen | build screen (0xb2542): 16 in the REPEAT BUILD mode, 17 in the DESIGN mode (*verified* 2026-12-19, #253) |
| 0x17caf4 | 1 (a 1-pixel box) | the built-in fallback pointer of the start-up code |

**What the numbers mean** (*file*: the 13 palette entries drawn side by side, 2026-12-24; the uses: the tables above and, where named, *verified* in the running game). The entries do **not** all carry the same
shapes: palettes 0, 4, 5, 11 and 12 do, the others differ in some images, and palette 3 (battles) is another set.

| Number | Palettes 0, 4, 5, 11, 12 | Used |
|---|---|---|
| 1 | the normal pointer | nearly everywhere (*verified*) |
| 2 | a red "no" sign | outside the map while a star is asked for: F4 on the map, RELOCATE on the fleets screen (*verified* 2026-12-24) |
| 6 | empty | **over the map while a zoom is chosen: there is no pointer then**, only the frame; over the panel it is 1 (*verified* 2026-12-24) |
| 7 .. 10 | a small clock, its hands in four places | a turn that starts by itself; a save being read or written (*verified* 2026-12-30, "The clock") |
| 16 | a question (what); in palette 8 "all to" | REPEAT BUILD (*verified* 2026-12-19); F5 on the fleets screen (*verified* 2026-12-24) |
| 17, 18 | from, to; 17 in palettes 1, 9 and 10: which ship | F9 on the map and RELOCATE (17 *verified* 2026-12-24, 18 with F4 and F9 2026-12-19); 17 also DESIGN in the build screen (*verified* 2026-12-19) |
| 19 | a question (who) | the leaders screen while a leader is to be picked (*verified*, [`leaders-screen.md`](leaders-screen.md)) |
| 20 | empty | ship design and colony screen while something else hangs at the pointer |
| 3, 4, 5, 11 .. 15 | clock face, two arrows, two squares, crosshair, two questions | in no table of these screens |

In palette 3 the numbers are the battle's: 3 a marine (boarding), 4 .. 11 the way a ship would turn to a cell it can reach (its facing of 16 / 2 + 4), 12 a target, 13 and 14 the scanner over a ship and over nothing, 2 a cell out
of reach, 15 .. 18 the clock (0x46F42, *static* here; the pictures of battles: [`tactical-combat-screen.md`](tactical-combat-screen.md)). Palette 2 has only 1 and, as 2, the question "who".

## Verified in the running original (2026-12-15, headless instance, English 1.31)

| Screen | Pointer | Table |
|---|---|---|
| main menu (palette 5) | number 1 at the mouse position (226 of 226 pixels, earlier check) | one whole-screen record |
| galaxy map (palette 0), planet list, star popup | number 1 everywhere | one whole-screen record |
| galaxy map, mouse at (98,374), (626,463) | top-left on the mouse, clipped at the edge | pixel comparison with the palette image |

The other numbers: table "What the numbers mean".

## The clock

*Verified* 2026-12-30 (#2477; English 1.31, headless DOSBox; the counter at 0x194324, the pointer number and the pixels at the pointer were read while the game ran: a late
game of 41 colonies, a new game, and both saving and a turn once more on a PC slowed down to a thirteenth).

- **One counter for the whole run of the program**, 0 to 15. Each use (0x8F855) shows picture 7 + counter / 4 and moves the counter by one, so the picture changes with every
  fourth use: 7, 8, 9, 10 and again. **It does not move while one wait lasts.**
- **A turn that the player ends with TURN has no clock.** The pointer stays the hand however long the turn takes, also while the mouse moves.
- **A turn that starts by itself has it** ("wait after every turn" off and a quiet turn, 0x8AD82): from the box with the date on, over all such turns, until one waits for the
  player. One step for each such turn.
- **A save read or written** makes one step, too. The pointer is drawn anew only when the mouse moves, so a hand that rests stays a hand; whoever moves the mouse meanwhile sees the
  clock (0.02 s while reading, 0.05 s while writing on the slowed PC). Writing puts the pointer of before back. The automatic save of every fourth turn counts as well.
- **Which pictures** (*read* in the font file, 2026-12-30, #2506): of the 13 palette entries only number 2 has empty pictures under the numbers 7 to 10, so a clock over a screen with that palette would be invisible.
  The entries 0, 1 and 4 to 12 have the clock of entry 0; entry 3 (battles) has it at 15 to 18.

The remake (`app::PointerClock`, one for the program's run):

- **Classic** as the original: the clock over the note between two turns and the map behind it, none in a turn ended by hand. While a game is read it shows when the mouse was moving
  right before. Writing takes less than one picture here, so it only moves the counter.
- **Remake** the same where the game's own pointer is on, and unlike the original also in a turn that the player ends, once it takes longer than half a second (#2506,
  [`../design/turn-moments.md`](../design/turn-moments.md) "The sign"): one step each time the sign comes. The system's pointer becomes the system's own waiting pointer there and stays as it is
  elsewhere; a set of pointers shows its own waiting picture wherever the original's shows the clock.
- **Loading out of a battle** exists only in the Remake (the original has no menu there): the pointer then takes the clock of the battle's own pictures, 15 to 18.

## Which point counts

The picture always hangs with its corner at the mouse position. What a click hits is that corner on every screen but one: the table of a battle, built at run time
(0x46F42), has 12 at +2 for every picture except number 1, so there the **middle** of the 24 x 24 picture counts (*verified* in play, #252, #615; own ships and boxes show number 1, whose
corner counts).

The remake asks for the pointer the player sees (#1091): `ScreenStack::set_system_pointer` tells every screen whether the system draws it. The tip of the system's arrow is the mouse
position, so in a battle its own point counts then; `TacticalScreen::hot` is the one place that knows. No other screen needs it: there the corner and the tip are the same place. That holds
at every size of the window, because a screen gets positions in pixels of its picture, and also for an enlarged system pointer, whose tip stays where it is.

## The remake

- `ui::draw_pointer(canvas, images, number, at)` draws image `number - 1` with the rules above; `Surface` carries the
  pointer images of the screen's palette (set in `draw`, like the palette); `Screen::pointer_cursor(pos)` returns the
  cursor number (default 1; the galaxy map keeps the default); the app draws the pointer after the screen picture, at
  mouse + the screen's offset in the canvas, once the mouse has been seen, and hides the system pointer meanwhile.
- `--snap-pointer` adds the pointer to `--snap` / `--snap-at` pictures at the last (scripted) mouse position, so a
  headless run can be compared with a capture of the original (docs/tools/input-script.md, #107).
- `ui::original_pointer_place` gives the even column; Classic draws the pointer there, the Remake where the mouse is (#1018).
- **Classic** shows the original's pointer, **Modern** the system pointer; `--pointer original|system` overrides
  either (in Modern the original pointer also moves over the bars). These pictures always come from the player's data.
- The Remake can show pointers of its own instead, one set for each race, or the player's (#2426, #2440):
  [`../design/mouse-pointers.md`](../design/mouse-pointers.md). They go by the same numbers.

### The size of the pointer (#2425, Remake only)

`pointer_size` (percent, 50 to 200; Classic always has 100, `effective_comfort_settings`) counts for every kind; here the first two, the sets of the races:
[`../design/mouse-pointers.md`](../design/mouse-pointers.md) "Who draws it":

- **The original's pictures** are laid over the picture in the chosen size: `app::lay_pointer` with sharp edges in a wide window and over painted scenes, `ui::draw_pointer` with whole
  dots where the canvas is 640x480. Smaller than 100 the clock keeps there the rows and columns with the rarest colours, or its hands of one dot would go (#2602). The dot that clicks stays: the corner on every screen, the middle in a battle (`Screen::pointer_hot`).
- **The system's arrow** cannot be enlarged with SDL: its default cursor has one size. The window gets a cursor picture of our own, a plain white arrow with a
  black edge (`ui::plain_arrow`), through `platform::Window::set_pointer_picture`. The system moves that one, too, so there is no delay. Its base is the size the player has chosen in Windows
  (or `XCURSOR_SIZE`), times the scale of the monitor; at most 256 pixels.
- **100 is one and a half times that base** (#2619, 2026-12-31; until then nothing was set at 100 and the player kept the arrow of their system, much smaller than all other pointers). At 5120x2160 and a
  scale of 150 % the arrow itself is 47 pixels high, a drawn hand about 58 and the original's 76; the system's own is about 30. So an arrow theme of the player's desktop is not seen over the Remake's window.
  Classic with `pointer = system` keeps the system's own.
- **Not enlarged:** the system's own waiting pointer (`Window::show_wait_pointer`) and the arrow over the import screen.
- **Limits:** whose system pointer is larger than 256 pixels already gets one of that size for every value from 100 on. A run without a screen counts with an arrow of 32, so its tooltips stand at the same
  place on every PC. On X11 `libXcursor` is asked for its size, which
  counts real pixels and is not scaled again; without that library `XCURSOR_SIZE` counts (from its documentation, not tried). On Wayland the desktop may have a size of its own that only its
  settings know; we read `XCURSOR_SIZE` alone, so there our arrow can start from a smaller size than the system's.
- The races screen draws the question at the pointer itself and does so in the chosen size; spies and colonists that hang at the pointer are no pointers and keep theirs.
  So does the small arrow of 5 x 5 dots that belongs to the colonists carried on the list of colonies: they stand right beside it.
- Tooltips begin right below a pointer that the system moves, never less than 14 rows below its tip (`Window::pointer_units` counts for screens with several pixels in each unit: tested as a sum, not seen on such a screen); under the original's lower by what its 24 rows grow (`ui::pointer_gap`). The import screen of the first start, before there are settings, has the system's arrow.
- New designs (#2426): a picture with a point that clicks goes to `set_pointer_picture`; `app::PointerSize` decides when it has to be made anew.
