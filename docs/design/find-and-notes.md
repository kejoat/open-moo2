# Find by name and own notes on the map (issues #298 and #304)

Status 2026-12-22. Two comforts of the Remake ([`comfort-features.md`](comfort-features.md)). Both have a switch, are
forced off in Classic, change no rule and no random draw and write nothing into the original's save content.

## Find by name (#298)

**J** ("jump") on the galaxy map (switch `find_by_name`, default on) opens a window in the metal look: an input line and the list
of what matches, narrowing with every letter. **Enter** or a click goes there; Escape, a right click or a click beside
the window closes it. Up / Down / Page Up / Page Down / Home / End and the wheel move in the list; the marked entry is
always one that is seen (after the wheel the one under the pointer, #1346).

| Kind | What is in the list | Going there |
|---|---|---|
| Star | stars whose name the player knows (explored, or the name shows on the map) | the star's box |
| Colony | the player's own colonies (name of the planet) | the colony screen |
| Fleet | the fleets the player sees: own ones under the first ship's name, others under the empire's (a monster under its own); the detail says how many ships and where | the fleet panel |
| Leader | the leaders of the leaders screen (hired or offered); the detail holds the title and the post | the star of a colony leader, the fleet of a ship officer; without a post, or while the ship is in a refit (it belongs to no fleet then, #1354), the leaders screen |

- A zoomed-in map first moves so that the star is in the middle (as far as the galaxy's borders allow). The same jump is
  used by the message log, with its check of what the player may know (`event_place_known`).
- **Matching** (`ui/text_input`): part of the name or of the detail; upper and lower case do not matter; an umlaut is
  found by its base letter and by the letter with "e" (both ways), the sharp s by "ss". Names that begin with the text
  come first, then by kind and name.
- **Names from the save** are single bytes in the codes of the data's fonts (Latin-1 for the umlauts; the German fonts also
  keep them on ASCII symbols). Every window of the Remake that shows one turns it into UTF-8 first (`data_name`,
  `render::font_text_to_utf8`): find, notes, message log, build lists, replay. A byte the font cannot show is "?".

## Own notes on the map (#304)

One note per star and empire: a sign (attack, defend, settle, avoid, note) and a text of at most 240 bytes, also in several lines (switch
`map_notes`, default on).

- **In the star's box** a strip below it (above it when there is no room) shows the note; **B** (or the player's own key, which the strip names) or a click on the strip
  opens the editor. Tab or a click choose the sign (Up / Down too while the text has one line), typing writes the text,
  Shift + Enter begins a new line, Enter or OK keeps, DELETE (or Del in an empty text) removes, Escape, CANCEL or a right click leave it as it
  was. Four lines are seen, more scroll. On the map, in the star's box and in the list a note stands in one line.
- A line being typed (find, build list names, the encyclopedia's search) never leaves its window: the part with the
  cursor is shown, "..." stands for a hidden beginning (`line_view`).
- **On the map** each note is a small plate with its letter (A, D, S, X, N; German A, V, B, X, N) in the sign's colour
  at the lower right of the star. The letters are pixels of our own, with black between them and the frame (#1893). With the pointer on the star or the plate the words are shown.
- **B on the map** lists all notes: a click or Enter goes to the star, a right click or E changes a note, Del removes it,
  NEW NOTE or N chooses a star by name (the find window with stars only). Up / Down / Page Up / Page Down / Home / End move the
  mark, which is always on a note that is seen: Del never removes another one (#1346). B or the player's own key closes the list, but E and N keep their
  meaning there (#2560).
- A note may stand at any star, also one without a known name (the list then says "Unknown star"): it is the player's own
  writing and tells nothing he did not write.
- With several humans at one computer every empire has its own notes; nothing is shown while nobody has sat down.

### Where they are kept

The ancillary section `note` of the Remake save ([`remake-save.md`](remake-save.md)); not in the sidecar of a save in
the original's format, so a game given back to the original has none (as the message log, [`message-log.md`](message-log.md)).
However many and long the notes are, they never stop a save (#2143).

## Typing

One field for all windows, with cursor, marking, copy and paste: [`text-fields.md`](text-fields.md).

## Code

| Part | Where |
|---|---|
| notes and their lines | `core/map_notes.*` |
| matching | `ui/text_input.*` |
| typing | `ui/text_edit.*`, `ui/text_edit_draw.*` |
| windows | `ui/find_screen.*`, `ui/note_screens.*` |
| marks, strip, the list of what can be found, the jump | `app/find_notes.*`; hooks `GalaxyMapScreen::set_decoration`, `StarSystemPopup::set_footer` |
| save | `save/remake_save.*` (`note`), `Sidecar::map_notes` |

## Tests

`tests/core/map_notes_test.cpp`, `tests/ui/find_screen_test.cpp`, `tests/ui/note_screens_test.cpp`,
`tests/save/remake_save_notes_test.cpp`, `tests/app/find_notes_test.cpp`, `tests/ui/long_line_test.cpp`.
