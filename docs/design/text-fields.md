# Text fields (#1459)

One text field for every place where the Remake takes letters: cursor, marking, copy and paste, several lines. It is step E1 of
[`campaign-editor-steps.md`](campaign-editor-steps.md). **Classic types as the original does**; it never reaches this code.

## Where letters are typed

Every place, looked up in the code on 2026-12-27:

| Place | Screen | Stored | Limit |
|---|---|---|---|
| Name of a save | `SaveScreen` (Classic: `GameMenuScreen`) | save | 30 signs, 200 pixels |
| Name of the ruler | `RulerNameScreen` (new game, several people, campaign) | save | 19 signs (what the save keeps), the text so far below 103 pixels |
| Name of a star: home star, first colony there | `HomeStarPromptScreen`, over the map or inside `LandingScreen` | save | 14 signs, the text so far at most 112 pixels |
| Name of an own race | `CustomRaceScreen` | save and the file of the last race | 14 signs, 152 pixels |
| Name of a ship design | `ShipDesignScreen` | save | 14 signs, the text so far at most 134 pixels |
| Name of a ship | `ShipWindowScreen` | save | 14 signs, the text so far at most 103 pixels |
| Note at a star | `NoteEditScreen` | Remake save | 240 bytes, several lines |
| Name of a build list | `BuildListEditScreen` | settings file | 24 bytes |
| Find by name | `FindScreen` | nowhere | 40 bytes |
| Name of a playthrough (#2974) | `LoadScreen` | `playthroughs.txt` beside the saves | 40 letters, as wide as its line |
| Search of the encyclopedia | `EncyclopediaScreen` | nowhere | 30 bytes |
| Campaign editor (#1638): name, words of the two boxes | `EditorScreen` | files of the campaign | 60 bytes; 1500 bytes, several lines (Enter makes a new one) |
| Chart of the campaign editor (#1948): names; answers; the question of a choice; pages of a scene or an ending | `ChartScreen` | files of the campaign | 60, 90, 300 and 1500 bytes; question and pages have several lines |
| Goals and events of the campaign editor (#2100): what the player reads; a note; names of ships, of things to remember and of ends | `MapRulesScreen` | files of the campaign | 1500 bytes, several lines; 400; 30 |
| Campaign editor: name of a star | `EditorScreen`, `MapRulesScreen` | files of the campaign | 14 letters, the text so far at most 112 pixels, as in the game |

A colony has no name of its own: it has that of its star. The page for own keys takes one key press, no text. The import screen chooses folders
with the system's window. The viewer has no text field.

The limits of the first six are the original's, but for the 19 signs of the ruler's name: Classic asks for the width alone, and the save cuts the name ([`../re/new-game.md`](../re/new-game.md), [`../re/ship-window.md`](../re/ship-window.md),
[`../re/ship-design-screen.md`](../re/ship-design-screen.md)), so every name still fits into its save file.

## Which signs

A field takes what its font can draw; anything else is not taken. `ui::text_sign` decides it for keys and for pasted text.

| `TextSigns` | English data | German data |
|---|---|---|
| names (`game`, `german`; `french`, `spanish`, `italian` the same way with the signs of their fonts, #2147) | 0x20 to 0x7D without `_` and `\|` | the same without `[ ] { } # $ \|`, with umlauts and the sharp s, stored as those seven codes |
| the Remake's own (`own`, `own_german`) | 0x20 to 0x7D, umlauts, sharp s, as UTF-8 | the same without `[ ] { } # $ \|` |
| Classic (`original`) | 0x20 to 0x7E without `_` | the same |

- The font of the ruler's and the stars' names has no `|` (found by the test over all signs), so no name takes it.
- So `?`, `!`, quotes and brackets are all there. With German data the seven signs would show as umlauts; up to batch 148 the Remake took them.
- Curly quotes, long dashes and special blanks become the plain ones, typed or pasted.
- In which signs a name is stored: [`data-language.md`](data-language.md) "Names in a game".
- Letters with other accents that the data's fonts lack become the plain letter. A name takes no sharp s then, and with English data no umlaut. Other alphabets and `~` are not taken: the fonts have no picture for them. Inter has them since step E4 ([`reading-font.md`](reading-font.md)), but what the player reads stands in the game's fonts.

## Keys

| Keys | What they do |
|---|---|
| Left, Right; with Ctrl | a sign, a word |
| Home, End | the beginning and the end; in a note those of the line, with Ctrl of the text |
| the same with Shift; the mouse held down; a double click | mark; a word |
| Ctrl + A, C, X, V | mark all, copy, cut, paste |
| Backspace, Delete; with Ctrl | a sign, a word; Ctrl + Backspace empties a name (#1398) |
| Shift + Enter | a new line, in a note |

- In the fields for the names of rulers, stars, own races and ship designs the mouse reaches every letter of the longest name; the original's click fields are shorter (#2570).
- A letter takes the place of what is marked. A field opens with the cursor at the end and nothing marked.
- Where Backspace as the first key emptied the field (save, ship, ship design) it still does.
- **Find:** Up, Down, Page Up, Page Down, Home and End stay with the list; with Shift, Home and End mark.
- **Encyclopedia:** Up, Down, Home and End stay with the list, with or without Shift. Left goes back a page while the search is empty, else it moves the cursor.
- **Note:** Up and Down go through the lines; with a single line they choose the sign, as before. Tab and Shift + Tab always choose it. Delete takes
  letters. In an empty text it removes the note, but only when it is pressed anew, not while it is held down (`InputEvent::repeat`, #2148). Four lines are seen, the text scrolls with the cursor.
- **Own race:** Enter ends the typing, Escape too and brings the name from before back.

**The program's own keys are silent** while a field is open in the Remake: every key but F1 to F12 goes to the screen with the field alone, whatever
the player bound it to (`app::key_while_typing`). Of the function keys the settings (F10), full screen (F11), the list of keys (F1, or the player's
own function key for it) and the quick save (F5, or the player's own) work; what is typed stays in the field and is not in the save yet. Quick load
and all others wait, because they would throw the text away.

## Pasting

`Window::copied_text` reads at most 16 KB. `ui::pasted_text` then leaves out what is no UTF-8 and what the field does not take, makes blanks of tabs
and of line breaks (a note keeps its line breaks), and joins a letter with an accent (grave, acute, circumflex, tilde, dots, cedilla) that comes as a sign of its own (#2218). As much goes in as fits. There is no question and no message;
when nothing can be used, the text and its marking stay. In a run without a window SDL keeps a clipboard of its own, so a test never touches the player's.

## How it works

- The system sends characters as text events (`Window::take_text`, #874), so every keyboard layout and dead keys work. See [`key-bindings.md`](key-bindings.md) "Text fields".
- `ui::TextEdit` holds cursor and marking and changes the text the screen hands to it. It knows no SDL and draws nothing.
- The screen stack gives the top screen `TextTools` (signs of the data, clipboard) before each input, in Classic none. A screen without tools types as the original:
  the two ways stand side by side in the six screens of the game.
- `text_edit_draw` draws: what is marked on dark blue, the cursor as the line under its place, as the original's list of saves has it.
- A note keeps its line breaks as U+2028 in its line of the save, a sign no earlier note can hold. An older program shows a `?` there and cuts the text at 60 bytes when it saves.
- When another window opens while letters are being marked, the marking ends (`Screen::other_opens`): that window gets the release of the button.
- Up and Down do not repeat while they are held, so holding one does not fill the history of the encyclopedia or race through the signs of a note.

## Not there

- Undo in a field; it comes with the commands of the editor (E2).
- The place of the extra window that some languages are typed with. No font here has their signs.
- Shift and a click to mark up to there.

## Tests

`tests/ui/text_edit_test.cpp` (the field, and 160,000 random inputs), one test `[text-edit]` for each screen beside its other tests, each of the six names in Classic
too; `tests/app/options_test.cpp` (signs, keys); `tests/platform/window_test.cpp` (clipboard); `tests/ui/text_fields_data_test.cpp` (every sign has a picture in the fonts of the data).
