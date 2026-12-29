# Speeds of everything that moves (issue #277)

Work in progress (2026-12-20): the rows marked *open* are not measured or not corrected yet. Text cursors: every prompt whose loop does not wait
(home star, ruler name, save name, ship name in the ship window) runs its cursor at the speed of the computer, see "Single animations"; the design screen's
name field waits two ticks a pass.

The original moves its animations once in every **pass** of a screen's loop. A pass ends with a wait for the PC's timer (the BIOS tick, 18.2 a second):
0x12c2a0 notes the tick at the start, 0x12c2c6(n) waits until n ticks have passed. 0x1191ca(drawing, n) registers a screen's drawing with the same n for
the time the program waits for input. A loop without such a wait runs as fast as the computer.

The remake's screen clock runs at 60 ticks a second of real time, whatever the display does. `ui::PassClock` makes the original's passes out of it. Nothing
may move in a `draw()`.

## Method

Version 1.31 English in headless DOSBox, 100000 cycles fixed. Each sample is one reading of the low memory together with the data segment, so the timer
(0x46C), the noted tick (0x17c5dc) and the animation counters belong to the same moment; at least 4 samples a tick, 130 to 280 ticks a screen (7 to 15 s of
the game's time). *static* = read in the code only.

## Passes of the loops

| Screen | Ticks a pass | Source | Remake now |
|---|---|---|---|
| galaxy map | 1 (209 passes in 209 ticks) | measured | lines, marks and glow once a pass, 18.2 a second (done, #277); zoom frame the same |
| star system box, planet choice, target dialog | 1 | measured (#276); target dialog 2 *static* | 18.2 a second; target dialog's pass *open* (measure) |
| fleets | 1 (145 in 147) | measured | blinking icon and lines 18.2 a second (done, #277) |
| leaders | 1 (257 in 257) | measured | 18.2 a second |
| colonies list | 1 (226 in 227) | measured | 18.2 a second (done, #277) |
| planets list | none: 5.7 passes a tick at these cycles | measured | list 18.2 a second (our choice: the original does not wait), its warning box 9.1 a second (done, #277) |
| races | 2 (138 in 277; again 3 x 91 in 182 ticks, 2026-12-19) | measured | palette entry 255 swings, 12 steps a round, one a pass: 1.3 s (done, #935) |
| info | 2 (136 in 272) | measured | colour pulse 8 steps a round, one step a pass: 0.88 s (done, #277) |
| GAME menu | **no wait** (2026-12-19, 3 runs: the pass mark does not move; the map's line pattern behind the main page steps 2.2 times a timer tick at 100000 cycles); the save page moves nothing at all (0 steps in 145 ticks, twice); the earlier "1 tick" was the map | measured | the map behind the main page 18.2 a second (our choice, as the planets list) |
| warning box lights | 2 | measured (#276) | race picks, score screen, attack notice, the box of the GAME menu's warning screen: 9.1 a second (done, #277) |
| main menu | 3 (3 runs 2.89, 3.00, 2.94 ticks a pass, 2026-12-20) | measured | 6.07 steps a second (equal) |
| new game: options, race choice | none (the pass mark stands in 3 x 60 ticks); nothing moves | measured | nothing moves |
| colony | 1 (3 x 145 in 145 ticks) | measured; a counter of the screen steps once a pass, a palette triple runs up and down 26..31 | blinking pictures by the clock of hundredths (*static*) |
| landing, ground combat, bombardment | 1 | ground combat measured 2026-12-20 (3 runs: 1.06, 1.11, 1.10 ticks a pass, the odd 2 is a slow pass); landing and bombardment *static* | ground screen 18.2 passes a second; bombardment 18.2 a second (done, #277) |
| box "choose the combat" (invade or bombard, planet turning) | 1 (3 runs, 1.00, 1.00, 1.07) | measured 2026-12-20 | 18.2 a second (as the popup over a beaten colony) |
| audience (the hologram) | 2 (5 runs, every gap 2: 1.96, 2.00, 2.00, 2.00, 2.00) | measured 2026-12-20 | 9.1 a second (equal) |
| council | 2 | measured before (#207, 28 snapshots) | 9.1 a second (equal) |
| news studio | 2 | measured (#259: 9.1 pictures a second); goes round without an end (*verified* 2026-12-29, #2407: 42 s without a click, a round of 30 pictures) | 9.1 a second, without an end (equal) |
| invaders' room | 2 (109 gaps, every one 2) | measured 2026-12-24 | 9.1 a second (equal) |
| command summary window (click on the ship panel) | 1 (3 x 145 in 145 ticks), nothing in it moves | measured | nothing moves |
| ship design | 2 (3 x 91 in 182 ticks) | measured | pulse, cursor, lights and button repeat per pass (done, #277b) |
| report window | 2 (54 gaps, every one 2) | measured 2026-12-24 | report pulse as the information screen (done, #277) |
| map distances (F9) | **1** (3 runs: 108 passes in 108 ticks, 109 in 109, 87 in 87; again 56 in 56, 2026-12-20). The F9 line is drawn by the F9 loop's own drawing routine with the map's pattern variable (the one the fleet lines use), which steps once per call; the star-name glow is a separate ping-pong counter that steps once a pass from the first click | measured; code read 2026-12-20 | the line uses the map's pattern phase, 18.2 a second (done, #277); the four reference cases got new time values because the relative phase between the line and the name glow now follows the original |
| research box (the field choice) | 2 (3 x 72-73 in 145 ticks), the highlight colour steps once a pass: 8 steps a round | measured | palette wave 9.1 a second, the sequence 9, 17, 25, 33, 39, 31, 23, 15 (same as measured) |
| research box's list of a column | 4 (26 gaps, every one 4) | measured 2026-12-24 | *open* |

## Single animations

| What | Original | Source |
|---|---|---|
| line pattern of map, fleets, leaders (0x19195e) | one of 8 steps a pass | measured |
| glow of the map's values (0x191f06) | one step a pass | measured |
| blinking colony, building and design pictures (0xc5d97) | by a clock of **hundredths of a second**, not timer ticks: 2 steps of 0.30 s | *static* |
| text cursor of the save name, the ruler name and the ship name in the ship window | **no wait** in these loops (2026-12-20, 3 runs each: the pass mark does not move; the cursor counter 0x17c4c6 steps 2.7 a tick on the save page, 5.3 in the ship window, 7 in the ruler name prompt at 100000 cycles, the flag 0x17c4c8 flips every 2 steps): it flickers at the speed of the computer, so there is no original speed | measured; the remake keeps its own half periods (save name and ship name 0.27 s, ruler name 0.5 s) |
| slide of the GAME menu's pages | no wait: the picture changes about 5 times within one timer tick (14 steps at the speed of the computer) | measured 2026-12-20 (3 runs); the remake keeps its 14 steps at 60 a second (0.23 s) |
| growing boxes (star box, fleet panel; off by default, switch in the settings block) | **no wait**: the loop draws 10 frames and a last one, each with one random number, and flips the page; no timer wait (code read 2026-12-20). With the switch on and the CPU at 100000 cycles the whole growth took 7 to 9 timer ticks in 3 runs (a step costs the drawing time of the emulated machine), so it has no original speed | measured + code read 2026-12-20; the remake keeps one step per 1/60 s (0.18 s) |
| key repeat of text fields and lists | the game has no repeat rule of its own: a held letter in the home star prompt repeats at the host keyboard's rate (typematic), and the lists tried (planets list, load list) do not react to arrow keys at all (2026-12-20) | measured | Classic scrolls no list, page or box with cursor or page keys (#1482, #1560); only `+` and `-` do where the original has them; text fields repeat with the system's typematic (`key_repeat`) |
| the turn note (stardate box while the next turn is computed) | no animation; it stands as long as the computing takes | *static*; the remake shows it 20 screen ticks (0.33 s) |
| text cursor (0x17c4c6) | 2 passes lit, 2 dark: 0.11 s each at one tick a pass, **0.22 s at the design screen's two ticks a pass** (counter 0..3 once a pass, the flag flips every 4.04 ticks; 3 runs); at the home star prompt no wait at all, so it flickers at the speed of the computer | measured at both, else *static* |
| held count button of the ship design (plus, minus) | the press-time counter (0x179760) steps once a pass starting at 1; the count changes at counter 5 (plus) or 6 (minus) and then in every pass: 0.44 s / 0.55 s wait, then 9.1 a second | measured (2 runs each) |
| selected hull name's colour pulse of the ship design | follows a counter that steps once a pass (0x17c580); the colour itself is not in memory | *hypothesis*: one step a pass |

The blinking design of the build screen therefore changes every 0.30 s, not every 30 timer ticks (*static*, *open*).

## Positions that go on over windows

Every loaded picture holds its own current frame (word at +4 of its header, the count at +6). Drawing steps it on; it starts at 0 again only when the
picture is loaded again or set back. Other animations use variables.

| What | Where | Set back |
|---|---|---|
| planets of the system display (star box, planet choice, target dialog, leaders) | variable 0x19187a | only when a battle starts |
| stars in the dialog of the monster that asks for money | the pictures 0x18f490, loaded once at program start | never |
| scanned star of the small map | variable 0x191f29 | when fleets, leaders or the planets list open |
| lights of the warning box | variable 0x193efe | for every box |

The remake keeps the first two in `ui::RunningFrames`, one set for each loaded game data (`Assets::running_frames`), so a box that opens again goes on
where the last one stopped. It does not set the planets back when a battle starts.

## Pace of the screen clock (#277)

`ui::TickPacer` decides how many 60-per-second ticks are due when the program draws a picture. It makes up a late picture (up to 10 ticks), but starts the
clock anew when the top screen changes and after a stall of a quarter second or more: a screen that loads slowly gets its first tick when it appears, not
the ticks it missed (its fade-in would run through in one picture). At 30, 60, 144 and 240 pictures a second it makes the same 60 ticks a second.
