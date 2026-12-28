# Making mods for OpenMOO2

[Deutsch](README.de.md)

A mod changes the game without a program of its own: it is one file with **numbers** that take the place of the game's. Mods belong to the Remake; Classic
is the original game and never opens their folder.

| You want to | Page |
|---|---|
| make your first mod in ten minutes | [`getting-started.md`](getting-started.md) |
| look up `mod.json`, folders, limits, order and messages | [`package.md`](package.md) |
| find the number you want to change | [`rules.md`](rules.md) |
| see a finished one | [`examples/mods/busy-yards`](../../examples/mods/busy-yards/README.md) |
| see other prices for the race picks | [`examples/mods/fair-picks`](../../examples/mods/fair-picks/README.md) |

**A campaign with a script** is no mod but its own thing: [`scripts.md`](scripts.md).

## What works today

- **Numbers of the rules:** 341 tables with nearly 10,000 numbers: cost and space of parts, damage, buildings, research, growth, chances of
  events, the galaxy, the council, the computer players.
- Not yet: names, sounds, pictures (such files may be in a mod already; they are left out with a note) and scripts (such a mod is refused).
- Not planned for 1.0: new races, technologies, buildings or ship sizes beside those of the original.

## What a player can count on

- A mod counts **from the next new game on**. The game keeps the changed numbers in its save. It goes on when the mod is deleted, changed or
  replaced by a newer version, also on another computer.
- A file with a mistake changes nothing at all, and the window says what is wrong, with file and line.
- A mod holds no program. The game reads it without unpacking it to the disk.

The project hosts no mods of others and has no list of them. You pass on your file yourself. What you put into it, and whether you may, is your own
matter. Your mod has whatever licence you choose. Our examples hold only our own work and have the licence of the project (AGPL-3.0-only): a mod that you
build out of one of them keeps that licence. A mod that you begin yourself does not have to.

Plan and reasons: [`docs/design/mods.md`](../design/mods.md).
