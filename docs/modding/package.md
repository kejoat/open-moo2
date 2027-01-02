# The file of a mod

A zip archive with the ending `.ommod`, or a folder with the same content while you work on it. The game reads the file and never unpacks it.

```
busy-yards.ommod
├── mod.json                     the head (needed)
├── text/en.json, text/de.json   the words of the mod: title, summary (needed for the default language)
├── rules/yards.json             numbers and switches of the rules (rules.md); as many files as you like, any name
├── music/battle-1.wav           music in place of the game's, WAV, FLAC or OGG (sounds.md lists the names)
├── sounds/click.wav             sounds in place of the game's
├── names/en.json, names/de.json names for things of the game (names.md)
├── readme.txt, licence.txt      for people; the game does not read them
├── pictures/starbg/9.png        a picture in place of number 9 of STARBG.LBX (pictures.md); one of an animation is left out with a note
├── script/main.lua              a script, at most one ("Script" below)
└── script/window.lua            fills the page and the panels of the mod ("A page of your own", "Panels" below)
```

Anything else in the archive is a mistake, not passed over. In a folder other files are left alone, and `mod check`, `mod pack`
and DETAILS in the window name them. `license.txt` may be spelt so, too.

## mod.json

| Field | | |
|---|---|---|
| `format` | needed | `openmoo2-mod` |
| `$schema` | | accepted for editors; the game does not read it |
| `format_version` | needed | `1.0`. A file of a newer 1.x is read; what this version of the game does not know is left out with a note |
| `package.id` | needed | small letters, digits, `-`, at least one dot, at most 80 characters: `your-name.your-title`. Two files with one id are versions of one mod |
| `package.version` | needed | three numbers, `1.2.0` |
| `package.title`, `.summary` | title needed | **names of texts** in `text/`. A title has one line of at most 60 characters and is not empty, a summary at most 1000 characters. Signs that the letters of the game do not have (Cyrillic, for example) are a warning: the player sees a question mark, or a letter without its accent. The window shows about nine lines of a text and opens the whole of it on R or a click |
| `package.authors` | needed | list of 1 to 50 `{ "name", "role" }`, each at most 80 characters; `role` may be left out |
| `package.licence` | needed | under which licence others may use it, for example `CC0-1.0`; any licence you like |
| `package.languages`, `.default_language` | needed | 1 to 30, as `en`, `de`, `pt-BR`; texts missing in a language come from the default one |
| `package.needs_game` | | the oldest version of OpenMOO2 it works with |
| `package.needs_mods` | | list of `{ "id", "version", "sha256" }`: these must be switched on, at least in this version with the same first number; with `sha256` exactly this file |
| `package.based_on` | | at most 20 texts of at most 200 characters: whose work it builds on |
| `after` | | list of at most 50 ids (`needs_mods`, `not_with` and `replaces` too): a hint, these come before this one |
| `variables` | only with a script | list of at most 64 flags and counters in which the script remembers something ("Script" below) |
| `shown` | only with `script/window.lua` | list of at most 32 names of numbers that `act.show` passes on to the page ("A page of your own" below) |
| `panels` | only with `script/window.lua` | the screens it fills a panel beside: `"map"`, `"colony"`, `"colonies"` (the list), `"fleets"` ("Panels" below) |
| `orders` | only with `script/window.lua` | when it wants to give orders for the player: `"press"` behind a button, `"my_turn"` by itself at the start of his turn ("Orders for the player" below) |
| `not_with` | | list of `{ "id", "why" }`: does not go together with these; `why` is the name of a text of one line and at most 200 characters; a full stop at its end is not needed |
| `replaces` | | list of ids of older mods whose place this one takes ("A mod that takes the place of older ones" below). Needs OpenMOO2 0.176.0: write `"needs_game": "0.176.0"`, then an older game says why it refuses the file |

## Script

