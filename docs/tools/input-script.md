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
  keeps the pointer out of the screen picture. It needs the screen to have pointer images (a screen with the player's
  palette data; the data-free test picture has none) and no pointer is drawn before the first mouse event. It works in
  Modern too (the picture is the 640x480 screen either way).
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
| `at <tick> key <name>` | key press; `<name>`: `escape enter backspace tab space left right up down page_up page_down home end`, `f1`..`f12`, a lower-case letter or a digit; prefix `shift+` `ctrl+` `alt+` allowed |
| `at <tick> click <x> <y> [button]` | mouse move, press and release at the pixel; `x` 0..639, `y` 0..479; button `left` (default), `right`, `middle` |
| `at <tick> move <x> <y>` | move the mouse only (hover) |
| `at <tick> wheel <x> <y> <rows>` | mouse wheel at the pixel (#197): positive rows scroll up, negative down, 1..100 rows |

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

Ending a turn (#174): click the TURN button at the right end of the bottom bar (rectangle 543,436 92x36, read from
captures, not from the original's mouse fields). The loop runs on the loaded game and the map is rebuilt; `--turns N`
does the same N times before the first frame, `--save-to FILE` writes the game (Classic: original save + sidecar; Remake: Remake save) after every
turn end (`--auto-save-dir DIR` also writes the original's auto-save, SAVE10.GAM, before every turn end whose stardate
x 10 is a multiple of 4; the stardate shows at the top of the right panel):

```
at 5  click 580 450   # TURN
```

Test agents: check navigation (open/back, skip, hover) with this instead of reading code; read the PNGs with the
Read tool. Never commit screenshots of game data.

## Example: a new game (#135)

Without `--load` the program opens the main menu; with a fixed `--seed` the galaxy is the same every run:

```
openmoo2 --headless --classic --mute --skip-intro --data DIR --seed 324478056 --input-script newgame.txt \
         --snap-at 8 options.png --snap-at 12 race.png --snap-at 20 map.png
```

```
at 5  click 490 228     # NEW GAME
at 10 click 480 403     # ACCEPT on the options screen
at 15 click 410 351     # the sixth race button of the left column
```

(Pictures of game screens are game data: never commit them.)

## Example: a new game, three turns, save, reload (#182)

A new game has a full game state, so the TURN button works and `--save-to` writes it (also once when the game starts).
The delays are ticks of the fade between the screens (a click during a fade is lost):

```
at 5   click 490 228     # NEW GAME
at 30  click 480 403     # ACCEPT on the options screen
at 70  click 410 351     # a race button
at 110 click 322 238     # the ruler name screen
at 150 click 137 190     # a banner
at 200 key enter         # the home star name prompt
at 230 click 580 450     # TURN
at 260 click 580 450
at 290 click 580 450
```

```
openmoo2 --headless --classic --mute --skip-intro --data DIR --seed 324478056 --save-to game.GAM --input-script newgame.txt
openmoo2 --headless --classic --mute --skip-intro --data DIR --load game.GAM --turns 2 --frames 2
```

`--save-to` and `--auto-save-dir` need no `--load` (a new game from the menu); `--turns` still does.

`--order TEXT` (repeatable, needs `--load`) applies a player command right after loading and before `--turns`, e.g.
`--order "buy 0 2"` or `--order "build-queue 0 2 0 -7 -15 -1 -1 -1 -1 -1"` (text form and refusal codes:
[`../design/commands.md`](../design/commands.md)); a refused command ends the program with exit code 1 and the reason.

