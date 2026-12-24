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
- **F10, part "Display"** (Remake): *Shown as*, *Monitor*, *Resolution* (in a window: its size). They act at once.
- The picture takes the shape of the screen by itself ([`widescreen.md`](widescreen.md)), also when that changes.

- **The window is never smaller than 320x240** (#555), whatever a damaged `window.ini`, `--window` or a drag of its edge says; only a
  monitor with less room gets less.

## Who decides at a start

1. The command line: `--fullscreen`, `--windowed`, `--window WxH` (alone: a window).
2. `openmoo2.ini`: `start_as = fullscreen` or `window`, `window_size = WxH`.
3. `window.ini`, what the program remembers. It lies beside the hall of fame (portable mode: `userdata`, else the user's
   folder), apart from the configuration file, so nothing in there looks like the player's own wish. Deleting it is harmless.
4. Full screen; a window when `window_size` is set.

What 1 and 2 ask for is not remembered unless the player changes it in the game. Headless and scripted runs and runs with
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
| other scaling (100 % beside 150 %) | places and sizes are in the system's window coordinates, the height of the title bar follows the scaling |
| all asleep | nothing until one is back |

For three seconds after a change a moved window counts as moved by the system, not by the player.
Wayland does not tell a program where its window is: the monitor and the size are remembered there, the place is not.
Limit: two monitors of the same kind that both change their place can be taken for one another.

## Why a smaller resolution does not switch the monitor

| | Real change of the monitor's mode | Drawn at that size and enlarged (chosen) |
|---|---|---|
| Sharpness | the monitor blurs the whole picture | dots are enlarged once from the original picture, their edges stay sharp |
| Leaving with Alt+Tab | the monitor goes black and switches to and fro | nothing happens |
| Crash | the desktop can be left in the wrong resolution, its windows and icons pushed about | the desktop never changes |
| Second monitor | can go black or be moved for a moment | not touched |
| Speed | no gain: the picture has 480 to 540 rows and is only enlarged | no loss |
| "Keep this?" with a countdown | needed, a wrong mode can leave a black screen | not needed, nothing can go wrong |

So "Automatic", the monitor's own resolution, is the default and the sharpest. A smaller one is laid out as on a screen of that
size (`render::present_at`) and enlarged with its shape kept; it changes the shape and how much of the map fits. The list has
the monitor's own sizes, each once whatever its refresh rates, from 640x480 up to below its own.

## In the code

| Part | Where |
|---|---|
| which monitor, place, size, lists, keys: pure functions | `platform/display_plan.*` |
| what a key, the settings, a drag or a lost monitor does | `platform/display_control.*`, through the interface `DisplayDevice` |
| SDL behind that interface | `SdlDisplay` in `platform/src/window.cpp` |
| `window.ini`, who decides at a start | `app/display_store.*` |
| the settings: rows, texts, notes and logic in one block | `app::DisplayRows` (`app/display_rows.*`), for any page; `PageWithDisplay` puts it into today's list, `SettingsScreen::set_refresh` keeps it current |

Tests use made-up monitors (`tests/platform/made_up_monitors.hpp`) and SDL's dummy driver; no test opens a real window for
this. The size of the picture (#454) will be one more row in the same part.
