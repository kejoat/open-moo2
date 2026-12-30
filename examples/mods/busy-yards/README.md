# Busy Yards: the first example mod

A mod with nine numbers in four tables and a name for one building in English and German. Try it: `openmoo2-tool mod check examples/mods/busy-yards`, then
`openmoo2-tool mod pack examples/mods/busy-yards busy-yards.ommod`, copy the file into the folder `mods` and switch it on in the window Mods.

| Number | Before | Now | What it is |
|---|---|---|---|
| `economy.building_cost.7`, `.36`, `.34` | 60, 150, 200 | 45, 110, 160 | cost of three buildings that raise the production |
| `economy.pollution_tolerance.0` to `.2` | 2, 4, 6 | 3, 6, 9 | pollution a tiny, small and medium planet stands |
| `design.hull.2.0` | 250 | 300 | cost of the third ship size |
| `design.hull.2.2` and `combat.hull_tactical.2.0` | 30 | 40 | its hit points: the design screen and the battle have a table each, so both change |

| Name | In `names/en.json` | In `names/de.json` |
|---|---|---|
| `building:7`, the cheapest of the three buildings | Busy Workshop | Fleißige Werkstatt |
| `technology:22`, which brings it | the same | the same |

The building and its technology have a name each in the game, so the mod gives it to both ([`docs/modding/names.md`](../../../docs/modding/names.md)).

Licence: that of the project, AGPL-3.0-only ([`LICENSE`](../../../LICENSE)). A mod of your own may have any licence you like.
