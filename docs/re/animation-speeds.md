# Speeds of everything that moves (issue #277)

Work in progress (2026-12-19): the rows marked *open* are not measured or not corrected yet. Text cursors (2 passes lit, 2 dark, measured at the
home star prompt, where the loop does not wait) are *open*: the pass length of the other prompts (save name, ship name, design, ruler) is not measured.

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
| races | 2 (138 in 277) | measured | not compared, *open* |
| info | 2 (136 in 272) | measured | colour pulse 8 steps a round, one step a pass: 0.88 s (done, #277) |
| GAME menu | 1 (282 in 282) | measured | not compared, *open* |
| warning box lights | 2 | measured (#276) | race picks, score screen, attack notice, the box of the GAME menu's warning screen: 9.1 a second (done, #277) |
| main menu | 3 | *static*, and the credits measured before | 6.07 steps a second |
| colony, landing, ground combat, bombardment | 1 | *static*; landing and ground combat measured before | bombardment 18.2 a second (done, #277) |
| council, audience, news, invaders | 2 | *static*; council measured before | 9.1 a second |
| report window, ship design, map distances (F9) | 2 | *static* | report pulse as the information screen (done, #277; its pass is *static*), F9 lines 10 a second (*open*: 2 ticks a pass would be 9.1) |
| research box | 2, its line list 4 | *static* | palette wave 9.1 a second |

## Single animations

| What | Original | Source |
|---|---|---|
| line pattern of map, fleets, leaders (0x19195e) | one of 8 steps a pass | measured |
| glow of the map's values (0x191f06) | one step a pass | measured |
| blinking colony, building and design pictures (0xc5d97) | by a clock of **hundredths of a second**, not timer ticks: 2 steps of 0.30 s | *static* |
| text cursor (0x17c4c6) | 2 passes lit, 2 dark: 0.11 s each at one tick a pass; at the home star prompt no wait at all, so it flickers at the speed of the computer | measured there, else *static* |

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
