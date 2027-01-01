# Own keys (#299)

In the Remake every action the program reaches with a key can get other keys: settings (F10), page Controls,
"Change the keys...". Classic keeps the original's keys and has no such page.

## The page

One line per action with two keys. A click on a key waits for the new one (Esc cancels, Delete gives the key up); a
right click on a line gives the action the program's own keys back; Default does so for every action. Accept keeps the keys, Cancel brings the old ones back. A key that two
actions use on the same screen is marked with "!" and another colour, and the text below the list names the other
action. The same for a key that hides a letter of a screen itself, such as S (SCRAP) on the fleets screen (#1298): the text names the
screen. A key with Shift hides nothing, the letter alone still works there. The list never scrolls away from its mark (#1387). F10, F11, F12, Alt+Enter, Esc, Enter and the arrow keys cannot be chosen.
F1 on a settings page always explains the page, also when another action has the key: a quick save put on F1 does not save there (#2223).

The arrows, Tab, Enter and Space also move and press the mark in a window, Shift + Enter explains it ([`play-without-mouse.md`](play-without-mouse.md)). An own key goes
first: who has put an action on Tab or Space that works in such a window has the arrows and Enter left.

## The number pad

A key of the number pad is the same key as the one it stands for (#810), so it needs no line of its own on the page and
none in the settings file; files written before go on as they are. A press on the pad in the page writes the digit.

| Keys | Num Lock on | Num Lock off |
|---|---|---|
| 0 to 9 | the digits | Home, Up, Page Up, Left, Right, End, Down, Page Down as printed on them; 5 and 0 nothing |
| the point | `.` | Delete |
| `/`, `+`, `-`, Enter | the same key beside the letters | the same |
| `*` | `*` in a text field; cannot be chosen as an own key | the same |

Shift turns Num Lock round, as the BIOS of the PC does. So an own key "Shift+4" is pressed above the letters. Alt+Enter
works with the pad's Enter.

**Classic** does what the original does ([`../re/input-fields.md`](../re/input-fields.md) "The number pad"): the same with
Num Lock except `/`, which does nothing there, and nothing at all without it.

`platform::pad_key` translates a press before the program sees it, for the game, the first start and the viewer. SDL
could do that itself (`SDL_HINT_KEYCODE_OPTIONS`, "hide_numpad"), but then nobody could tell a cursor key of the pad from
the others, which Classic needs, and Shift would not count.

## The mouse

Ctrl + left click is a right click (Remake, #1601, [`accessibility.md`](accessibility.md) "One mouse button"). It cannot be
changed. F1 lists it.

## Text fields

While a text field is open (`Screen::takes_text`), characters come from the system's text input, so every keyboard language types what is printed on its keys
(#874); `Window::take_text` switches it on and off. A press that writes a character is no key then, so it counts once; Backspace, Enter, Escape, the arrows and
everything with Ctrl or Alt stay keys. Everywhere else keys stay keys. In the Remake an open field has these keys for itself: no key of the player's own and
no shortcut of the program sees them (#1459). What the keys do and every place with a field: [`text-fields.md`](text-fields.md). `app::typed_event` decides what a field takes:

| Field | Characters |
|---|---|
| Classic | 0x20 to 0x7E without `_`, as the original |
| names of the game | 0x20 to 0x7D without `_` and `\|`; with German data without `[ ] { } # $ \|`, but with the umlauts and the sharp s, stored as those seven characters; with French, Spanish and Italian data the same way with the signs of their fonts (#2147) |
| the Remake's own (search, notes, build lists, encyclopedia) | 0x20 to 0x7D, umlauts, sharp s; with German data without those seven |

The characters of a name are the original's own codes, so saves stay readable for it and for older versions of this program. No file is named after a name.

## How it works

The screens and the comforts know only the program's own keys. `ui::apply_key_bindings` turns a pressed key into the
key of the action it is bound to, before anything sees the press, and drops a key that was moved away from its action.
A letter that was moved away does nothing with Shift either, unless Shift + letter is an action's own key (Shift + T). A letter, digit or sign
with Ctrl or Alt held is no key (both modes, as in the original).
The player's own key of a window (notes, message log, build lists, replay) closes it, too, but the window's own letters go first
(`letter_of_window`, #2560): with "Notes" on E, E still changes a note there. The same holds for + and - (with Shift, too, as on an American keyboard) and for Space where it has a use. The
tooltip of the replay names only a key that leaves it. A new letter of such a window gets its place in that function.
Each key works on the screens its action belongs to (`KeyScope`): a letter for the galaxy map does nothing to a name
being typed elsewhere. The list of keys (F1) shows the player's keys, its second column moving right for long ones (which are then written shorter, "Umsch.+B"); a tooltip names the player's key where its button has one. An action without a key
has a dash there ("- / N", #884); a line whose keys belong to one screen alone names that in `KeyHelp::action` and keeps its letters (#883).

**Texts that name a key** (#892) hold the action in braces, never a letter: `{quick_save} saves the game at once`. `with_keys()`
(`core/key_texts.hpp`) puts the player's first key there, or "(no key)". So the explanations of the settings, the line below a star's box and
the tutorial are always right. The comments of the settings file show the program's own keys and name the lines of the player's. Keys that
cannot be chosen and those of one screen alone (N and K on the leaders screen, E in the list of notes) are written as they are.
A test in `tests/ui/key_map_test.cpp` looks for fixed letters in all texts of the program.

The letters the screens react to themselves stand in `kScreenLetters` (`ui/key_map.cpp`), only for the "!": **a new letter of a screen
gets its place there**.

**`<` and `>`** lie on another key on every keyboard. The window reports the sign a press writes beside the key (`platform::Event::sign`);
`ui::with_sign` makes a key of it on the colony and the build screen, after an own key chosen with Shift; an own key on the comma alone leaves `<` alone. In Classic it does so on every
screen, as the original sees only the character; in the Remake a comma with Shift stays a comma elsewhere.

The table of actions is `core/key_bindings.hpp` (`kKeyActions`); a new key of the program gets a line there and, for
F1, one in `ui/comfort_keys.cpp`.

## In the settings file

Only actions with other keys than the program's own are written, one line each, two keys:

```
key_colonies = K, F2
key_quick_save = none, none
```

Names: a letter, a digit, `+ - , . /`, `F1` to `F9`, `Tab`, `Space`, each with `Shift+` if wanted, or `none`.
Of a line with a third key the first two count; the start says so (#2230).
