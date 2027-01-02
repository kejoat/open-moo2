# The list of own files in the game (issues #2979, #2980)

Status 2027-01-01: a window that says which music, sounds, pictures and mouse pointers of the player and of mods are in use, which are not, and why. Remake only; no
page of Classic leads to it, and Classic looks into no folder. The files themselves: [`own-sounds.md`](own-sounds.md), [`own-pictures.md`](own-pictures.md),
[`mouse-pointers.md`](mouse-pointers.md).

## For players

Options, page Sound, "Own sounds in use...", or page Graphics, "Own pictures in use...". It is one window with two pages; the left button or Tab changes the page.

| Part | What it says |
|---|---|
| top line | how many pieces, sounds, scenes or pointers are replaced, and how many files are not used; or that the switch is off |
| list, page Sound | "In use": the sound and the file or mod. "Not used": the file and the reason in a few words. "The game's own": all others, with the name a file would need |
| list, page Graphics | a group for the council, the audience, the news, the invaders, their cave and the mouse pointers, each with its files |
| below the list | where the folder is, and a few sentences about the chosen line |

"Look again" (L) looks into the folders anew, and so does every opening. What is found counts in the game at once, so no restart is needed after a file was copied.
Nothing is played for it. Only when the piece that is being played has got another file, the music changes to it, as after every other look.

## Rules

- **The list and the game have one source.** `find_own_sounds`, `look_at_own_pictures` and `read_own_pointers` write down what became of every file while they choose for the game. The list only puts
  that into words (`app/own_files_list.*`), and which picture fits the window is asked with the function of the scenes (`ui::choose_hall`).
- **It claims no more than is known.** A sound or picture is read to its end only when it is played or shown. So a line in use says that its beginning is in order; what proves damaged later stands under
  "Not used" from then on (`found_wrong`, `found_wrong_picture`).
- **No box over the list:** what it names is not told a second time.
- **The mouse pointers have a choice of their own** (page Controls, "Mouse pointer"). The switch "Own pictures" does not touch them, and the list says for each whether it counts now.
- With the switch off nothing is looked for, as before.
- Files that are no sound and no picture (notes, text files) are not named. MP3, TIFF and other kinds that other programs know are, for their owner waits for them in vain.
- A switched-on mod that cannot be read or is left out has one line; the window Mods says more about it.

## The window

`ui::OwnFilesScreen`: the metal frame and the list of the window Mods, as wide as the page of a mod (at most 760 columns), with as many lines as the canvas has room for. "Larger boxes" gives it larger
letters and higher lines. Arrows, Page Up and Down, Home and End walk through the list and pass over the headings; a text that is too long ends in dots and opens whole with R, Enter or a click. Language
and letters are followed while it is open.

Tests: `tests/ui/own_files_screen_test.cpp`, the cases `[ownlist]` in `tests/app/own_sounds_test.cpp` and `own_pictures_test.cpp`, with the player's data `tests/app/own_files_data_test.cpp`.
