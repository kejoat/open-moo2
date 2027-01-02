# Making mods for OpenMOO2

[Deutsch](README.de.md)

A mod changes the game: it is one file with **numbers**, **names**, **music**, **sounds** and **pictures** that take the place of the game's. Mods belong to the Remake; Classic
is the original game and never opens their folder.

| You want to | Page |
|---|---|
| make your first mod in ten minutes | [`getting-started.md`](getting-started.md) |
| look up `mod.json`, folders, limits, order and messages | [`package.md`](package.md) |
| find the number or the switch you want to change | [`rules.md`](rules.md) |
| replace music and sounds | [`sounds.md`](sounds.md) |
| replace a picture | [`pictures.md`](pictures.md) |
| give buildings, technologies, ship parts and races other names | [`names.md`](names.md) |
| see a finished one | [`examples/mods/busy-yards`](../../examples/mods/busy-yards/README.md) (numbers and a name), [`examples/mods/own-tones`](../../examples/mods/own-tones/README.md) (sounds) |
| see other prices for the race picks | [`examples/mods/fair-picks`](../../examples/mods/fair-picks/README.md) |
| see switches of the rules set by a mod | [`examples/mods/quiet-borders`](../../examples/mods/quiet-borders/README.md) |

**A campaign with a script** is no mod but its own thing: [`scripts.md`](scripts.md).

## What works today

- **Numbers of the rules:** 395 tables with more than 10,000 numbers: cost and space of parts, damage, buildings and what they give, research, growth, chances of
  events, the galaxy, the council, the computer players.
- **Switches of the rules:** those of the Rules window before a new game, for example a galaxy without wormholes. The player can still change each of them: [`rules.md`](rules.md#switches).
- **Music and sounds:** WAV, FLAC and OGG files in place of 28 pieces and 51 sounds.
- **Names** of technologies, buildings, weapons and other parts, ship sizes and races, in one or more languages.
- **A script** for small events between two turns, in a game with one person: [`package.md`](package.md) "Script".
- **Pictures:** a PNG in place of a still picture, in its size and its colours. Not yet: animations, and buttons with a picture for "pressed" (such files are left out with a note).
- Not planned for 1.0: new races, technologies, buildings or ship sizes beside those of the original.

## What a player can count on

- The numbers and switches of a mod count **from the next new game on**, its names, sounds and pictures at once. The game keeps the changed numbers and switches in its save. It goes on when the mod is deleted, changed or
  replaced by a newer version, also on another computer.
- A file with a mistake changes nothing at all, and the window says what is wrong, with file and line.
- A mod holds no program. A script is a text that runs in a closed room inside the game: it reaches no files, no network and no other program, and the player is asked first. The game reads a mod without unpacking it to the disk.

The project hosts no mods of others and has no list of them. You pass on your file yourself. What you put into it, and whether you may, is your own
matter. Your mod has whatever licence you choose. Our examples hold only our own work and have the licence of the project (AGPL-3.0-only): a mod that you
build out of one of them keeps that licence. A mod that you begin yourself does not have to.

Plan and reasons: [`docs/design/mods.md`](../design/mods.md).
