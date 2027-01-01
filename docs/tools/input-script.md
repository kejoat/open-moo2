# Scripted input and timed screenshots (headless tests)

For test runs of `openmoo2` that must press keys and click without a human, or take a picture at a given moment
(#99). Both options need `--headless`; they are test features and never part of a normal run.

```
openmoo2 --headless --mute --skip-intro --load SAVE1.GAM --data DIR \
         --input-script nav.txt --snap-at 30 after-click.png --snap-at 60 after-back.png
```

- `--input-script FILE`: events at fixed ticks (format below). They enter the screen stack through the same
  `InputEvent` path as translated SDL events, so a screen cannot tell them from real input. Mouse positions are screen
  pixels of the 640x480 screen (the same on every window size and in Classic and Modern).
- `--snap-at TICK PATH` (repeatable): write the 640x480 screen as PNG after the frame of that tick was drawn.
  `--snap PATH` still writes the final picture.
- `--snap-pointer` (with `--snap` / `--snap-at`, #107): the pictures also show the original's mouse pointer, drawn at
  the last mouse position (scripted `click` / `move`, or a real mouse) with the cursor image the screen picks, exactly
  as the Classic pointer is drawn on the presented frame. Without it the pictures stay pointer-free, since the original
  keeps the pointer out of the screen picture. In the Remake they show the pointer that `--pointer` names, in the
  size it has there (#2818), and so does `--window-shot`; without `--pointer` that is the system's own arrow, which is never in them (#2855). It needs the screen to have pointer images (a screen with the player's
  palette data; the data-free test picture has none) and no pointer is drawn before the first mouse event. It works in
  Modern too (the picture is the 640x480 screen either way).
- `--canvas-width N` (#164, Modern only; even, 640 or more): the picture is N columns wide, as in a widescreen window
  ([`../design/widescreen.md`](../design/widescreen.md)). Snapshots are then N x 480 pictures of everything the window
  shows (the wide map, or a 640x480 screen with the star field beside it), and **script positions are pixels of that
  picture**: on a 640x480 screen add (N - 640) / 2 to its own x. With `--canvas-height M` (#438; 480 or more) the picture has M
  rows; a screen that cannot use them stands in the middle: add (M - 480) / 2 to its y. `--canvas-width window` takes the size from
  `--window WxH` and the widescreen setting (e.g. 960x540 for 1920x1080) instead; a run without a visible window takes any size, however
  small its (invisible) screen is (#625). Without the option everything stays at
  640x480, whatever the setting says.
- `--real-time` (#2408): the ticks come from the real clock and the pictures go through the graphics card, in a window that is never shown. Not reproducible, only for
  measuring ([`../design/even-pictures.md`](../design/even-pictures.md)); it takes no `--snap-at` and no `--window-shot`. A tick of the script is then a tick of the clock. `--refresh N` counts on a monitor with N pictures a second instead of the one there is.
- A tick is the number of the main-loop frame (0 = the first). A headless run takes exactly one screen-clock tick per
  frame, so a run is reproducible (no real time involved). Within a tick the events run in file order, before the
  tick and the drawing of that frame.
- Without `--frames`, a scripted run ends one frame after its last event or screenshot; with `--frames N` it ends
  after N frames. A run that ends earlier (a screen quits, e.g. Escape on the test picture) skips the screenshots
  after that point. Exit code 1 and a message if the script or a screenshot file cannot be used; exit code 2 for an
  invalid command line.

## Script format

One command per line, `#` starts a comment, blank lines are ignored.

| Line | Meaning |
|---|---|
| `at <tick> key <name>` | key press; `<name>`: `escape enter backspace tab space left right up down page_up page_down home end delete`, `f1`..`f12`, a lower-case letter, a digit, `+`, `-`, `<`, `>`, `,`, `.`, `/`, `ä` `ö` `ü` `ß` (the German keys, in UTF-8); prefix `shift+` `ctrl+` `alt+` allowed. In the Remake `enter` and `space` do nothing in the first 20 ticks of a window ([`play-without-mouse.md`](../design/play-without-mouse.md)) |
| `at <tick> key <pad key>` | a key of the number pad (#810): `pad_0` .. `pad_9`, `pad_point`, `pad_enter`, `pad_plus`, `pad_minus`, `pad_divide`, `pad_multiply`; the same prefixes. It goes in as an event of SDL, through the code a real press takes, and so counts one tick later |
| `at <tick> text <characters>` | characters for the open text field, as the system's keyboard makes them in any language (#874): UTF-8 without blanks, or one by its number, `U+0023` (`#` starts a comment, `U+0020` is the blank). An event of SDL too, so one tick later; without an open field nothing happens. `key` lines go to a field as before, also `ctrl+a`, `ctrl+c`, `ctrl+v` (#1459): a headless run has a clipboard of its own |
| `at <tick> numlock on`, `at <tick> numlock off` | Num Lock for the pad keys on the lines below (at the start: on) |
| `at <tick> shift on`, `at <tick> shift off` | holds Shift down or lets it go (at the start: off), for buttons that show their second use: RUN on the map, FILL in the ship design (#1053). Keys take the prefix `shift+` as before |
| `at <tick> ctrl on`, `at <tick> ctrl off` | the same for Ctrl, for `window_click`: with it the left button is the right one in the Remake (#1601) |
| `at <tick> click <x> <y> [button]` | mouse move, press and release at the pixel; `x` 0..639 (up to N - 1 with `--canvas-width N`), `y` 0..479 (up to M - 1 with `--canvas-height M`); button `left` (default), `right`, `middle` |
| `at <tick> press <x> <y> [button]`, `at <tick> release <x> <y> [button]` | mouse move and press / move and release: a button held for some ticks (drawn pressed), a drag (with `move` in between) |
| `at <tick> move <x> <y>` | move the mouse only (hover) |
| `at <tick> wheel <x> <y> <rows>` | mouse wheel at the pixel (#197): positive rows scroll up, negative down, -100..100 rows, not 0 |
| `at <tick> window_click <x> <y>` | a click with the left button at a pixel of the window, whatever size the picture has there (#454): for screens that change their size under the pointer. It goes in as events of SDL, so it counts one tick later |
| `at <tick> close` | close the program's window as the player does (#576), see below |
| `at <tick> minimise on\|off` | the window counts as minimised, or no longer: no picture is worked out then (#1852). Only in runs without a visible window |
| `at <tick> window <w> <h>` | another size of the window (320x240 or more), as if the player dragged its edge (#625). Only in runs without a visible window; the picture follows with `--canvas-width window`, and later positions are pixels of the new picture |

**`close`** runs the same code as a click on the window's X: the running game is saved in slot 10 (`SAVE10.omsave`, Classic `SAVE10.GAM`; with
`--auto-save-dir` there) and the program ends with exit code 0; what stands behind it in the script and later screenshots are left out. From the
main menu nothing is saved. When slot 10 cannot be written the game goes to the second place `CLOSED` (#603,
[`../design/save-games.md`](../design/save-games.md) "Closing the window"); when that fails too the log says so and the program ends all the same: a script is
never asked. Because it writes a save, it needs `--save-dir` with a folder of the run's own: without the option, or with a folder inside the
player's own one (`%APPDATA%\OpenMOO2`, Linux `~/.local/share/OpenMOO2`), also for `--auto-save-dir`, the program says so and ends with exit code 1
before anything starts. All other headless runs still save nothing when they are closed (#556).

Errors name file, line and value, e.g. `nav.txt:3: x must be a whole number 0..639, got '700'`. Example (open the
first popup, look at it, go back):

```
at 5  click 320 240
at 20 key escape
```

The research box (#126): click the research readout of the map's right panel, hover a line, close it again

```
at 3  click 575 380   # opens the box (a non-opaque screen over the map)
at 8  move 200 92     # hover: the slot outline and the bracket of the line under the pointer
at 14 key escape      # closes the box, the map is as before
```

Ending a turn (#174): click the TURN button at the right end of the bottom bar (544,441 65x26, the original's
mouse field, [`../re/input-fields.md`](../re/input-fields.md)). Buttons act on the release: after `press` the pictures show them pressed. The loop runs on the loaded game and the map is rebuilt; `--turns N`
does the same N times before the first frame, `--save-to FILE` writes the game (Classic: original save + sidecar; Remake: Remake save) after every
turn end (`--auto-save-dir DIR` also writes the original's auto-save, SAVE10.GAM, before every turn end whose stardate
x 10 is a multiple of 4; the stardate shows at the top of the right panel):

```
at 5  click 580 450   # TURN
```

Test agents: check navigation (open/back, skip, hover) with this instead of reading code; read the PNGs with the
Read tool. Never commit screenshots of game data.

## Example: a new game (#135)

Without `--load` the program opens the main menu (with `--skip-intro` the finished one, else videos and opening come first); with a fixed `--seed` the galaxy is the same every run. Since the Rules
window (#194) a click on ACCEPT of the options screen opens it, and it needs its own Accept click (about 530 451) before
the race screen appears: every later tick of an older script is wrong without it.

```
openmoo2 --headless --classic --mute --skip-intro --data DIR --seed 324478056 --input-script newgame.txt \
         --snap-at 50 rules.png --snap-at 100 race.png --snap-at 150 ruler.png
```

```
at 5   click 490 228     # NEW GAME
at 30  click 480 403     # ACCEPT on the options screen (opens the Rules window)
at 70  click 530 451     # ACCEPT in the Rules window
at 110 click 410 351     # the sixth race button of the left column
```

(Pictures of game screens are game data: never commit them.)

`--empires N` (9 to 13; Remake, only with `--headless`) gives the new game of the run (not the map of a campaign, #2669) that many empires, whatever the options
screen shows; the galaxy must hold them ([`../design/more-empires.md`](../design/more-empires.md), section 2.6). It is for tests: a player
chooses the number in the windows (section 4.6), which never offer more than the galaxy holds.

## Example: a new game, three turns, save, reload (#182)

A new game has a full game state, so the TURN button works and `--save-to` writes it (also once when the game starts).
The map, the bottom-bar buttons and the fleets work before the first TURN, like on a loaded game (#200). The delays are
ticks of the fade between the screens (a click during a fade is lost). After the first TURN the research choice box opens
over the map (#184) and swallows every click outside it until a technology line (not the field title) is clicked or the box
is closed with Escape; it returns after every TURN while the empire has no research target:

```
at 5   click 490 228     # NEW GAME
at 30  click 480 403     # ACCEPT on the options screen
at 70  click 530 451     # ACCEPT in the Rules window
at 110 click 410 351     # a race button
at 150 click 322 238     # the ruler name screen
at 190 click 137 190     # a banner
at 240 key enter         # the home star name prompt
at 280 click 580 450     # TURN (stardate 3500.1, the research box opens)
at 340 click 200 75      # a technology line of the research box sets the target
at 370 click 580 450     # TURN
at 410 click 580 450     # TURN (3500.3)
```

`--save-to` and `--auto-save-dir` need no `--load` (a new game from the menu); `--turns` still does.

`--order TEXT` (repeatable, needs `--load`) applies a player command right after loading and before `--turns`, e.g.
`--order "buy 0 2"` or `--order "build-queue 0 2 0 -7 -15 -1 -1 -1 -1 -1"` (text form and refusal codes:
[`../design/commands.md`](../design/commands.md)); a refused command ends the program with exit code 1 and the reason.

