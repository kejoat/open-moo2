# Comforts of a modern remake (issue #234)

Status 2026-12-19. What players expect from a remake of a classic strategy game besides the rules: keys, jumps, quick
saves, warnings, explanations. Every comfort is a **switch in the settings**, exists in the **Remake only** and is
**forced off in Classic** (`effective_comfort_settings`). No comfort changes a rule, a random draw or what a save
holds. Information drawn on the screens is the subject of [`overlays.md`](overlays.md).

## What others offer, what players ask for

Short research of 2026-12-18. "Read" = the page itself was read; "snippet" = only the text of a search result, so treat
it as a hint.

| Source | What it has | Read? |
|---|---|---|
| FreeOrion, [manual page](https://dyn.manpages.debian.org/trixie/freeorion/freeorion.6.en.html) | keys for the menu, the encyclopedia and ending the turn; next / previous idle fleet and next / previous fleet; zoom and scroll keys, "home" for the map; an auto-save every turn that keeps ten files. No warning before a turn ends is documented | read |
| OpenXcom, [options](https://ufopaedia.org/index.php/Options_(OpenXcom)) | automatic saves in slots of their own, on by default, with an adjustable distance | snippet |
| Heroes of Might and Magic, [key list](https://www.magicgameworld.com/?p=98911), [key list of a newer part](https://primagames.com/?p=363192) | Tab = next hero that can still move; F5 / F9 = quick save / quick load; a key ends the turn | snippet |
| Players of this game, [forum wish list](https://gog.com/forum/master_of_orion_series/if_you_could_change_moo2) | an editable default build list for new colonies, easier transport of colonists, modern resolutions in the original's art style | read |
| Players of another space 4X, [forum](https://admin-forum.paradoxplaza.com/forum/threads/build-order-templates-and-automation.880013) | having to check every planet's short build list all the time is tiring | snippet |
| Players of another 4X, [forum](https://forums.elementalgame.com/456763) | a warning about idle cities | snippet |
| The community patch of this game | its interface changes: [`community-patches.md`](../re/community-patches.md), section E | read |

Two wishes come up everywhere: **nothing may be forgotten** (idle colonies, idle fleets, no research) and **no
progress may be lost** (automatic saves, quick saves).

## The list

Effort: S = hours, M = a day or two, L = more. "Default" is the value of a fresh install in the Remake.

| # | Comfort | Benefit | Effort | Default | Status |
|---|---|---|---|---|---|
| K1 | **Keys for every main screen** and a list of them (F1) | high: the original needs the mouse for nearly every step | S | on | **built** (`keys_screens`) |
| K2 | **Next idle colony** (Tab), **next idle fleet** (Shift + Tab) | high: the most asked for | S | on | **built** (`keys_idle`) |
| K3 | **Quick save** (F5) and **quick load** (F9) | high | S | on | **built** (`quick_save`) |
| K4 | **Several auto-save files** | high: one bad turn no longer overwrites the last good one | S | 1 file | **built** (`autosave_slots`, 1 to 10; used by `auto_save_every_turn`) |
| K5 | **Question before a turn ends** while a colony builds nothing or no research is chosen | high | S | off | **built** (`turn_warning`) |
| K6 | **Mouse wheel in every list** | medium | S | on | **built** (`wheel_lists`) |
| K7 | **Zoom and scroll the map** with the wheel and the keys | medium, high in large galaxies | M | on | built with the wide map (#164, [`widescreen.md`](widescreen.md)), not here |
| K8 | **Tooltips** where the original shows only a picture | high for new players | S | off | **built** (`tooltips`): the map's panel, the colony screen, the lists |
| K9 | **Run turns**: end turns one after the other until something wants the player (Shift + T) | medium | M | on | **built** (`run_turns`, `stop_*`, #294, [`message-log.md`](message-log.md)) |
| K10 | Default build list for new colonies | high | L | off | planned: #295; it gives orders, so it belongs to the commands (and to network play), not to the view |
| K14 | **Colonies list**: a right click on a name shows the planet (picture and description), the stars of the small map can be hovered and clicked | medium | S | on | **built** (#251). Both exist in the original's code but never appear there ([`colonies-list.md`](../re/colonies-list.md)); Classic leaves them out |
| K11 | Own keys (change the key of an action) | medium | M | - | planned: #299 |
| K12 | Load and save screen of the Remake with all files and their turn | high | M | - | the game menu (#236): a missing screen, not a switch |
| K13 | "Select all" and "repeat the last order" for fleets | medium | M | off | planned: #296 |

**Second list (owner, 2026-12-19),** from a comparison with the sister project and other remakes; each one has its issue:

| Comfort | Issue | Milestone |
|---|---|---|
| **Message log** (M): read all reports again, jump to the place | #293 (**built**, [`message-log.md`](message-log.md)) | 1.0 |
| Accessibility: colours for the colour-blind, larger text | #297 | 1.0 |
| Find a star, planet or leader by name | #298 | 1.0 |
| Watch replays of own games | #300 | 1.0 |
| Scouts explore by themselves | #301 | 1.0 |
| Undo the last order | #302 | 1.0 |
| Battle forecast before an attack | #303 | 1.0 |
| Own notes on the map | #304 | 1.0 |
| Encyclopedia with a technology tree | #305 | 1.0 |
| Tutorial for new players | #306 | 1.0 |
| Look of an old monitor (scanlines, glow, curve) | #307 | 1.0 |
| Gamepad, Steam Deck and touch | #308 | X.X |
| Achievements and challenges | #309 | X.X |
| More languages | #310 | X.X |

**Defaults, open for the owner.** The rule used here: what waits for a key or the wheel is **on**, because nothing
looks or happens differently until the player uses it; what shows something unasked (K5, K8, the overlays) is
**off**. ADR 0006 says "Remake Recommended = every enhancement unless the owner removes it"; following it would switch
K5, K8 and more auto-save files on. The defaults are in `core/comfort_features.hpp`.

## Keys

The list is in `ui/comfort_keys.cpp`; the F1 page is built from it. A key that has a meaning on a screen of the
original is never taken there: the letters work on the galaxy map only, the function keys on all main screens (the
map, the lists, the colony screen, the fleet box, the research box, the star box).

| Key | Effect |
|---|---|
| F1 | the list of keys |
| C / F2, P / F3, F / F4, L / F6, R / F7, S / F8 | colonies, planets, fleets, leaders, races, research |
| I | the information screen |
| D | ship design (from before, always) |
| T | end the turn |
| M | the message log (#293) |
| Shift + T | run turns until something wants the player (#294) |
| Tab | the build screen of the next colony that builds nothing |
| Shift + Tab | the next own fleet that stands at a star without an order |
| F5, F9 | quick save, quick load |
| F10, F11 | settings, full screen (from before) |
| G, Escape on the map | the GAME menu (#236; Escape in Remake only, the original ignores it there) |

- Going from one main screen to another closes the first as Escape does, so the way back always leads to the map.
  Screens with something unfinished (the build screen, questions, battles, the council) keep their keys; nothing can
  be left by accident.
- That the original opens its screens with the first letters of its buttons is remembered, not verified
  (*hypothesis*); the letters above follow the buttons' names.

## Details

- **Idle colony**: the first slot of the build list is empty and the automatic build is off. Outposts never count.
  Trade goods and housing are orders, so such a colony is not idle. Tab opens the build screen itself; leaving it
  without a choice gives no hidden order.
- **Idle fleet**: ships of the player at a star without a move order, in the order of the stars. A garrison is listed
  too; the key is a jump, not a judgement.
- **Quick save**: the file `QUICKSAVE` in the save folder ([`save-games.md`](save-games.md); `--auto-save-dir` replaces it), in the format of the
  running game. **Quick load** reads the file completely before anything of the running game is dropped, and asks
  first. It also works in the main menu. Headless runs write no quick save without `--save-dir` or `--auto-save-dir`, so a test never
  touches the player's files.
- **Auto-save files**: before the new `AUTOSAVE` is written, the older ones move on to `AUTOSAVE2`, `AUTOSAVE3`, ... up
  to the chosen number. With 1 the file is simply replaced, as before. The original's own slot 10 stays as it is.
- **Question before the turn**: it uses the original's question box and names what was forgotten. YES ends the turn, NO
  stays on the map. Colonies that were reported can be reached with Tab.
- **Mouse wheel**: one notch moves one row (planets, colonies: the selection as the arrow keys do). In the fleets
  screen the wheel scrolls the ships of a fleet with more than 20 ships; the original's arrows there are not made yet.
  In the ship design screen it scrolls the weapon and the special systems box.
- **Tooltips** appear after half a second of rest and go away with the next move, click or key. They are drawn over the
  finished picture with the game's small font in the closest colours of the screen's palette.
- Messages ("Game saved") stay for two and a half seconds above the button bar.

## Code

| Part | Where |
|---|---|
| switches, texts, file keys | `core/comfort_features.hpp` (`kComfortFlags`), `core/comfort_settings.*` |
| which key means what | `ui/comfort_keys.*` |
| list of keys (a help box in the original's look, #233), messages and tooltips | `ui/key_help_screen.*`, `ui/comfort_layer.*`, `ui/tooltips.*` |
| rows of the settings dialog | `ui/settings_screen.cpp` (`make_rows`, from the tables) |
| actions | `app/comforts.*` (`Comforts`), called from the main loop |

A new switch needs one line in `kComfortFlags`; the settings file and the settings dialog follow from it.

## Tests

`tests/core/comfort_settings_test.cpp`, `tests/ui/comfort_keys_test.cpp`, `tests/ui/comfort_layer_test.cpp`, `tests/ui/settings_screen_test.cpp`,
`tests/ui/tooltips_test.cpp`, `tests/app/comforts_test.cpp`; the log and the run: [`message-log.md`](message-log.md).
