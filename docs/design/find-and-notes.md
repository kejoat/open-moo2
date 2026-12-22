# Find by name (issue #298)

Status 2026-12-22. A comfort of the Remake ([`comfort-features.md`](comfort-features.md)). It has a switch, is
forced off in Classic, change no rule and no random draw and write nothing into the original's save content.

## Find by name (#298)

**J** ("jump") on the galaxy map (switch `find_by_name`, default on) opens a window in the metal look: an input line and the list
of what matches, narrowing with every letter. **Enter** or a click goes there; Escape, a right click or a click beside
the window closes it. Up / Down / Page Up / Page Down / Home / End and the wheel move in the list.

| Kind | What is in the list | Going there |
|---|---|---|
| Star | stars whose name the player knows (explored, or the name shows on the map) | the star's box |
| Colony | the player's own colonies (name of the planet) | the colony screen |
| Fleet | the fleets the player sees: own ones under the first ship's name, others under the empire's (a monster under its own); the detail says how many ships and where | the fleet panel |
| Leader | the leaders of the leaders screen (hired or offered); the detail holds the title and the post | the star of a colony leader, the fleet of a ship officer; without a post the leaders screen |

- A zoomed-in map first moves so that the star is in the middle (as far as the galaxy's borders allow). The same jump is
  used by the message log, with its check of what the player may know (`event_place_known`).
- **Matching** (`ui/text_input`): part of the name or of the detail; upper and lower case do not matter; an umlaut is
  found by its base letter and by the letter with "e" (both ways), the sharp s by "ss". Names that begin with the text
  come first, then by kind and name.

## Typing

The windows get key events, no system text input: letters (Shift for capitals), digits, space, `- + , . /`, and the
German keys of the umlauts and the sharp s (*hypothesis*: seen as their Latin-1 key codes; not tried with a German
keyboard).

## Code

| Part | Where |
|---|---|
| matching, typing | `ui/text_input.*` |
| window | `ui/find_screen.*` |
| the list of what can be found, the jump | `app/find_notes.*` |

## Tests

`tests/ui/find_screen_test.cpp`, `tests/app/find_notes_test.cpp`.