`script/main.lua` is a text in the language [Lua](https://www.lua.org/manual/5.5/). It acts between two turns: presents, small events, messages. Everything about the language, the limits of the text and "nothing is remembered" is as with campaigns:
[`scripts.md`](scripts.md) "How it works". What is different:

- **Moments:** `answered` when your question has been answered ("A question to the player" below), what has happened (next point), `turn_end` and then `turn_start`; for turn 1 only `turn_start`. Goals are not told.
- **What happens** in the turn or by an order before it. `who`, `star`, `attacker` and the others are numbers from 1; `planet` is the place at the star, 1 to 5 from the inside.

  | Name | Fields besides `turn` |
  |---|---|
  | `colony_founded`, `colony_lost` | `who`, `star`, `planet`, `outpost` (`true` for an outpost). A planet that changes hands is both |
  | `technology_known` | `who`, `technology` |
  | `battle_fought` | `star`, `attacker`, `defender`, `winner`. 0 is no empire (monsters, the invaders), and nobody for the winner: ask `if event.winner > 0` before you use it as `who` |

  They come in this order. What a script does itself is not told, neither to it nor to another mod. At most 16 of them come to your script in one turn; `event.left_out` in `turn_end` says how many did not.
- **Dice:** `game.random(1, 6)` is a whole number from 1 to 6. They are the dice of your mod alone. Who loads the game and ends the turn again gets the same throw.
- **Empires are numbers,** from 1 to `game.empires()`. `game.person(who)` says whether a person plays it.
- **Questions and orders:** the list in [`scripting.md`](../design/scripting.md) section 12. `API_VERSION` is 4 since the questions about single stars, colonies and ships ("Stars, colonies, ships" below); 3 was `act.ask`, `game.random` and what happens in a turn, 2 `act.show`. A game goes on with the version it was begun with; your script is in its save, so there it finds what it was written for.
- **What has to last** stands in `variables` of `mod.json`: `{ "id": "debt", "type": "counter", "min": 0, "max": 50, "start": 0 }` or `{ "id": "seen", "type": "flag" }`. With `"each_empire": true` there is one for each empire: `"debt_" .. who`.
- **Limits:** 500,000 instructions for one moment, 1,250,000 for a turn; 64 orders at one moment, 128 in a turn; one message to a person at one moment, two in a turn; one question in a turn. `mod.json`, the texts and the script together at most 512 KiB, because every save holds them.
- **A message is one line** of at most 600 letters, behind the title of your mod; line breaks become blanks. A longer one is cut in its middle, which ` ... ` shows. Write `{money}` and `{research}` for the units: the game puts in what the player's data call them (BC and RP, in the German data MC and FP).
- **A script that listens to what happens** has 750,000 instructions and 64 orders a turn for `turn_start`, `turn_end` and `answered`, and 500,000 and 64 for all that happens, 400,000 at most for one of them. So a turn full of battles takes no work and no orders from the end of the turn. Only the two messages of a turn are shared: what is told of a battle is missing at the end of the turn. What finds no room is left out; that is no mistake.
- **Research, people, planets:** `act.give_research` needs a field the empire works on. `act.add_people` lets as many settle as find room, a number below 0 takes people, but never the last one; an outpost has none. `act.set_special` knows `"none"`, `"gold"`, `"gems"` and
  `"artifacts"`, and the game refuses it where natives, a find or a monster are. When two planets of one star have different ones, both count, but the list of planets shows only the last one that was set. All of them say `false` when nothing can happen.
- **Technologies:** not 0 and not the four that change the government; such an order says `false`. So does `act.change_relation` with the same empire twice. A question about two empires needs two different ones.
- **`act.tell(who, text)` shows a text of `text/` to the person who plays the empire.** Your script sees the whole game, that person does not. Do not tell anybody what he cannot know, for example where a strange fleet stands or how much another empire owns. No check can
  find that for you. Tell each person only of his own empire.
- **When it counts:** from the next new game on, in a game with one person. The game holds the script itself and goes on without your file. At most 8 mods with a script count in one game, one after the other in the order of the list.
- **The player is asked** before he switches on a mod with a script, and again when the script, a text or `mod.json` is another one. `--mod FOLDER` counts as a yes: try your mod with it.
- **The first mistake ends the script** for this game; the player reads one sentence, the log names the line. `openmoo2-tool mod check` tries the script in a hundred turns with made-up answers, and warns when start, end and answer of one turn may need more together than the game allows.

```lua
on("turn_end", function(event)
  for who = 1, game.empires() do
    local debt = "debt_" .. who
    if game.treasury(who) < 0 then
      act.add(debt, 1)
      if game.counter(debt) == 4 then   -- the fifth turn: an order counts only after the function
        act.give_money(who, 200)
        act.tell(who, "loan")           -- to a computer empire it says no, and nothing happens
      end
    end
  end
end)
```

```lua
on("colony_founded", function(event)
  if not event.outpost and game.person(event.who) then
    act.give_money(event.who, 10 * game.random(3, 8))
    act.tell(event.who, "settlers")       -- "The guild of the settlers sends a present."
  end
end)
```

### Stars, colonies, ships

Your script can look at every single star, planet, colony, fleet, ship, design and leader, at spies and at people on their way. Here each colony of ten units of people or more, with three ships of its empire in orbit, holds a parade that brings 5 BC:

```lua
on("turn_end", function(event)
  local parade = {}                                            -- BC for each empire
  for star = 1, game.stars() do
    for planet = 1, 5 do
      local people = game.colony(star, planet, "population")   -- nil = no colony there
      if people and people >= 10 then
        local owner = game.planet(star, planet, "owner")
        if game.ships_at(owner, star) >= 3 then
          parade[owner] = (parade[owner] or 0) + 5
        end
      end
    end
  end
  for who = 1, game.empires() do
    if parade[who] then act.give_money(who, parade[who]) end   -- one order for each empire, not for each colony
  end
end)
```

- **Stars have numbers** from 1 to `game.stars()`, planets their place at the star from 1 to 5: the same numbers as in `colony_founded`, `battle_fought`, `act.add_people` and `act.set_special`. A star keeps its number for the whole game.
- **Lists:** `game.ships(who)` says how many there are, `game.ship(who, number, "star")` asks about one of them, from 1 on. So do `fleets` and `fleet`, `leaders` and `leader`, `travellers` and `traveller` (people on their way). The order is always the same for the same game: fleets and ships in orbit
  by star, then those on their way. A place in such a list is no name: in the next turn another ship can stand there. Ships that are being built or refitted are not in it, so fewer ships than last turn need not be a loss.
- **`nil` is "there is none":** no planet at this place, no colony (an outpost is none, ask `game.planet(star, planet, "outpost")`), nothing behind the end of a list. Look for it before you calculate: `(game.colony(star, planet, "food") or 0)`. Only an empire the game does not have is a mistake.
- **Numbers that stand for something:** `climate` 0 to 9 from hostile to a paradise, `minerals` 0 to 4 from poor to rich, `size` of a planet 0 to 4 from tiny to huge, `gravity` 0 to 2 from low to heavy; `colour` of a star 0 to 5 (blue, white, yellow, orange, red, brown), and 6 is a black hole, its `size` 0 to 2 from large to small; `size` of a ship 0 to 5; `level` of a leader 0 to 5; `morale` in percent. 30 steps of `x` or `y` are one parsec. Items of a building list:
  "Orders for the player" below.
- **Designs:** `game.design(who, 1, "size")` asks about one of them, `game.ship(who, number, "design")` which one a ship is, 0 when it is none of today's. An empire has five. With Tactical Combat off they are one for each size of a ship but the largest, and every warship has the newest equipment of its empire.
- **Ships of nobody:** `who` 0 in `fleets`, `fleet`, `ships`, `ship` and `ships_at` are the monsters, the guardian and the invaders.
- **No names:** a name is in the language of the player's data, so `main.lua` does not get it. In `window.lua` the same words mean the same; only `colonies` and `armed` of a star differ: a window counts the player's own, outposts included, `main.lua` those of everybody, without outposts. And a window knows only what the player knows, and numbers stars, fleets and leaders in lists of his own.
- **Work:** a question about one thing costs 40 instructions; those that count (`game.ships(who)`) and those about a whole empire cost 200. Your script runs in the largest galaxy, too: 254 stars, over a thousand colonies, 2,000 ships. One walk through all stars, all planets or all ships fits into one moment, several do not. `mod check` tries
  your script with a galaxy of that size.
- **They need OpenMOO2 0.174.0.** An older one does not know these questions, and the script would end there with a mistake. Write `"needs_game": "0.174.0"` into `mod.json`; then it says why it cannot use the mod.

## A question to the player

```lua
on("turn_start", function(event)
  if event.turn == 10 then
    act.ask(1, "loan.ask", { "loan.take", "loan.leave", closed = "loan.leave" })
  end
end)

on("answered", function(event)
  if event.question == "loan.ask" and event.answer == "loan.take" then
    act.give_money(event.who, 200)
  end
end)
```

- **The box** comes behind the messages of the turn, with the title of your mod. The question and its one to four answers are texts of `text/`: the question at most 300 letters, an answer 60, each one line; what is longer is cut.
- **`closed` is the answer that counts when he gives none:** he closes the box, his turn runs out, his empire is beaten. Name the one that binds him least. The game itself tells him in the box which one it is, also when there is only one.
- **`answered` comes at the end of the turn,** before `turn_end`, once for every question. `event.question` and `event.answer` are the names you wrote. Nothing is remembered from the moment you asked: what you need later goes into `variables`.
- **One question of a mod in a turn.** In `answered` you may ask the next one; he sees it in the next turn. `act.ask` says `false` for an empire that no person plays.
- **Write so that he can decide:** what it costs, what he gets. What is promised in an answer has to happen in `answered`.

## A page of your own

`script/window.lua`, beside `script/main.lua`, fills a page that the player opens with X on the map or with MODS in the game menu. It says what stands there from top to bottom; the game writes and draws it. So you need no places, colours or sizes, and the page
fits every screen and both languages.

```lua
on("page", function(event)
  page.heading("debt.head")                     -- texts are names in text/, as everywhere
  page.text("debt.text")                        -- "You still owe {1} {money}."
  page.number(game.shown("debt"))               -- fills {1}
  page.bar("debt.bar", game.shown("debt"), 200) -- full at 200

  page.table()
  page.column("turn") page.column("income")
  for turn = math.max(1, event.turn - 9), event.turn do
    page.row()
    page.number(turn) page.number(game.own_at("income", turn))
  end
end)
```

- **It knows what the player knows, and nothing else:** his empire now and turn by turn, his colonies, the empires he has met. All questions and parts stand in [`scripting.md`](../design/scripting.md) section 13. It changes nothing and remembers nothing.
- **`nil` means "he does not know",** and the page shows a dash. A turn the game has no record of, an empire he has not met: do not calculate with the answer before you have looked at it, `(game.own_at("income", turn) or 0)`.
- **What only your script knows** goes over by name: `"shown": ["debt"]` in `mod.json`, `act.show(who, "debt", 120)` in `main.lua`, `game.shown("debt")` in `window.lua`. The number stays until you show another one. It is meant for this person's eyes, as with `act.tell`.
- **Names of the game** are placed, not read: `page.colony_name(i)`, `page.empire_name(i)`, 0 is the player's own people. Lists go from 1 to `game.own("colonies")` and `game.met_empires()`.
- **Units:** `{money}` and `{research}` in any text of the page, as in messages.
- **Bars** that follow each other begin below each other. With a number below 0 among them they get a common zero line, and it goes to the left.
- **Limits:** 500,000 instructions for one page, 200 parts, 8 columns, 500 rows of all tables together, 9 places `{1}` to `{9}` in a text. A text has one line of at most 1,000 letters, a cell 60, the whole page 20,000; line breaks become blanks.
  What is longer is cut in its middle, which ` ... ` shows; `mod check` names each text of yours that is too long for a place where its trial has seen it, also for a message, a question and an answer.
- **The first mistake puts the page out** until the game is loaded again; `main.lua` runs on. `openmoo2-tool mod check` fills the page with a new empire and with a large one.

## Panels

A panel stands beside a screen of the game, as long as the player has switched it on. `mod.json` says where: `"panels": ["map", "colony"]`. `script/window.lua` fills it with the same parts as the page.

```lua
on("panel", function(event)
  if event.screen == "map" then
    page.bar("debt.bar", game.shown("debt"), 200)
  elseif event.colony then                       -- one of his own colonies is on the screen
    page.text("here") page.colony_name(event.colony)
    page.bar("people", game.colony(event.colony, "population"), game.colony(event.colony, "most_population"))
  end
end)
```

- **Small and quiet:** 190 pixels wide, about 30 letters, in every window. At most 12 lines; of more the last one is `...`. So bars and a table of three columns, no long sentences.
- **`event.colony` is nil** beside the colony of another empire, which a player can open, too: ask before you use it. `mod check` tries that.
- **The player decides:** each panel is off until he switches it on in the list "Mods in this game" (X on the map). The game chooses the place.
- **Limits:** 150,000 instructions for one panel. It is filled again when the game has changed and while it is seen. A mistake puts out the page and the panels of the mod; `mod check` tries every panel that `mod.json` names.

## Orders for the player

A button can give orders for the player, and with his leave your mod can do so by itself at the start of his turn. `mod.json` says which of the two you want: `"orders": ["press", "my_turn"]`.

```lua
on("page", function()                            -- or on("panel", ...)
  page.button("idle.build", "goods", 0)          -- its text, a name of yours, a number of yours
end)
on("press", function(event)                      -- event.button, event.number
  if event.button == "goods" then
    for i = 1, game.own("colonies") do
      if not game.item(i, 1) then act.build(i, 202) end   -- trade goods where nothing is built
    end
  end
end)
on("my_turn", function(event)
  if game.own("income") < 0 then act.tax(50) end
end)
```

- **The player decides:** both are off until he switches them on in the list "Mods in this game", for exactly this version of your mod. Until then a button is dim. He reads how many orders there were, can look at each, take all of a press back in one step, and stop your mod.
- **What there is to order:** `act.tax`, `act.research`, `act.build`, `act.unbuild`, `act.buy`, `act.people`, `act.send`, `act.post`, and behind a question of the game `act.declare_war`, `act.scrap`, `act.sell`, `act.dismiss`. One of the last four needs a press
  of its own with nothing beside it. All of them and the questions about what they can name stand in [`scripting.md`](../design/scripting.md) section 13.
- **Things are places in lists:** colony 2, fleet 1, star 14 of what he knows, as in the questions. A place means the same thing in all of one press, also after your order has changed a list. In the next press it can be another one.
- **Items of a building list** have numbers: 1 to 48 the buildings, as in `main.lua`; 202 trade goods, 203 housing, 204 to 206 an android as farmer, worker or scientist, 207 a spy, 210 no item but "build the one before it again", 211 a transport, 212 a colony ship, 215 freighters, 216 the largest warship, 217 an outpost ship, 250 to 254 his own designs. 300 = a ship that is
  being built already. `game.can_build(i, number)` says whether a colony can build it now, `page.item_name(number)` writes its name.
- **`true` means "named", not "done".** `false` and a second value with the reason come when it cannot be given by what he knows. What the game itself refuses later you never hear; the player reads it. What changes nothing is left out.
- **By itself it is more careful:** what he has ordered himself in this turn or the one before stays as it is; what leads to debts or famine is taken back at once, such as a tax rate below what the upkeep needs, a building whose upkeep nobody can pay, or too few farmers, and after eight of those the rest is not tried in this turn; one armed ship stays at a colony. Your mod acts once in a turn, when he sees the map.
- **Limits:** 64 orders and 500,000 instructions for one press or one start of a turn, 40 buttons on a page. `act.people` can be several orders of the game where several peoples live; what is beyond 64 is not given. `act` works only in these two moments, `page` only in the others. A mistake gives none of the orders and puts out the windows of the mod.

## Names

`names/en.json` gives buildings, technologies, parts of ships and races a name of your own: `{ "building:7": "Yard of Ours" }`. Kinds, numbers, lengths and what belongs together:
[`names.md`](names.md).

## Order

1. A mod counts when it is switched on, without a mistake, and everything it needs counts, too.
2. Of two mods that do not go together the one that says so (`not_with`) is left out. When both say so, the upper one in the list stays. A mod is never
   left out because of one that does not count itself: with A not with B and B not with C, only B is left out. In a circle of such mods the upper one stays.
3. What others need comes first, then the hints in `after` (in a circle of hints the player's order decides who begins), then the player's order in the window. So a mod that needs another one counts after it, also
   when the player has put it above.
4. The numbers are laid over the game's one after the other. The **last one wins**, number by number; the window says who wants the same number. The same goes for switches of the rules, setting by setting, for sounds and pictures, file by file, and for names, thing by thing.
5. Mods that need each other in a circle are left out. Of two versions of one mod the upper one in the list counts.

### A mod that takes the place of older ones

You gave your mod another id, or put two mods together: then name the old ids, and a player who has both does not get both.

```json
"replaces": ["your-name.old-yards", "your-name.old-mines"]
```

- With the new and an old one switched on, only the new one counts: none of the old one's numbers, switches, names, sounds, pictures or script. The window says why at the old one, and before every new game a box names both
  until the player switches the old one off. Nothing is switched off or deleted by itself; a running game keeps what it began with.
- The old one goes only while the new one counts. When the new one cannot (a mod it needs is missing, it does not go together with another one), the old one counts again.
- A mod that needs the old one is content with yours, whatever version yours has; only a need with `sha256` asks for exactly that file. `after` and `not_with` of other mods that name the old one hold for yours, too.
- A replaces B and B replaces C, all switched on: only A counts. So name everything you take the place of that may still be in a player's folder without the mod between.
- Not allowed: your own id, one id twice, more than 50, an id that stands in your `needs_mods`. Mods that replace each other, two or a longer circle, are all left out.

## Limits

| | |
|---|---|
| the file; everything in it together | 64 MiB; 256 MiB |
| files in it; a file of words, numbers or names; a sound or a picture; music | 500; 1 MiB; 4 MiB; 32 MiB |
| mods in the folder `mods` | 200 |
| growth when unpacked | at most 100 times (files above 64 KiB) |
| names of files | small letters, digits, `_`, `-`, one ending, at most 100 characters with the folders; only the folders above |
| texts | no signs that cannot be seen or turn the direction of the text; 5000 in one language, 4000 characters each |
| signs | the letters of the game draw `@`, `^` and `~` as other ones: the game puts a stroke in their place. With German game data `$ # \| [ ] { }` show as umlauts, but for the places in braces that the game fills. `mod check` names each text with such a sign |
| one number, one switch | in one file only: the same one in two files of `rules/` is a mistake |

## Check number

The window (DETAILS) and `openmoo2-tool mod check` show the SHA-256 of the file. Two people with the same number have the same mod. A folder has none.
A file that has changed since it was switched on does not count until the player switches it on again; it keeps its place in the list, and every new game says so. A folder may
change at any time and stays switched on. With a mistake in it a switched-on mod does not count, and every new game says which mistake until it is repaired or the mod is
switched off. Two folders with one `id` cannot be told apart, and the window says so.

## Messages

Each names the file and the line. The most common:

| Message | What to do |
|---|---|
| `mod.json: the file is missing; it must lie at the top and not in a folder` | pack the content of the folder, not the folder |
| `mod.json: the file is missing; here lies "mod.json.txt"` | Windows hides the real ending: let it be shown and take `.txt` away |
| `this file does not belong into the package` | wrong folder or ending, a capital letter or a space in the name |
| `./mod.json: this file does not belong into the package`, `./: this folder does not belong` | the zip program wrote `./` in front of the names: use `mod pack` |
| `note: ... is left out` | the same in a folder, where it is no mistake; also a link, which is not followed |
| `the file is saved as "Unicode" (UTF-16)`, `is not saved as UTF-8` | save the file as UTF-8, with or without BOM |
| `a comma is missing at the end of this line` | the line named is the one where it is missing. Other slips of the writing (a bracket, a quotation mark) have a sentence that says what to do |
| `the game has no sound of this name`, `no music of this name` | a note: `openmoo2-tool mod sounds` lists the names |
| `the file has another form (24 bit, ...)` | save it as WAV or FLAC with 16 bit or as OGG, mono or stereo, at most 48,000 Hz: [`sounds.md`](sounds.md) |
| `the content is no WAV, FLAC or OGG file` | another kind of sound, whatever its ending says: save it as one of these with a sound program |
| `an OGG file with something else in it than Vorbis` | the ending `.ogg` can hold several kinds, Opus for example: save it as OGG Vorbis |
| `there is more than one piece in the file` | an OGG file with several streams: save each one as a file of its own |
| `... is for the same sound: keep one of them` | `click.wav` and `click.flac`: take one away |
| `the picture has ... dots, the one it replaces has ...` | a picture is as large as the one it replaces, to the dot: [`pictures.md`](pictures.md) |
| `dot 12,5 has the colour #..., which is none of this picture's palette` | `openmoo2-tool mod picture ... --colours` writes the colours it may have |
| `dot 12,5 is half clear` | a dot is fully clear or fully solid: switch off soft edges in the painting program |
| `it must be a PNG with 8 bits for each colour, not interlaced` | save it so; the message says what was found |
| `there is no rule "..."` | `openmoo2-tool mod rules` lists all names |
| `"..." is no place of this table` | the message names the first and the last place |
| `"..." must be a whole number from 0 to 30000` | no fraction, no quotation marks |
| `there is no switch "..."`, `the switch "..." is not offered for a new game` | `openmoo2-tool mod switches` lists all that a mod can set |
| `"..." must be true or false` | no quotation marks, no 0 or 1 |
| `"..." and "..." exclude each other: only one of them can be true` | two steps of one setting: [`rules.md`](rules.md#switches) |
| `"..." and "..." mean the same number` | a note, not a mistake: [`rules.md`](rules.md) "Pairs" |
| `"..." must be a kind and a number like building:7`, `there is no "building:49"` | [`names.md`](names.md) has the kinds and their numbers |
| `"..." has signs that the letters of the game do not have in every language` | the message names them: write the name without them |
| `"..." must not have the sign %` | texts of the game would take it for a place to be filled |
| `these keep the name of the game although the thing in brackets has an own one` | a note: a building or a part and its technology have a name each; rename both |
| `these numbers do not go together: '...'` | each is allowed, but not all of them at once, for example weights whose sum is 0. The names between the signs `'` are written as in your file, `N` = every row. A mod that needs others gets only a note, because the tool does not see them |
