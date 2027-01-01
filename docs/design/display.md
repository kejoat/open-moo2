# Full screen, monitors and resolution (#534, #535, #536)

The program's window: how it opens, where it goes, what is remembered. This is the same in Classic and in the Remake, as F11
always was; the part in the settings and a smaller resolution are Remake only. Classic's picture stays 640x480 in whole steps
with bars.

## What the player gets

- **F11 or Alt+Enter** switch between window and full screen everywhere: game, first start, videos, viewer. The window
  handles the keys itself, so no screen sees an Enter. Held down they switch once.
- Full screen opens on the monitor that shows **most of the window**. Back again, the window has its old size and place.
- **The next start is as the game was left:** full screen, window or maximized window, monitor, size and place. The first
  start is full screen on the main monitor, in its own resolution.
- **F10, page Graphics** (Remake): *Shown as*, *Monitor*, *Resolution* (in a window: its size). They act at once; the page's Cancel puts the window back (`DisplayControl::restore`).
- The picture takes the shape of the screen by itself ([`widescreen.md`](widescreen.md)), also when that changes; with Off, 16:9, 21:9 or 32:9 under Widescreen it keeps that one, and *Resolution* offers only such sizes (#2934).
- The line *Picture size* on the same page (#454): how many pixels each dot of the game gets on the map, in battles and in long lists, automatic or a smaller whole number
  ([`tall-screens.md`](tall-screens.md) "Step 10").

- **The window is never smaller than 320x240** (#555), whatever a damaged `window.ini`, `--window` or a drag of its edge says; only a
  monitor with less room gets less.
- **In a window smaller than 640x480** the whole picture is shown, made smaller, also in Classic and with Widescreen "Off" (#2270).

## A window that stands open (#1850, #1852), both modes

- **The screen may sleep and the PC may lock** by the system's own idle time, also while a turn of many computer players runs. Only while
  a film is seen, or a moving scene and a key or the mouse was touched in the last five minutes, the program asks the system to leave the screen on.
- **A window nobody sees** (minimised; covered on systems that say so) gets no picture at all. Time, music, the sound of a film and the
  turns go on.

## Who decides at a start

1. The command line: `--fullscreen`, `--windowed`, `--window WxH` (alone: a window).
2. `openmoo2.ini`, section `[graphics]`: `start_as = fullscreen` or `window`, `monitor`, `resolution = WxH`, `window_size = WxH`. `auto` leaves
   the matter to 3.
3. `window.ini`, what the program remembers: all of that and the place of the window, which is nowhere else. It lies beside the hall of fame (portable mode: `userdata`, else the user's
   folder), apart from the configuration file, so nothing in there looks like the player's own wish. Deleting it is harmless.
4. Full screen; a window when `window_size` is set.

What 1 and 2 ask for is not remembered unless the player changes it in the game.

**What the player chooses in the settings counts at the next start, whatever the file says** (#601, `display_change`): it is remembered in
`window.ini`, and a line of `openmoo2.ini` that names a value gets the new one (`resolution` and `window_size`: `auto` for "Automatic"). A line
with `auto` stays `auto`. F11, Alt+Enter and dragging the window are no such choice: they change only what is remembered, so a line with a value
goes on deciding. The command line still wins over all; the settings say so at "Shown as".

**`monitor`** is `main`, a name, or a number: `NAME` (the case does not count, the beginning is enough, so the name shown in the settings works),
`NAME #2` the second of that name from the left, `#2` the second of all from the left. The system's own numbers change, so they are not used. The
program writes the shortest of these that finds the monitor again. Not there: as `auto`; the line stays for the day it is back.
**`resolution`** that is larger than the monitor or below 640x480 counts as the monitor's own; a `window_size` that does not fit is made smaller.

Headless and scripted runs and runs with
`--frames` start in a window and remember nothing. A window nobody sees (`--headless`, `--window-shot`) has exactly the size of `--window`; it is
not made to fit its screen (`WindowOptions::unseen`, #625). A run with an invisible video driver remembers only beside a configuration file named for it
([`../configuration.md`](../configuration.md) "Test runs").

**Files from before `start_as`** contain `fullscreen = false`, written by the program itself. That line cannot be told from a
wish, and obeying it would lock those players in a window for ever. So the old line counts only when it says `true` (nobody but
the player wrote that); `false` is passed over. The next saving of the settings adds `start_as` with its comment. Who wants a
window at every start sets `start_as = window`.

## Monitors

The system's numbers change with every start, so a monitor is known by **name and place**: same name, of several the one
nearest to the old place. Without a name the place and size must be the same.

| Case | What happens |
|---|---|
| missing at a start | the main monitor, the window wholly inside its usable area with the title bar |
| goes away while the game runs (also asleep) | the game waits on the main monitor; the old one stays remembered |
| comes back | the game goes back to it, unless the player moved or switched the window since |
| moved, turned, other resolution | the window keeps its distance from the monitor's corner; full screen fills the new shape |
| the monitor gets smaller than the window | the window is made to fit, also behind full screen and a maximized window (#1851). It keeps that size when the old resolution comes back. A minimised window is put to its place when the player brings it back, so it does not pop up |
| other scaling (100 % beside 150 %) | places and sizes are in the system's window coordinates, the height of the title bar follows the scaling |
| all asleep | nothing until one is back |

For three seconds after a change a moved window counts as moved by the system, not by the player.
Wayland does not tell a program where its window is: the monitor and the size are remembered there, the place is not.
GNOME draws no title bar for a program on Wayland. SDL asks the system's library libdecor for one; it is loaded when the game runs, and
our build brings only its header (`cmake/vcpkg-ports/wayland`, #1578). Without the library the window is bare.
Limit: two monitors of the same kind that both change their place can be taken for one another.

## Why a smaller resolution does not switch the monitor

| | Real change of the monitor's mode | Drawn at that size and enlarged (chosen) |
|---|---|---|
| Sharpness | the monitor blurs the whole picture | dots are enlarged once from the original picture, their edges stay sharp |
| Leaving with Alt+Tab | the monitor goes black and switches to and fro | nothing happens |
| Crash | the desktop can be left in the wrong resolution, its windows and icons pushed about | the desktop never changes |
| Second monitor | can go black or be moved for a moment | not touched |
| Speed | no gain: the picture has 480 to 600 rows and is only enlarged | no loss |
| "Keep this?" with a countdown | needed, a wrong mode can leave a black screen | not needed, nothing can go wrong |

So "Automatic", the monitor's own resolution, is the default and the sharpest. A smaller one is laid out as on a screen of that
size (`render::present_at`) and enlarged with its shape kept; it changes the shape and how much of the map fits. The list has
the monitor's own sizes, each once whatever its refresh rates, from 640x480 up to below its own.

## When the graphics driver is reset

A new driver, a driver that crashed or a switched graphics chip takes every texture away, sometimes the whole device. The window then makes the
textures anew, or the renderer when the driver did not come back, and tries at most four times within about two seconds (`platform/frame_tries.hpp`). It
hears of it at once and takes the last picture again from its place, so a screen that stands still comes back by itself, also during a long turn
([`even-pictures.md`](even-pictures.md)). SDL's "gpu" renderer (the look of an old monitor) says nothing then: a few pixels a second find it out. The
game itself is not touched, and a film goes on where it is. Only when all of that fails does the drawing end the program.
Tested with uploads that fail on purpose (`Window::fail_uploads_unseen`); not seen yet with a real reset of a graphics card.

## In the code

| Part | Where |
|---|---|
| which monitor, place, size, lists, keys: pure functions | `platform/display_plan.*` |
| what a key, the settings, a drag or a lost monitor does | `platform/display_control.*`, through the interface `DisplayDevice` |
| SDL behind that interface | `SdlDisplay` in `platform/src/window.cpp` |
| a picture that fails: what is made anew, tries and pauses | `platform/frame_tries.*`, used by `Window::show` |
| `window.ini`, who decides at a start, a choice in the settings that changes `openmoo2.ini` | `app/display_store.*` |
| the settings: rows, texts, notes and logic in one block | `app::DisplayRows` (`app/display_rows.*`), for any page; the page Graphics shows it, `SettingsScreen::set_refresh` keeps it current |

Tests use made-up monitors (`tests/platform/made_up_monitors.hpp`) and SDL's dummy driver; no test opens a real window for
this. The size of the picture (#454) has a row of its own, `app::PictureRow` (`app/picture_row.*`): its choices depend on the window (`SettingsHost::picture`), its value stands in `openmoo2.ini`.
