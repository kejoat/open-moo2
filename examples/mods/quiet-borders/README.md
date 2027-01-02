# Quiet Borders: an example mod for the switches of the rules

A mod with two switches of the Rules window and no number. Try it: `openmoo2-tool mod check examples/mods/quiet-borders`,
then `openmoo2-tool mod pack examples/mods/quiet-borders quiet-borders.ommod`, copy the file into the folder `mods` and switch it on in the window Mods.
It counts from the next new game on.

| Switch | Now | What it does |
|---|---|---|
| `opt.galaxy.no_wormholes` | on | no two stars are joined by a wormhole |
| `opt.galaxy.rare_space_monsters` | on | about a third as many space monsters |

The Rules window before a new game shows "Mod" behind both lines (only behind the first when the player has "No space monsters" on: then the second does nothing). The player can change each of them, and then his choice counts.
How often there are monsters is one setting with several steps, so this mod decides the whole setting. How switches work:
[`rules.md`](../../../docs/modding/rules.md#switches).

Licence: that of the project, AGPL-3.0-only ([`LICENSE`](../../../LICENSE)). A mod of your own may have any licence you like.
