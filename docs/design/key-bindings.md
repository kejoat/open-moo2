# Own keys (#299)

In the Remake every action the program reaches with a key can get other keys: settings (F10), page Controls,
"Change the keys...". Classic keeps the original's keys and has no such page.

## The page

One line per action with two keys. A click on a key waits for the new one (Esc cancels, Delete gives the key up); a
right click on a line gives the action the program's own keys back; Default does so for every action. Accept keeps the keys, Cancel brings the old ones back. A key that two
actions use on the same screen is marked with "!" and another colour, and the text below the list names the other
action. F10, F11, Alt+Enter, Esc, Enter and the arrow keys cannot be chosen.

## How it works

The screens and the comforts know only the program's own keys. `ui::apply_key_bindings` turns a pressed key into the
key of the action it is bound to, before anything sees the press, and drops a key that was moved away from its action.
Each key works on the screens its action belongs to (`KeyScope`): a letter for the galaxy map does nothing to a name
being typed elsewhere. The list of keys (F1) shows the player's keys, its second column moving right for long ones (which are then written shorter, "Umsch.+B"); the tooltips name no keys.

The table of actions is `core/key_bindings.hpp` (`kKeyActions`); a new key of the program gets a line there and, for
F1, one in `ui/comfort_keys.cpp`.

## In the settings file

Only actions with other keys than the program's own are written, one line each, two keys:

```
key_colonies = K, F2
key_quick_save = none, none
```

Names: a letter, a digit, `+ - , . /`, `F1` to `F9`, `Tab`, `Space`, each with `Shift+` if wanted, or `none`.
