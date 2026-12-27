# Text fields (#1459)

One text field for every place where the Remake takes letters: cursor, marking, copy and paste, several lines. It is step E1 of
[`campaign-editor-steps.md`](campaign-editor-steps.md). **Classic types as the original does**; it never reaches this code.

## Where letters are typed

Every place, looked up in the code on 2026-12-27:

| Place | Screen | Stored | Limit |
|---|---|---|---|
| Name of a save | `GameMenuScreen` | save | 30 signs, 200 pixels |
| Name of the ruler | `RulerNameScreen` (new game, several people, campaign) | save | the text so far below 103 pixels |
| Name of a star: home star, first colony there | `HomeStarPromptScreen`, over the map or inside `LandingScreen` | save | 14 signs, the text so far at most 112 pixels |
| Name of an own race | `CustomRaceScreen` | save and the file of the last race | 14 signs, 152 pixels |
| Name of a ship design | `ShipDesignScreen` | save | 14 signs, the text so far at most 134 pixels |
| Name of a ship | `ShipWindowScreen` | save | 14 signs, the text so far at most 103 pixels |
| Note at a star | `NoteEditScreen` | Remake save | 240 bytes, several lines |
| Name of a build list | `BuildListEditScreen` | settings file | 24 bytes |
| Find by name | `FindScreen` | nowhere | 40 bytes |
| Search of the encyclopedia | `EncyclopediaScreen` | nowhere | 30 bytes |

A colony has no name of its own: it has that of its star. The page for own keys takes one key press, no text. The import screen chooses folders
with the system's window. The viewer has no text field.

The limits of the first six are the original's ([`../re/new-game.md`](../re/new-game.md), [`../re/ship-window.md`](../re/ship-window.md),
[`../re/ship-design-screen.md`](../re/ship-design-screen.md)), so every name still fits into its save file.

## Which signs

A field takes what its font can draw; anything else is not taken. `ui::text_sign` decides it for keys and for pasted text.

| `TextSigns` | English data | German data |
|---|---|---|
| names (`game`, `german`) | 0x20 to 0x7D without `_` and `\|` | the same without `[ ] { } # $ \|`, with umlauts and the sharp s, stored as those seven codes |
| the Remake's own (`own`, `own_german`) | 0x20 to 0x7D, umlauts, sharp s, as UTF-8 | the same without `[ ] { } # $ \|` |
| Classic (`original`) | 0x20 to 0x7E without `_` | the same |

- The font of the ruler's and the stars' names has no `|` (found by the test over all signs), so no name takes it.
- So `?`, `!`, quotes and brackets are all there. With German data the seven signs would show as umlauts; up to batch 148 the Remake took them.
- Curly quotes, long dashes and special blanks become the plain ones, typed or pasted.
- Letters with other accents, other alphabets and `~` are not taken: the fonts have no picture for them. Inter comes with step E4.

## Keys

| Keys | What they do |
|---|---|
| Left, Right; with Ctrl | a sign, a word |
| Home, End | the beginning and the end; in a note those of the line, with Ctrl of the text |
| the same with Shift; the mouse held down; a double click | mark; a word |
| Ctrl + A, C, X, V | mark all, copy, cut, paste |
| Backspace, Delete; with Ctrl | a sign, a word; Ctrl + Backspace empties a name (#1398) |
| Shift + Enter | a new line, in a note |

- A letter takes the place of what is marked. A field opens with the cursor at the end and nothing marked.
- Where Backspace as the first key emptied the field (save, ship, ship design) it still does.
- **Find:** Up, Down, Page Up, Page Down, Home and End stay with the list; with Shift, Home and End mark.
- **Encyclopedia:** Up, Down, Home and End stay with the list, with or without Shift. Left goes back a page while the search is empty, else it moves the cursor.
- **Note:** Up and Down go through the lines; with a single line they choose the sign, as before. Tab and Shift + Tab always choose it. Delete takes
  letters. In an empty text it removes the note, but not while it is held down after the last letter. Four lines are seen, the text scrolls with the cursor.
- **Own race:** Enter ends the typing, Escape too and brings the name from before back.

**The program's own keys are silent** while a field is open in the Remake: letters, also with Ctrl or Alt, cursor keys, Backspace and Delete go to
the field alone (`app::is_field_key`), whatever the player bound them to. Of F1 to F12 only F1, F10 and F11 work. So F5 does not save in the encyclopedia or the find window.

## Pasting

`Window::copied_text` reads at most 16 KB. `ui::pasted_text` then leaves out what is no UTF-8 and what the field does not take, makes blanks of tabs
and of line breaks (a note keeps its line breaks), and joins a letter with dots that come as a sign of their own. As much goes in as fits. There is no question and no message;
when nothing can be used, the text and its marking stay. In a run without a window SDL keeps a clipboard of its own, so a test never touches the player's.

## How it works

- The system sends characters as text events (`Window::take_text`, #874), so every keyboard layout and dead keys work. See [`key-bindings.md`](key-bindings.md) "Text fields".
- `ui::TextEdit` holds cursor and marking and changes the text the screen hands to it. It knows no SDL and draws nothing.
- The screen stack gives the top screen `TextTools` (signs of the data, clipboard) before each input, in Classic none. A screen without tools types as the original:
  the two ways stand side by side in the six screens of the game.
- `text_edit_draw` draws: what is marked on dark blue, the cursor as the line under its place, as the original's list of saves has it.
- A note keeps its line breaks as `\n` in its line of the save. An older program shows these two signs and cuts the text at 60 bytes when it saves.

## Not there

- Undo in a field; it comes with the commands of the editor (E2).
- The place of the extra window that some languages are typed with. No font here has their signs.
- Shift and a click to mark up to there.

## Tests

`tests/ui/text_edit_test.cpp` (the field, and 160,000 random inputs), one test `[text-edit]` for each screen beside its other tests, each of the six names in Classic
too; `tests/app/options_test.cpp` (signs, keys); `tests/platform/window_test.cpp` (clipboard); `tests/ui/text_fields_data_test.cpp` (every sign has a picture in the fonts of the data).
