# Names in a mod

[Deutsch](names.de.md)

A mod can give technologies, buildings, parts and sizes of ships, and races a name of its own. Names count as soon as the window Mods is closed, also in a running
game. They are only shown: no rule changes, and no save and no recording has them.

## The file

`names/en.json`, one file for each language in `languages` of `mod.json`. Each line has a kind, a number and the name:

```json
{
  "building:7": "Yard of Ours",
  "technology:22": "Yard of Ours",
  "weapon:3": "Ray",
  "weapons:3": "Rays",
  "race:5": "Our Folk"
}
```

| Kind | Numbers | Letters at most |
|---|---|---|
| `technology` | 0 to 211 | 35 |
| `building` | 1 to 48 | 32 |
| `weapon`, and `weapons` for several of them | 1 to 39 | 28, 31 |
| `special`, a special system of a ship | 1 to 38 | 34 |
| `armour` | 1 to 6 | 23 |
| `shield` | 0 to 5 | 25 |
| `computer` | 0 to 5 | 27 |
| `drive` | 0 to 6 | 23 |
| `hull`, a size of ship, and `hulls` for several ships of it | 0 to 5 | 15, 17 |
| `race` | 0 to 12 | 11 |

**Which number is which:** `openmoo2-tool campaign numbers building` lists all buildings with the names of your own copy of the game; the other kinds work the same way. The
names stay on your screen, a mod needs only the number. `openmoo2-tool mod check` lists the names of a mod and every mistake with file and line.

## What a name may be

- One line, not empty, without a blank at its ends, no longer than the table says. That is the longest name of its kind in the five languages of the game.
- Letters without an accent, German umlauts and ß, digits and ordinary signs. Not `$ # | [ ] { }`, which the German game shows as umlauts, not `%`, and not `@ ^ ~`, for which the game's letters have other signs (`mod check` refuses them; a mod that has one all the same works, with a stroke in its place). Dashes and quotation
  marks are drawn in their simple form, an ellipsis counts as three letters.
- Short names look best. One very long name makes a whole list small, a narrow panel cuts it off at its edge, and from about 24 letters on a name can run into the next column on the design
  screen and in the review of technologies.
  In the ship window, names shrink to fit beside damage signs and hit points. Anything still too wide is cut off at the column edge.

With one mistake in it nothing of the mod counts.

## What belongs together

- **A building or a part and its technology** have a name each, mostly the same one. Rename both, or the list of research says something else than the colony. The check names what
  you have left out.
- **Several of them:** without `weapons:3` several are called like one, `weapon:3`. The same goes for `hulls` and `hull`.

## Which language a player reads

First the language of his copy of the game, then the default language of the mod, then the name of the game. So put every name into the file of the default language, and into the
others what is different there. Of two mods that name the same thing the one that counts last wins: the lower one in the list, unless a mod needs the other or a hint in `after` puts it
behind (all rules, also for hints in a circle: [`package.md`](package.md), "Order"). A thing that only the upper one names keeps that name.

## Where a name stands

In all windows, and in the texts and help pages of the game that hold the old name as a whole word.
Names written in lower case in a sentence stay as they are when the name in the list has capital letters.

The plural on a race's help page also gets the new name. You can search for it in the encyclopedia.
On the race choice a long name gets narrower letters, then `...` if it still does not fit.
A sign that the letters of the buttons do not have is left out there.
Colony ships, outpost ships and transports have the new name of their technology wherever they are still to be built: on the build screen, in the colony and in the list of colonies.
A finished ship keeps the name the game gives it.

Four things stay:

- **Words that could mean two things.** When the game calls two things the same and only one of them has a new name, its texts keep the old one, for nobody can say which is meant.
  That happens with a building whose technology you have not renamed. The technologies 204 to 211 are called by plain words, which stay in every text; their own names stand in lists only.
- **What a player has typed or a game was begun with:** names of rulers, stars, ships, designs and own races. A ship that the game has called after its size keeps that name, and a
  game that was begun with another language of the original keeps the names of its races. When such a ship is scrapped, the summary of the turn has your name for its size, the
  message log the old one: its line says size and name in the same word.
- **Painted words.** The six ship sizes to choose from on the design screen are a picture.
- **The words of OpenMOO2 itself.** A question about saving, loading or deleting always says the truth.

In German help, news and log entries the grammar option changes only the surrounding text. Even a name of several words keeps its spelling and endings.

Example: [`examples/mods/busy-yards`](../../examples/mods/busy-yards/README.md) gives one building and its technology a name in English and German.
