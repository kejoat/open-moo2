# The mouse pointers of the Remake (#2426, #2440)

Remake only. Classic shows the original's pointer, whatever was chosen in the settings (`app::pointer_style`; only `pointer = system` written by hand or `--pointer system` gives the system's), and has no movements (`effective_comfort_settings`). What the
original does: [`../re/mouse-pointer.md`](../re/mouse-pointer.md).

## What the player chooses

Setting `pointer`, page Controls, "Mouse pointer" (decided by the owner, S191):

| Choice | In the file | Shows |
|---|---|---|
| the system's (default) | `auto` or `system` | a plain arrow, two and a quarter times as large as the system's (#2619, #2981, [`../re/mouse-pointer.md`](../re/mouse-pointer.md) "The size of the pointer"); no kinds |
| the original's | `original` | the 20 pictures of the player's data, as large as the drawn ones (#2818) |
| your race | `own_race` | the set of the race whose picture the player has; until a game has started the original's. With several people at one computer that of the one the open window is for (`human_at_computer`), so also in a battle or a talk after somebody else has ended the turn. Where that is nobody alone (a call to the computer, two people who fight each other) that of the one who ended the turn last |
| one race | `race_1` to `race_13` | always this set; the numbers are the order of the race selection. The names in the settings come from the player's data, or from a mod that calls the people otherwise |
| own pictures | `own_files` | the player's own files, see below |

A file from before knows only the first three words, and they mean the same as then. `--pointer WORD` takes the same words for one run. The row shows the normal pointer of the
choice beside its name, 16 dots high whatever size is chosen, and in the 256 colours of the screen below (the main menu has no violet and no olive), and the pointer itself changes at once in its own colours.

`pointer_scale` counts for every kind. `pointer_moves` says when the races' sets move (#2936, `pointers_move`): `auto` (at first) as the other animations, so not while the game's own switch for the animations is off and not with "Calm pictures" or
"Epilepsy friendly" ([`accessibility.md`](accessibility.md)); `always` also then: a pointer is a small spot, far below what the epilepsy switch limits; `never`. A pointer that stands still shows the first picture of its rest.
A file from before has `true` or `false`: they count as `auto` and `never`.
All three settings stop a click in progress immediately, even when the waiting pointer takes over.

## The kinds

`ui::pointer_use` turns the original's pointer number into a shape, so every screen stays as it is and says its number as before:

| Shape | Number outside a battle | In a battle | At rest | On a click | Over a ship |
|---|---|---|---|---|---|
| normal | 1 | 1 | still, or calm | the finger presses, left or right button | |
| denied | 2 | 2 | calm | shakes with a red flash | |
| waiting | 7 to 10 | 15 to 18 | a loop | | |
| boarding | | 3 | (never seen: the original has this pointer over ships only) | | the figure moves |
| move, eight ways | | 4 to 11 | calm | a burst of the engine | |
| attack | | 12 | glows softly | fires | |
| scan | | 13, 14 | a calm scan | | a faster one |

**What a set does not have shows the original's picture**: the questions (16 to 19) in every built-in set, and in the player's own whatever has no file. Where the original has an empty picture
or none (0, 6, 20), and over the films, there is no pointer, as with the original's.

## Who draws it

A set is a picture of the window's own pointer (`platform::Window::set_pointer_film`), like the plain arrow of #2425. The original's pictures go the same way in the Remake: as a set without a drawing of its
own, for which they stand in (#2818; until then the game drew them into its picture, as Classic does). So the system moves it without delay, also over the black bars
and while the game paints or works a turn out.

- **`app::PointerLook`** says in every round what is wanted, and hands something over only when it is another film, another size, or a click.
- **The window's thread plays the film** by its own clock, in every round of its loop (`Window::turn_pointer`). The game's thread has nothing to do with the single pictures.
  The waiting pointer therefore moves while a turn that starts by itself is worked out.
- **A film of a click** plays once and then gives way to the rest. It goes on to its end when the wait begins that the click has asked for: in a battle the pointer is the clock from the next picture
  on, and the shot would never be seen. Every other kind comes at once.
- **A click is never held up or moved.** The screens get it before anybody asks for the pointer, the place of the mouse is the place that counts (`Screen::system_pointer`, as with the
  system's arrow), and the dot that clicks is the same in every picture of a shape. The original's pictures in a battle, whose middle counts, are hung there with their middle.
- **The waiting pointer** stands where the original has its clock ([`../re/mouse-pointer.md`](../re/mouse-pointer.md) "The clock"): over turns that start by themselves, and while a game is read if the mouse
  was moving. Unlike there also in a turn that the player ends, once it takes longer than half a second (#2506, [`turn-moments.md`](turn-moments.md) "The sign"). Where a set has no waiting pointer the original's clock stands there; that of a battle (15 to 18, 18 pictures a second) goes to the window as one film.

**Size.** At 100 % a drawing takes 24 dots of the game's picture on a side (`render::kPointerDots`), half as much again as from 2026-12-30 to 2027-01-01 (16; half a square of a battle, too small for the owner, #2981; 32 before, too large, #2620). Its own 32 dots are then three quarters of a dot each. There is no size of its own for battles (S217).
**The original's pictures take the same room** (owner, 2026-12-31, #2818: at the same setting all three kinds are about equally large), alone and where they stand in for a missing kind: at 100 % the 24 dots they have,
4 pixels each at 2160 rows and 2 at 1080. Where a whole number of pixels for a dot of the game's picture is not more than an eighth away it is taken, so the drawings keep hard edges:
4 at 2160 rows (4.5 exactly), 2 at 1080, which is 96 and 48 pixels for a drawing. The other sizes are worked out from that one, so each of them is really another one (#2615): 48, 72, 96, 120, 144 and 192
at 2160 rows. Else, and in windows of fewer rows, each pixel is the mean of what lies under it. One place
works the size out for every kind, in a battle too: `sized` in `PointerLook::follow`.
The race relations draw their question into the picture itself, with whole dots (`ui::original_pointer_percent`).
**The questions are words**, so they are never smaller than the game's other small letters, a dot of the picture for each of their 24: they are as at 100 % up to there and grow from then on.
At least 12 pixels (`kFewestPointerSide`): looked at on 2026-12-30, a smaller hand is only a spot. With 480 rows 50 % is just as large. At most 240 (256 is what is safe on every system, and 240 has whole pixels for each of the 24 dots): only windows of more than 2400 rows come so far, and at 4320 rows
125, 150 and 200 % are equally large. A tooltip begins right below the pointer that is shown (`ui::pointer_gap`).

**F12** saves a picture of the window with the pointer ([`window-pictures.md`](window-pictures.md)). `--snap-pointer` lays the pointer over the pictures of test runs (`PointerLook::lay_over`); in a run without a clock each tick has its time, so they are the same every time.

## The form of the drawings

The 13 sets are the project's own work, drawn for it and chosen by the owner; nothing is cut from the original or modelled on its pictures. They have the project's licence (AGPL-3.0-only, `LICENSE`), as
its icon has. They lie in `src/ui/src/pointer_sets/`, one file for each shape with one text for each race, and are compiled into the program: no file can be missing.

```
hot 16 18          the dot that clicks: column, row
a 10204a           a letter and its colour (red, green, blue; two more digits = how far it covers)
idle 120           from here on the pictures at rest, 120 ms each; "click" and "hover" in the same way
+                  a new picture: it begins as the one before it (the first one empty),
3 4 aab.           and in row 3 from column 4 on these letters stand; a point is a clear dot
= 0                a picture that is equal to number 0 of this text
```

`ui::read_pointer_shape` reads it when a set is first asked for. A test compares every pixel with the check sum of the drawings, so a change is made on purpose or not at all.

## The player's own pictures

Folder `pictures/pointers` beside the folder of the save games (`app::own_pointers_folder`), as for the other own pictures ([`own-pictures.md`](own-pictures.md)).

| Name | Kind | Clicks with |
|---|---|---|
| `normal.png` | the normal pointer | its upper left corner |
| `attack.png`, `scan.png`, `boarding.png`, `denied.png`, `waiting.png` | as in the table above | its middle |
| `move-e.png`, `move-ne.png`, `move-n.png`, `move-nw.png`, `move-w.png`, `move-sw.png`, `move-s.png`, `move-se.png` | the way a ship would face: e = right, n = up | its middle |

- **PNG with 8 bits for each colour, not interlaced, as wide as high, 16 to 256 pixels on a side, at most 1 MB.** Transparency counts, also half of it. Any letter case.
- Each is shown as large as the built-in ones, so 64 pixels give a finer picture, not a larger one. They stand still.
- One file is enough: the other kinds show the original's.
- The folder is read when the choice is made and at the start of the program with this choice. After a change choose "Own pictures" again, or open the
  list of own pictures (options, page Graphics, [`own-files.md`](own-files.md)): it looks anew and says for every file whether it is in use.

**Files from outside** (`app::read_own_pointers`): at most 1000 entries of the folder are looked at, and only files with one of the 14 names are opened. Size of the file, format and dimensions are checked in this
order before anything is unpacked; the reader is our own PNG reader, which is fuzzed (`fuzz_png`), here with its transparency (`formats::decode_png_rgba`). A file that cannot be
used leaves the original's picture for its kind, a line in the small log, and one box that names the first of them and what a file has to be. One that only could not be read at the moment is in the
log alone. With no usable file the explanation of the row says so.

## Tests

`pointer_set_test` (drawings, numbers, wrong texts), `pointer_film_test` (which picture when, sizes, the dot that clicks), `pointer_look_test` (clicks, waiting, movements off),
`own_pointers_test` (hostile files), `png_transparency_test`, `window_beside_test` (the window plays on while the loop is busy), and with the player's data `pointer_set_data_test`:
whose set is seen when, Classic's pictures with every choice, the same screens after the same clicks with every kind of pointer, and the clock while a game is read, also out of a battle.
