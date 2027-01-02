# Mods: what they change, how they are made, found and switched on (issues #158, #160)

Status 2026-12-30: **built are the steps 0, 1 (for mods), 2, 4 and a part of 3 and 5** (section 13): a mod that changes numbers of the rules, from the file to the save, with its window. Music and sounds (#1883, [`own-sounds.md`](own-sounds.md)) are built, too,
names (#2490, #2503) and switches of the rules (#2942). The first piece of scripts is built, too (#2801, section 9), and still pictures (#2945, section 5). Animations, values of races and leaders are a plan. What is missing beside the community patch 1.50/1.51 and other projects, and the pieces for it, stand in section 16 (#2938). The owner released the work on 2026-12-24 and 2026-12-26; the three questions of this plan are answered (Q65 to Q67, section 15). Basis: ADR [0009](../decisions/0009-mods-and-scripting.md), the answers B1 to B6 in
[`open-decisions.md`](open-decisions.md), and the mod system of OpenA4, which works and may be copied. This page does not repeat those documents. The file itself, its number, its folder and the link are planned once for campaigns **and** mods in
[`campaign-next.md`](campaign-next.md) section 6 (issues #287, #464, #465). For authors: [`../modding`](../modding/README.md).

Decided and not touched here: S17 (scripts see only what the player may see), S18 (low priority; installable with the common mod managers), S51 (network
game: the same version, rules and mods), S57 (a campaign's author sets the rules), S58, S61, S63 (files and links, no list, no upload server, no files of others
checked by the project), S75 and S79 (the button Mods), A5 (rules before a game; S130: the harmless ones also later), B5 (nothing of the 1.50 patch), values only and no new kinds of things (B1).

In short:

- A mod is **one file with numbers, switches of the rules, names, sounds or pictures**, and it may bring a script that runs in a closed room (section 9). Never a program.
- What changes the **rules** is fixed when a game begins and **stands in its save**. The game goes on even when the mod is gone.
- What changes only **looks and sounds** can be switched at any time and is never in a save.
- **Classic never opens the folder.** Without a mod no draw, no byte of a save and no pixel changes.
- The program checks whether a mod is **safe**, not whose pictures and sounds are in it (decided, Q66). The project hosts no mods of others; what it makes itself holds nothing of the game.
- The first steps are small: a save that says which rules it needs, then a mod that changes numbers.

## 1. What is there

**Built with #158** (2026-12-26), from below to above:

| Where | What |
|---|---|
| `formats/zip` | limits before memory is taken, `check_layout()` (the parts of an archive must say the same), a writer for stored archives |
| `src/package` (new layer, knows no rules) | `Archive`: one file or folder, read and never unpacked; the allowed names (`Format`, `Place`); `Head`, `Words`, `Fields`, `Problem` with sentences in both languages |
| `core/rule_changes` | changed numbers as lines, the form of the save |
| `sim/rule_limits` | the lowest and highest value of each table, noted while the readers read them, so the list of the tool is never another one; `KeptNumbers`: a game that runs or is saved already keeps opening when a limit is narrowed, the number is limited where it is used (#1983). The player's own rule tables (`--rules`) are read the same way: the program opens, a box names file, line, value and what is allowed, and sums stop in 16 bits as with mods (#2078). Only limits narrowed since #1983 are limited; a number outside the table's first range still stops the start |
| `src/mods` | `read_mod` (mod.json, words, numbers, pairs, switches), `load_order`, `apply_mods`, `switches_of` |
| `sim/mod_switches` | which switches of the rules a mod may set, and their layer over the player's own choice (#2942, section 5) |
| `app/rules_of_game` | the tables per game instead of per program |
| `save` | section `RULE`, lines `mod` and `rule` of the sidecar |
| `app/mod_choice`, `ui/mods_screen` | the folder, the choice, the window |
| `formats/own_name`, `app/own_names`, `ui::Assets::shown_tech_names` | the things a mod may name with their places in the player's data; the names of the switched-on mods over those of the data (section 5, "Names") |
| `openmoo2-tool mod` | `check`, `pack`, `rules`, `switches`, `sounds`, `picture` |

The campaigns still have their own reader of the head and read folders only; they move to `src/package` with their file `.omcampaign` (#287).

**Before that** (as this plan found it):

| Part | State |
|---|---|
| Rule tables: 395 names, more than 10,000 numbers, each read with a lowest and a highest value | built (`data/rules`, `sim/*_rules`) |
| Overlays (a set that replaces tables of the base set) | the functions are built and tested; nothing in the program or its options uses one |
| A save has keys for overlays, mods (`mod <id> <version> <sha256>`) and the number of the rules (`rules-hash`) | written and read; what the program does with them: 2.1 |
| Strict JSON reader; zip reader for stored and deflated entries, tested with random data | built (`core/json`, `formats/zip`) |
| The head `package` (id, version, title, authors, languages ...) with its checks | built, but inside the reader of the campaigns (`src/campaign/src/reader.cpp`) |
| One place through which all screens get pictures and the common texts (`ui::Assets`), one for sounds and music (`app/game_sound`) | built; some places read past it: five read messages, one the ships of a battle |
| PNG reader | built, gives colours; `formats/own_picture` finds their numbers (#2945) |
| List of campaigns in the look of the game | built; the pattern for the window Mods |
| Order, dependencies, versions, patches of numbers, checks of a mod | built **in OpenA4** (`src/mods`, about 5400 lines with a security review), to be adapted |

## 2. Found while reading: what stood between the documents and the code

Points 1 to 3 are solved (#936, #158); 4 in part (step 3); 5 to 8 still hold.

1. **A save insists on its rules** (built, #936): an overlay, a mod or another rule set is refused; other tables of the player
   and unknown switches are said ([`remake-save.md`](remake-save.md) "Other rules").
2. **The rules are read once, at the start of the program**, for all games. A mod needs rules **per game** (step 2). All uses go through `play_rules(session)`
   and `new_game_rules(session)` ([`rule-options.md`](rule-options.md) "One way to the rules"), so this is one place, not a hundred.
3. **An overlay replaces a whole table.** Two mods that change two different weapons would shut each other out. So a mod changes **single numbers** (section 5).
4. **The limits of the numbers protect the memory, not the time** (#937). The galaxy generator draws again until something fits. It has a general limit of 50 million draws, so
   `galaxy.lane_join_parsecs` = 1 (stars out of each other's reach) ends with an error, but only after the program has stood still for a long time and without naming the table. Two loops had **no end at all**, because
   nothing is drawn when nothing is left to draw: all weights of the specials 0 with a guarded star, and only black holes together with the option that forbids them. The shipped tables never get there; a stranger's file can.
   #937 gives the loops of the generator limits that name the table; the loops of the turn are step 3.
5. **Some pictures are rules.** The cells of the nebula pictures decide where ships are slow; nebulae and the widths of the map's letters shape the galaxy of a
   seed. So the rules always read **the player's own data**, and a mod's picture reaches only the screen.
6. **Some rules are not in our tables** but in the player's data: the traits of the premade races and the records of the leaders. A change of numbers cannot
   reach them; they need a step of their own (step 8).
7. **The program's own words stand in the code**, in English and German, at some two hundred places. The answer C5 assumed one file per language. A mod with a third
   language is therefore not possible before that is done (after 1.0, as decided).
8. **Some facts stand in two tables:** the highest damage of all 46 weapons (for the battle and for the design screen), the speed of the drives. Who changes one of
   them makes the screen say something else than the battle does (section 5, "pairs").

## 3. What a mod can change

| Kind | Examples | Takes effect | Step |
|---|---|---|---|
| **Numbers of the rules** | cost and space of parts, damage, buildings, research, growth, chances of events, galaxy, council, computer players | next new game; fixed for that game | 2 |
| **Switches of the rules** | what the Rules window offers before a new game: no wormholes, shape of the galaxy, picks for an own race | next new game, unless the player sets them otherwise | 16.4, piece 1 |
| **Names** of technologies, buildings, parts, races | own names in one or more languages | at once | 5 |
| **Sounds and music** | WAV, FLAC or OGG in place of a sound or a track of the game | at once | 5 |
| **Pictures** | own PNG in the size and colours of the picture it replaces | at once | 6 |
| **Values of races and leaders** | traits of a premade race, skills and price of a leader | next new game | 8 |
| **Scripts** | a small event, a present, a message, a question, pages and panels, orders for the player | next new game; fixed for that game | 12 |

A campaign is no part of a mod; it is a file of its own that may **name** the mods it needs (section 9).

**Not in 1.0:** new races, technologies, buildings or hulls beside those of the original (B1); the program's own words, other languages (C5); larger pictures than the
original's (S13); films; keys and settings; programs of any kind (never).

## 4. What the player sees

**The window.** The button Mods in the main menu and in the game menu becomes active with step 4, also when no mod is there: then the window says in two lines where
the folder is and what to do.

**Decided (Q65): one list, no groups**, because a mod often changes rules and looks together. In front of each mod stands a switch; small signs on the line say what is in it: **rules, pictures, sounds**. Below the list
stands what the chosen mod does; for a mixed one also what counts at once and what from the next new game on. The order is that of the list, UP and DOWN move a mod. Names have a fourth sign.

| The player | What happens |
|---|---|
| copies a file into the folder `mods` | read, checked and shown when the window opens; **off** until he switches it on. Dropping a file on the window is not built yet |
| switches on a mod that changes the game | counts from the next new game; the running game says "this game goes on with its own rules" |
| switches on a mod of looks | the screens are built anew when the window closes, also in a running game |
| switches on a mod that does both | its numbers wait for the next new game, its names, sounds and pictures count at once; the text below the list says so |
| moves a mod up or down | the lower one wins, unless what another needs or an `after` puts them the other way; a line says which mods want the same number or picture and which decides |
| looks at the details | what it really changes, counted by the program ("12 numbers in 3 tables"), version, licence, at most three authors and three notes of the reader (the rest is counted), the whole check number. A COPY button is not built: it waits for a clipboard in the program |
| starts a new game | the window with the rules shows "Mods: Busy Yards 1.0.0"; a box names those that are switched on and do not count, with the reason. A line that a mod has set has the remark "Mod", and a click on it makes it the player's choice (section 5, "Switches") |
| loads a game | the list of saves marks a game with numbers of mods with "Mods" behind its date |
| deletes the file of a mod | nothing breaks (section 7). If it was switched on, the next new game says once that it is gone, and it is forgotten |
| has a file that cannot be read now (virus scanner, backup, cloud folder), or a damaged one | the mod keeps its place and its switch; every new game and the window say that it was not found and which file may be it (#1728) |
| cannot get into the game any more because of a mod | cannot happen with numbers: the folder is opened only for the window and for a new game with a switched-on mod. `--no-mods` starts without any. The question after a crash comes with the mods of looks, which are read at the start |

**A mod that does not work** stays in the list, dimmed, with one sentence that says why: needs a newer game, needs another mod, a mistake in file and line. It never stops the game, and no message covers the screen because of it.

**Classic** has no button Mods, never opens the folder and refuses the options `--mod` and `--mods-dir`.

**Keys:** D in the main menu, M in the game menu; in the window arrows choose, Enter or Space switches, Shift with an arrow (or `-` and `+`) moves, D shows the details, R opens the whole text where it is cut, Escape goes back.

## 5. The file of a mod

Archive, limits, names, check number, folder, link: `campaign-next.md` section 6, the same for both, with the ending `.ommod` and the main file `mod.json`. A folder with
the same content works for authors.

```
busy-yards.ommod
├── mod.json
├── text/en.json, text/de.json        words of the mod itself (title, description)
├── rules/yards.json                  numbers, switches of the rules
├── names/en.json, names/de.json      names of things of the game
├── sounds/click.wav, music/map-1.wav by our own names, ../modding/sounds.md lists them
└── pictures/buffer0/161.png          by archive and number, 161-2.png for the third picture of an animation
```

```json
{
  "format": "openmoo2-mod",
  "format_version": "1.0",
  "package": {
    "id": "example.busy-yards", "version": "1.0.0", "title": "title", "summary": "summary",
    "authors": [{ "name": "OpenMOO2 project", "role": "author" }], "licence": "AGPL-3.0-only",
    "languages": ["en", "de"], "default_language": "en",
    "needs_game": "1.0.0", "needs_mods": []
  },
  "after": ["example.other-mod"],
  "not_with": [{ "id": "example.old-yards", "why": "not_with.old" }],
  "replaces": ["example.older-yards"]
}
```

`after` is a hint for the order, `not_with` names mods that cannot run beside it, with a reason as a text key, `replaces` older mods whose place it takes (#2957, section 6); all may be left out. **What a mod changes is not written in `mod.json`**: the program
finds it in the fixed folders and says it, so a file cannot claim to be harmless.

**Numbers.** One flat list, name of the table and the place in it, as the comment above each table counts them (from 0; row, then column; one-row tables need
only the column, single values nothing):

```json
{ "set": { "economy.building_cost.7": 45, "design.hull.2.0": 300, "council.interval": 20 } }
```

- Unknown name, a place outside the table, no whole number, outside the limits: the mod is refused with file, line, name, value and what is allowed. Nothing is half used.
- **Order:** base set, then each mod in its order, number by number; the last one wins. Two different values for one number are named in the list.
- **Pairs:** a list of columns that belong together (2.8, `kTwins` in `src/mods/src/mod.cpp`). The reader warns when only one of them is changed. `newgame.pick_remap` and
  `race.stat_amount` are a pair with a factor (`stat_pick`); `endgame.pick_codes` is filled from the first one (#1987).
- All numbers together go through the readers of the tables once more: weights may each be 0, but not all of them. Their sentences name every number as a mod
  writes it (`'combat.weapons.2.3'`), so that `mods::clash_of` finds the mod, the file and the line (#1658).
- `openmoo2-tool mod rules` lists every name with its shape, its limits and today's values, taken from the readers themselves, so the list is never out of date.

**Switches** (built, #2942): `"switches"` beside `"set"` in a file of `rules/`, or alone. `true` = on, `false` = off.

```json
{ "switches": { "opt.galaxy.no_wormholes": true } }
```

- **Names** are those of the Rules window of the Remake for a new game (`openmoo2-tool mod switches`). An unknown one, one that is not offered there, a value other than true or false, one that stands twice, and two that exclude each other
  and are both true: the mod is refused with file and line.
- **They count by lines of the window:** a switch, or all steps of one setting (shape of the galaxy, picks for an own race). The step that is true decides the setting; only false ones mean the original's way.
- **A layer, not a change of the player's choice** (`sim::ModSwitches`). The window begins with his own choice and lays the mods' switches over it. The remark "Mod" stands behind such a line ("Mod: 21:9" with a value), the name of the mod at the left
  when the line is pointed at, also in the help box and in the Galaxy window.
- **The player has the last word.** A click changes the line, then the remark is "your choice". A preset or a place of his own is the ground below: picking one lays the mods' switches over it again, also over what he had changed against a mod.
- **What is remembered:** `last_rules_remake` and his own sets hold his choice without the mods' switches, so a mod that is switched off leaves nothing behind. Where he decided against a mod stands in `rules_against_mods`, at most 200 entries; it counts
  for later new games as long as the same mod decides that line. "Rules of the next game" in the settings shows only his own choice.
- **Campaigns:** the author sets the rules, the switches of mods do not count there. **Classic** reads nothing of it.

**Names** use the words that campaigns use as placeholders: `{ "technology:40": "...", "building:7": "..." }`. Order of search: the player's language, the mod's default language, the
player's data. A name is at most as long as the longest of its table; letters the game's fonts do not have are a mistake that names the letter. **The program's own words cannot be
changed**: questions about saving, deleting, loading and links always say the truth.

How it is built (#2490, #2503):

- **Kinds:** those of `openmoo2-tool campaign numbers` that stand in the list of names (technology, building, special, armour, shield, weapon, computer, drive, hull) and race. `weapons` and `hulls` are the
  words for several, which the data hold beside the single ones; without them several are called like one, and the word always comes from the same list as the name of one. One table (`formats/own_name.cpp`) has kind,
  numbers, place and the greatest length, taken over the five languages of the data. Left out for now, since this page only speaks of technologies, buildings, parts and races: fields of research, fuel cells, ground troops, orbital
  bases, weapon modifications.
- **The player's language** is that of his data, for the names stand among those of the data. The window counts only names that this player can see.
- **Letters:** what one language of the data shows as another letter (`$ # | [ ] { }`) is a mistake, too, for a file does not know with which data it is read. So is `%`: a name comes into texts that are filled later.
- **Two lists, never mixed:** `tech_names()` is the list of the data, for everything a turn, a save or a recording gets; a window asks `shown_tech_names()`. The tables and messages of the data are the same: `e_strings()`,
  `h_strings()`, `r_strings()`, `language_message()` and the help pages have the own names in them, `data_e_strings()` and the others do not. Without a mod both are the very same list, so no pixel can change. Classic's data take no names at all.
- **Finished texts** (`core/own_words`, `ui::Assets::own_text`): the names of the data as whole words, the longest first, become the own ones. A name that the data give to several things is only replaced when all of them are
  called the same now, for a text does not say which it means. Names the players typed stay; a line of the message log keeps those in it that a mod could change ([`message-log.md`](message-log.md)). **Once for each text:** a mod may let two things swap their names. So a text that may wait in a save (message log, news, boxes behind a turn,
  messages of a campaign) keeps the names of the data and goes through `shown_text()` or `with_own_names()` when it is shown.
- **Templates with places for names** (talks, council) are read through filters that leave out signs from 0x80 up. Own names are put in behind the filter, and none of these texts holds a name itself (counted in all five languages), so no umlaut of
  an own name gets lost.
- **Races** keep their data names in records. `shown_race()` gives the mod's name by race number unless a player typed the name.
  The headings of help records 630 to 642 supply local plural forms for whole-word matches. English, French and Spanish texts also match a final `s` on a singular name.
  The encyclopedia indexes the resulting titles.
  A long name on the race choice uses narrower letters, then three dots if necessary; a sign our lettering does not draw is left out (#2771). The six painted ship sizes on the design screen stay.
- **Colony ships, outpost ships and transports** that are still to be built have the mod's name of their technology in every window (`Assets::queued_ship_names()`, #2769): build screen, colony, list of colonies. After OK the queue holds a ship record; its kind
  (byte +0x11) says which name is shown, and a number behind the stored name stays. The record keeps the name of the data, and so does the finished ship.
- **When:** with the data at the start (only when a mod is switched on), and again when the window Mods has closed; a held file is looked for again like a sound. An open window keeps the names it was opened with; every other one is built anew when it opens.
- **Not in the number of the content:** a save says the same with and without the names of a mod.
- A renamed building or part whose technology keeps its name (or the other way round) is a warning of the reader, one for each file and only for what its language changes.

**Sounds** (built, #1883, #2091, #2123): WAV, PCM, 8 or 16 bit, FLAC up to 24 bit, or OGG Vorbis; one or two channels, at most 48 kHz; music 10 minutes, sounds 15 seconds ([`own-sounds.md`](own-sounds.md)). They are played as loud as the sound they replace, so that
nobody is startled. 64 MiB hold about 25 minutes of music in the quality of the original; more is a second mod.

**Pictures** (still ones built, #2945; animations are #2958): PNG, exactly as large as the picture it replaces, only colours of the palette that picture is shown with. The head of the file is read first, so a picture
cannot ask for memory. For authors: [`../modding/pictures.md`](../modding/pictures.md).

- **An entry of the same kind** (`formats/own_picture`): the PNG becomes an entry with the size, flags and palette part of the data's and other dots. Every loader and every rule of drawing stays as it is, also the
  clipping at the edge of the map, where a picture is drawn run by run: a run begins where one of the data's begins.
- **Only what is shown:** `ui::Assets` hands the entries out (`picture_bytes()`), `content::DataFiles` never. What a rule, a save or a recording needs comes from `DataFiles`, so a nebula painted anew slows the same ships.
- **Which colours** (`formats/picture_place`, our own table): for each picture the base palettes and the pictures under it whose palette parts count. A number of the palette is allowed when it has the same colour in all of
  them and the screen does not fill it with changing ones (planets, shots, sides of a battle), or when the picture itself has it. A colour that stands at several numbers keeps the number the dot had, else it takes one of the picture's own, never 0 when there is another: 0 is clear at the edge of the map.
  Translucent dots have the blend colour and its percentage as alpha and come back as the same class. A picture that no screen shows is left out with a note.
  Not offered either: the numbers that hold the colours of the empires 9 to 13 (`ui::EmpireScreen::spare`), for globes all but the 32 of their climate (the encyclopedia and the charts have other base palettes than the battle), and for ships all but 1 to 31 and 192 to 223, for only these become greys in the lists of the colony.
  `tests/ui/own_picture_numbers_test.cpp` holds these lists together: who gives a screen new colours changes `picture_place.cpp`, too.
- **Against the player's own copy** (`content::PictureBook`): size, colours and numbers are those of his data. A picture that his copy has in another size or without one of its colours, or not at all, is left out by itself and named in the window: a picture changes no rule, and the mod counts, also in the list a network game compares (#3035). A damaged file refuses the whole mod; the tool refuses each of them. For the list in the window only the heads are read;
  a mod that is switched on is read whole, and what was made of it stays in memory (at most 16 million dots for each mod).
  An author's folder is read anew when a name, size or time in it has changed. The pictures of mods that were read take at most 256 MiB, the ones asked for longest ago go first; an import of other data forgets all.
- **When:** in the same look as the names (`app/own_names`). Then `Screen::pictures_changed()` tells the open windows: the map, the main menu and the menus load theirs again, every other one when it opens.
- **What is made out of pictures** follows them: the wide frame of the map, the light on its buttons (#2937: the mask is the difference between frame and pressed picture) and our words on the bar. The metal of the bar is computed in greys (numbers 0 to 31); a bar in
  other colours is shown as painted, without our words and the two buttons more (`ui::is_grey_bar`). The painting of the
  main menu lies under an animation that covers it whole, so it changes only with #2958.
- **Not in the number of the content**, like names.

### What differs from the answers taken over from OpenA4 (B1), and why

| There | Here | Why |
|---|---|---|
| `.zip` | `.ommod`, the same kind of archive | a mod manager unpacks a `.zip`; one file stays one file with one number |
| id with `_`, versions with ranges and words | id with a dot, three numbers, "at least this version of the same first number" | the head of the campaigns, which is built |
| own check number over the content | the file's number for people and network games; the content's number in saves | the same two numbers as campaigns |
| 512 MiB, 10,000 entries | 64 MiB, 500 entries, 256 MiB unpacked | one limit for both; it can grow later |
| a missing mod: "load anyway" with other rules | the rules stand in the save | nothing changes when a mod is gone |
| a file of the original game inside: refused | the program does not look for that | decided (Q66); the project does not host mods of others |
| three script faults, state per mod | one fault stops the script, every event starts from nothing | the closed room as built here ([`scripting.md`](scripting.md)), for campaigns and mods |

A name in the archive with `\` is read as with `/`: the zip command of the old Windows PowerShell writes folders so.

The rest of B1 stays: order by dependencies, then hints, then the player's order, then the id; mods in a circle are left out with the reason; values only; any licence for a mod of one's own (our examples have the project's, S158).

## 6. Order and conflicts

1. Only mods that are switched on, fit this version of the game and are without a mistake.
2. What a mod needs must be there and on, in at least the version it names (same first number); with `sha256` exactly that file. Otherwise it is left out, and what needs it too.
3. `not_with`: the mod that says so is left out, the other one stays. When both say so, the upper one in the player's list stays. A mod is never left out because of
   one that does not count itself: with A not with B and B not with C, only B is left out. In a circle of such mods the upper one stays.
4. Order: first what others need, then `after`, then the player's order, then the id. The same files and the same order always give the same result.
5. Switches of the rules: the mod that counts later decides, and a setting of several steps as a whole. The window Mods names who wants it otherwise, as with numbers. The player's own change stands above all of them.
6. Two files with one id: the list shows both, and only the one that the player has switched on is used, known by its number. A newer version never takes its place by itself.
7. `replaces` (#2957): the older mod gives way to the one that names it, as with `not_with`, and only once that one counts for good; so it counts again when the new one falls out. Through a chain of switched-on mods (A replaces B, B replaces C)
   A takes the place of all, or C would come back through A. A need of the older one is met by the new one whatever its version, not a need with `sha256`; `after` and `not_with` that name it hold for the new one. What the older one itself
   says about others no longer matters. Mods that replace each other in a circle are all out. Where needs close a circle only through a new one, only that one is left out. The switches and the order of the player are not touched, and
   a running game asks none of it.

The choice stands in `openmoo2.ini` under `[remembered]`, line `mods`: ids in order, each with the first eight digits of its number (`folder` for an author's folder), a minus in front of those that are
switched off. **One rule for all:** what the player has switched on stays switched on until the player switches it off or takes the mod out of the folder; when it does not count,
every new game says why and how that ends. So a file with other digits has changed and does not count until it is switched on again; it stands where the old one stood (#1662). Switching it on
and off again does without it; one that cannot be used stands there as on, so that it can be switched off, and is told with its mistake. A mod with a mistake is told until it is repaired (#1657). A mod whose file is not found is only gone when nothing in the folder can be its file: no file that cannot be read now or does not say which mod it
is, no folder that cannot be listed, and no folder named with `--mods-dir` that is not there (the window makes none in its place). It has only changed when no held file can be the one that
was switched on. A folder that does not say its id is taken for a missed one when there are at least as many of them as missed folders. Else a mod keeps its place in the window, where it can be switched off. A test walks through every state of two mods, on and off (`mod_choice_test.cpp`; #1728,
[`held-files.md`](held-files.md)).

## 7. Saves

**The save holds the changed numbers themselves.** A new critical section `RULE`, text, one line for each number that differs from the base set, in a fixed order:
`economy.building_cost 0 7 45`. Usually some hundred bytes, never more than 300 KB (all numbers changed). The lines `mod` in `META` say where they came from (id, version, number of the content).

| Case | What happens |
|---|---|
| the mod is deleted, changed or a newer version | the game goes on with exactly its rules; the details of the save name the mod. Only names, pictures and sounds of the mod are missing |
| a program without mods, or an older one | refuses the save, because it does not know the section. That is right |
| a newer program with a corrected base table | the changed numbers are laid over the new table. For a replay and a network game this counts as other rules |
| a save from a stranger | its numbers go through the same limits as a file; it never loads, looks for or fetches a mod |
| export for the original game | as today for changed rules: the original plays by its own rules; our settings file beside it takes the lines along |
| a recording | needs nothing of its own: it stands in the save beside `RULE`, and its player takes the numbers from there |
| a mod with switches of the rules | they are in the save as if the player had set them, and the game goes on without the mod. For switches alone the save names no mod: the lines `mod` are for changed numbers and scripts. A network game compares them as those of a player |
| a mod of looks | is not in the save |
| Classic | writes none of it and refuses a game that has it, as it refuses a game of a campaign: an exported save with the settings file beside it can only be loaded in the Remake |

This follows the campaigns, whose saves carry their own files, and ADR 0007 ("old saves never break"). Loading compares the number of the resulting rules with `rules-hash`. A
difference after an update of the program (a corrected base table) goes into the log; with the same version of the program the player is told in one sentence, because then somebody has changed the tables.

## 8. Strangers' files

The attacks on archive, names, JSON, links and memory are answered in `campaign-next.md` 6.5. What only mods bring:

| Attack or mishap | Answer |
|---|---|
| numbers that are allowed one by one but together never end or leave a table | step 3: narrower limits, checks across tables, a limit for every loop whose end depends on a table, random mods played for many turns |
| a mod that makes every start fail | question at the next start, `--no-mods` |
| a text that looks like a message of the program | only names can be changed, with a length and without control or invisible signs |
| names with places for numbers (`%s`) | the program fills texts with its own function that knows four forms; names of mods are never used as such a form |
| a file with the id of a well-known mod and a higher version | never replaces by itself; both numbers are shown; "official" comes only from the list in the program |
| a file that is changed after the check | it is read again at the start of a game and must have the same number |
| signs that turn or hide text in a title | refused; the log and the window use cleaned names |
| a long text that pushes the program's own words out of the window, or lines that look like them | the program's words come first; those of the author stand behind "The author says:", without line breaks; the reason in `not_with` is one line of at most 200 characters; a box names three things and how many more there are |
| a loud sound, a flashing animation | loudness as the original's; no more pictures and no faster than the animation it replaces |
| a folder a mod manager works in | files it puts there are ignored; symbolic links are not followed |
| scripts | the closed room, its limits and the player's yes ([`scripting.md`](scripting.md) sections 4, 8 and 12); in the file only the signs of the text are looked at |

### Whose pictures and sounds

**Decided (Q66):** the program does not judge pictures and sounds of mods: no comparison with the player's own copy or with known files, no refusal for it, no recipes. What stays:

- **Everything about safety:** only JSON, PNG, WAV, FLAC, OGG, plain text and a licence file, the first bytes must fit the ending; sizes, limits, paths and numbers as above. So an archive, a film, a save or a program of the game is
  refused as what it is, a file of a kind that no mod has.
- **Everything about our own work:** the sample mods, the pages, the pictures in them and this repository hold nothing of the game. Every server run looks for game files (`check_no_game_data.py`); for game texts `check_game_texts.py` is run by hand, since it needs the player's data.
- **No hosting and no list** of mods of others (S63), and no links from our pages to such files.

The plan of the campaigns still refuses files of the original by a list of numbers (`campaign-next.md` 6.5). Q66 speaks of mods; the common layer therefore looks only at kind and form, and such a list would be the
campaigns' own.

## 9. Campaigns, network, scripts

**Campaigns** (S57: the author sets the rules). In a campaign only the mods that it names change the rules; the player's others wait. Mods of looks always work. `needs_mods` is the list of
objects of `campaign-next.md` 3.5; a missing one is named with id, version and number before the start. The saves need nothing new: `RULE` stands beside `CAMP`.

**Network (#23) needs from here:**

- one list per player: version, base rules, options, `rules-hash`, and for **every** switched-on mod id, version and check number of the file (S51 says "mods", so looks count too);
- the function that compares two lists and says what differs, the same as for campaigns (`campaign-next.md` 6.6); no file is sent;
- a way out that keeps S51: "play without your mod of looks this time" switches it off for this game;
- the computer that decides holds the rules of the game and sends the lines of `RULE` at the start, so a player who comes back or joins a saved game has them; others never read their own table;
- **things as numbers, not words**, in everything that is sent: names differ by language and by mod;
- a folder cannot be used in a network game, only a file.

**Scripts** (step 12, #2801 to #2806 and #2845 to #2847; what they may do, when they are called and their limits: [`scripting.md`](scripting.md) section 12). What concerns the file, the window and the save:

- **The file:** the text `script/main.lua`, and in `mod.json` the flags and counters it remembers something in, written as in `campaign.json`: `"variables": [{ "id": "debt", "type": "counter", "min": 0, "max": 1000 }]`.
  With `"each_empire": true` there is one for every empire, `debt_1`, `debt_2` and so on. Texts it shows are keys of `text/<language>.json`. A script without `variables` is allowed, `variables` without a script are a mistake.
  Beside it there may be `script/window.lua`, which fills the page of the mod (#2804, [`scripting.md`](scripting.md) section 13), and in `mod.json` the names of the numbers that the script shows in it: `"shown": ["debt"]`. `"panels": ["map"]` names the screens it has a panel beside (#2846), `"orders": ["press", "my_turn"]` when it wants to order something for the player (#2847). Without `main.lua` it is a mistake.
- **The window:** a fifth sign, *script*, on the line; the details say which moments it listens to. The question comes when the mod is switched on; after a no it stays off. The yes counts for `mod.json`, the words and both texts together, and the question says when the mod can show pages. In a running game MODS in the game menu opens the scripts of this game first, where one can be ended, its panels are switched on and it gets leave to give orders.
- **The save:** two critical sections. `MDEF` holds for each script a small mod file with nothing but `mod.json`, the words and the script with its `window.lua`; nothing else may be in it and no more than 512 KiB, which is looked at before anything is read; then the reader of mods reads it with all its checks, as any file of a stranger. `MSCR`
  holds the state as lines: check number of the text, number of the script rules, how it stands, what it has used, its dice, its flags and counters, the numbers it shows, the question that waits for an answer, the last turn of the player that is settled (#2847); before the first script what all of them saw of the game last, when one listens to colonies or technologies (#2802). No script = neither section, and the save is what it was, byte for byte.
- **A save whose script cannot be read or would run in another way here** (other text, other prices) is loaded all the same; the script has ended, and the player is told. An older program refuses the save, for it would play on
  without the script and nobody would know. A game given back to the original goes without its scripts; the program says so before.
- **A mod with numbers and a script** is one switch. Its numbers stay in `RULE`, whatever happens to its script.
- **Campaigns:** only mods they name (step 9). Until that is built no script of a mod runs in a campaign.

## 10. Mod sites and mod managers

Looked up on 2026-12-24 in public pages; no account, nothing loaded.

| | What it is | Terms and cost | What it needs from us |
|---|---|---|---|
| **Nexus Mods** | site where authors put up mods | the page names no fee for adding a game; a game is added only with a mod that is ready to use ([page](https://help.nexusmods.com/article/104-how-can-i-add-a-new-game-to-nexus-mods), changed 2026-12-22). Files of the game are forbidden without permission; uploads are scanned for viruses; content made with AI must be marked, new rules from 2027-01-02 ([rules](https://help.nexusmods.com/article/28-file-submission-guidelines), changed 2026-11-22) | an account of a person and a first mod |
| **Vortex** | their mod manager, GPL-3.0 ([source](https://github.com/nexus-mods/vortex)) | open source, no price named; for each game an extension of three files: description, picture, a small script that names the folder ([page](https://github.com/Nexus-Mods/Vortex/wiki/LEGACY-General-Creating-a-game-extension/Home), changed 2025-05-19). It **unpacks** a downloaded archive into the folder of the mods | that extension; and mods are put up as an archive **with the `.ommod` in it**, so the file arrives whole |
| **mod.io** | store and interface for mods inside games | decided against (S63). For the record: free for permitted users, its brand must be shown, key needed also for reading, may be ended at any time without notice ([terms](https://mod.io/legal/apiterms), no date on the page) | nothing |

The folder is plain and always at one place (`mods` beside the folder of the saves), unknown files in it do no harm, a mod is one file: any manager that can copy files works. When a player drops an archive on the
window that holds exactly one `.ommod`, the program takes that one, one level deep and with the same limits.

**Decided (Q67):** the project makes the extension and the example mod when the first good mods exist; the owner puts them up with his account, marked as made with the help of AI, as the site asks.

## 11. The sample mods (B6)

Four are built, under [`examples/mods`](../../examples/README.md): `busy-yards` (numbers), `fair-picks` (prices of the race picks), `quiet-borders` (switches of the rules) and `own-tones` (sounds and music of its
own). The descriptions below are the plan of B6; the sound planned for `busy-yards` is in `own-tones`, and `quarter-report` is not built.

**`example.busy-yards`, a mod of data** ([`examples/mods/busy-yards`](../../examples/mods/busy-yards/README.md), built for step 2). Three buildings cost less, one hull is dearer and sturdier, small planets stand more pollution: nine
numbers in four tables, one pair among them; one building and its technology have an own name in English and German. Every number is explained in its page. As a test: the build list shows the new cost; save, delete the mod, load, the cost is still there; without the mod
the number of the rules is the original one.

**`example.quarter-report`, a mod with a script** (step 12). A window every ten turns with income, people and ships of the player compared with the last one; and one small event: who has been in debt for five turns gets a
loan once. As a test: same game twice, same result; the report shows nothing the player cannot see; an endless script stops and the game goes on.

Both contain only own work (section 8), name things of the game by number, and have the licence of the project, AGPL-3.0-only (S158; OpenA4 gives its examples away as CC0). Whoever makes a mod of his own chooses any licence he likes for it. Pictures are tested with made-up ones that are drawn by the test itself.

## 12. Pages for players and authors (#160)

| Page | Content | Languages |
|---|---|---|
| website "Mods" | what a mod is, install, switch on, order, remove; what is safe and what not; why a game goes on without its mod; playing together | EN, DE |
| `docs/modding/README` | what can be changed, what not; that the project hosts no mods; overview of the pages | EN, DE |
| `getting-started` | from an empty folder to a working mod in ten minutes: three numbers, check, pack, play | EN, DE |
| `package` | `mod.json` field by field, folders, limits, all messages with their cause | EN |
| `rules` | how to read the tables, order, pairs, what the computer players do with changed numbers; the list of names comes from the tool | EN |
| `names`, `sounds`, `pictures` | formats, lengths, sizes, palettes, how to look at the own copy with the tool | EN |
| `sharing` | licence, check number, versions, how to put a file on a site, managers | EN, DE |
| `scripting` | from the list of functions, made by the program | EN |

Each page comes with the step that builds its content, tried by an agent who follows only the page.

## 13. Steps, order, size

S = up to a day, M = a few days, L = a week or more of agent work. Each one is one hand-in with a check in the running program.

| # | Step | Afterwards | Size | Needs |
|---|---|---|---|---|
| 0 **built** (#936) | **A save insists on its rules:** compare `rules-hash` when loading; overlays and mods that this program cannot apply are refused with a sentence; no line is lost | no version we give away spoils a later save | S | nothing; **before the first public version** |
| 1 **built** for mods | **The common file:** archive, limits, head, numbers, folder, taken out of the campaign reader into a layer of its own (`src/package`, below `campaign` and `mods`, which may not use each other) | campaigns and mods as one file | M | is step 8 of `campaign-next.md`; built once, by whoever comes first |
| 2 **built** | **Numbers:** patch, order, conflicts; rules per game; section `RULE`; start option `--mod`; `openmoo2-tool mod check`, `mod rules` | a mod changes a game, and its save stands alone | M | 0; a folder is enough, so it does not wait for 1 |
| 3 **in part** (below) | **Numbers of strangers:** narrower limits, pairs, limits for the loops of the turn (those of the start of a game: #937), random mods played by the tests | a bad mod is refused or plays, it never stops the program | M to L | 2 |
| 4 **built** | **The window Mods**, both buttons active, order, details, faults, start without mods, website page | players can use mods: the first real version | M | 1, 2, 3 |
| 5 **built** (#1883, #2490, #2503) | **Names and sounds**, first sample mod, pages for authors | the first mods worth showing | M | 4 |
| 6 **in part** (#2945) | **Pictures:** still ones are built, animations are #2958 | own looks | L | 4 |
| 8 | **Races and leaders** as values | what players change most in such games | M | 3 |
| 9 | Campaigns that need mods | a story with its own rules | S | 2, 4 |
| 10 | From a link | one click less | S | step 14 of `campaign-next.md` |
| 11 | Network: compare, `RULE` at the start | S51 is kept | S | #23 |
| 12 **begun** (#2801) | **Scripts in mods**, second sample mod, list of functions as a page | small events, windows (S208) | nine pieces, S to M each | [`scripting.md`](scripting.md) sections 12 and 13 |
| 13 | Vortex extension, page on the mod site | S18 is complete | S | 5, and the first good mods |

There is no step 7: it was the recipes, which are dropped (Q66). The other numbers stay as they are.

**Order:** 0 soon and alone. 1 together with the campaign's file. 2, 3, 4 one after the other. Then 5, 6 and 8 side by side; the rest as it is needed. Mods stay behind the game and the campaign (S18, S29); only step 0 has a date.

**Step 3, how far it is** (2026-12-27). Two rules keep a number from stopping the game:

- **A number that something is divided by, that is a place in a table or a kind, or whose product would leave 32 bits, is refused by the reader of its table.** Since the review of
  2026-12-26: the divisor of each skill of the leaders, the range of a weapon's damage, its kind and reload, the amounts of the council and of the final score, the marks of a find.
- **What is divided by a sum or a product of several numbers** (the estimates of a battle, the worth of a planet) answers 0 when that is 0, as the ports of the economy and the design always did. The original
  stops there; its own numbers never lead to it. A loop whose end depends on such a sum ends when a round changes nothing.

How it is searched, all with made-up names (`tests/mods/each_number_test.cpp`, `random_mods_test.cpp`). The first three are hidden and take another range with each `--rng-seed`:

| Test | What it plays |
|---|---|
| `[.each-number]`, 549 parts | **each of the more than 10,000 numbers alone** at its lowest and highest value, at 0, 1 and -1, and small ones at 2 to 5 (they may be the number of a kind): in five late games in which nearly everything is in use (all technologies and buildings, leaders with every skill, ships with every part and weapon in battle with AUTO and calculated, the invaders' star, an event in each turn), in a new game with none or all switches, and in a battle at the invaders' star. It counts per table how often a game went another way, so a table that no game feels is seen |
| `[.each-number-saves]` | the same in the player's own saves of the original (`MOO2_SAVE_DIR`): spies, landings, long wars |
| `[.random-late]`, `[.random-mods]`, `[.limit-mods]` | **numbers that harm only together:** one to fifty at random in the late games and in a new one; the same for 60 turns from the start; each table as a whole at its limits |
| the short ones | run always: a third of the tables, one number each, and 30 games of 6 turns; those that were found, by name |

A whole table at its limits is not enough: with every skill at 0 no leader has a skill, and nothing is divided by it. Found and repaired this way: an armour that leaves no hit points, a galaxy whose save nobody can open (a new game is read back before it replaces the running one), a race with a government that does not exist, the
divisor of a skill, two estimates of a battle divided by 0, and a battle that never ended because a mod had made missiles torpedoes (found by random numbers; the values 2 to 5 are there since). **Still open:**
battles fought by hand with such numbers, the screens with such numbers (their divisions and places were read, not played), games of hundreds of turns, a council that meets (it does in none of these games), and narrower limits for numbers that are allowed but make
no sense.

### Tests that belong to every step

- Without a mod: the same bytes, the same draws, the same number of the rules; Classic refuses the options and does not open the folder (a test proves it).
- Every sentence of the reader once; the readers with random data (new targets beside `campaign_fuzz`), a set of bad archives shared with the campaigns.
- Step 3: random allowed numbers, one to fifty at a time, together with random options of the rules, 100 galaxies, 50 turns each, no data of the game needed as far as the model goes; every loop that
  reaches its limit names the numbers that caused it. Found cases become narrower limits.
- Save and load in the middle with the mod there, gone, newer, changed: the same game each time.
- The sample mod from the window to the save by an input script, in English and German, 640 x 480 and wide.

## 14. Risks, the largest first

1. **Allowed numbers that stop the game** (2.4). The rules were built for one set of values; nobody knows yet how many loops and tables trust it. Step 3 comes before the window, not after it; its size is the least
   certain one here.
2. **Two plans, one file.** If campaigns and mods each build their own archive layer, there are two doors to guard. Step 1 is one hand-in for both.
3. **The computer players** weigh parts with fixed numbers of their own. A mod can make a weapon that they never build. That is said in the pages for authors; no program can repair it.
4. **Wide screens.** The Remake continues pictures at the sides and draws its own words over buttons. A replaced picture must go through the same code; where it cannot, the narrow picture is shown.
5. **Promises to authors.** Names of tables are used by files of strangers from step 4 on. A renamed table then needs an old name that still works.

## 15. Answers of the owner (2026-12-24)

The page of decisions has them with what they mean; building begins only on the owner's word.

1. **The window Mods (Q65):** one list without groups, a switch in front of each mod, small signs for rules, pictures and sounds (section 4).
2. **Reworked pictures of the game in mods (Q66):** the program does not judge them; no comparison, no refusal, no recipes (section 8).
3. **Page and extension for the mod manager (Q67):** made by the project when the first good mods exist, put up by the owner (section 10).

Everything else follows from what is decided or can be changed later without breaking a file.

## 16. On a par with the community patch and other projects (#2938, 2027-01-01)

Wish of the owner: authors shall be able to do at least what the community patch 1.50/1.51 lets them do, and what other projects can beyond that. This section compares and cuts the work. Built are the switches of the rules (#2942, section 5), what a colony gets (#2943), still pictures (#2945), numbers of the battle (#2948) and what a script sees (#2951), pieces 1, 2, 4, 7 and 10 of 16.4; the other pieces are not.

**How it was made.** 1.50/1.51: from [`community-patches.md`](../re/community-patches.md) section 7, [`community-tools.md`](../re/community-tools.md) section 2 and [`patch-150.md`](../re/patch-150.md); these are statements of its authors, only few were seen in the running
patch. Other projects: a list of abilities, not checked. Ours: read in the code of batch 171 and in the list of `openmoo2-tool mod rules`; no game was played for it. No code, text or file of another project was used, and none is needed for a piece below.

### 16.1 Ability by ability

| Ability | 1.50/1.51 | Other projects | Ours today | Missing |
|---|---|---|---|---|
| **A mod as one file** with id, version, needed version of the game | configuration files in a folder, id, class, order | folder or zip | `.ommod` or folder, `mod.json`, checked with file and line (`src/package`, `src/mods/src/mod.cpp`) | nothing |
| **Order, needs, conflicts** | number and class | order of a list, needs, conflicts | list in a window with what wins and why, `needs_mods`, `after`, `not_with`, `replaces` for older ids (piece 16; `src/mods/src/order.cpp`) | nothing |
| **Values of the rules** | 285 settings in our list | single values and tables | 395 tables with more than 10,000 numbers, each with limits; 104 of the 285 whole, 6 in part | 16.2; pieces 3, 6, 8, 9, 13, 19, 20 |
| **Switches of the rules** (no Orion, no wormholes, points for an own race ...) | yes | yes | every switch that the Rules window offers for a new game; the player can set each otherwise (section 5, "Switches"; `sim/src/mod_switches.cpp`) | nothing (piece 1, built) |
| **Races and leaders** | traits of every race, prices of skills, experience of leaders | variants of the computer players' races | the changes of the computer players' races by difficulty, prices of traits, levels and offers of leaders are numbers. The traits of the 13 races and the records of the leaders are not (they stand in the player's data) | pieces 5 and 6 |
| **Names** | own text files | texts one by one | names of technologies, buildings, parts, races (`names/`) | nothing |
| **Other texts of the game** | whole text files | one by one, with places and styles | no | piece 14 |
| **Pictures** | whole archives by a list of paths | single pictures or whole archives | still pictures, one by one, checked for size and colours (#2945) | piece 17 |
| **Sounds and music** | whole archives | yes | 28 pieces of music and 51 sounds, WAV, FLAC, OGG (`app/src/own_sounds.cpp`) | nothing |
| **Films** | whole archives | yes | no | put off by the owner (16.3) |
| **Display options set by a mod** | yes | yes | no, on purpose: the settings belong to the player | only what the game tells about enemy spies, which is a rule: piece 13 |
| **Scripts at moments of the game** | four fixed places: before the choice of the race, after the galaxy is made, at a key, in a battle; none at the end of a turn | moments of the game | start and end of a turn, colonies, technologies, battles fought, answers of the player ([`scripting.md`](scripting.md) 12) | more moments: piece 18. Before the race is chosen, pieces 1 and 15 do it without a script |
| **What a script sees** | nearly everything, also raw records | a wide look | sums of each empire (money, people, fleets, treaties), and since piece 10 single stars, planets, colonies, ships, designs, leaders, spies, people on the way | nothing |
| **What a script changes** | stars, planets, ships, leaders, technologies, when a galaxy is made or with a cheat | rules worked out by a script | money, research, people, technologies, relations, finds on planets | ships, buildings, leaders: piece 18. Rules: the question in 16.3, piece 21 |
| **The galaxy made or changed by a script** | changed right after it is made | made and changed | no | piece 11 |
| **Reports, advice, questions** | box of text at a key, ten keys | not named | pages with tables and bars, panels beside four screens, questions with answers, orders for the player behind a button or at the start of a turn (#2847) | a panel beside a battle: piece 22 |
| **Several files for one script** | list of files | yes | one file for the rule, one for the windows | piece 12 |
| **Messages for the author** | a log | yes | log with line, `mod check` tries the script a hundred turns and measures its work | nothing |
| **A mod the player can set** | by editing files | settings, kept in the save | no | piece 15 |
| **Own data in the save, steps to a newer version** | no | yes | 64 flags and counters, also one for each empire. Steps are not needed: a game goes on with the script it began with | lists, and a newer version in a running game: piece 23 |
| **The save knows its mods** | its rules are in the save | mods, versions, order, scripts, settings | the numbers and the scripts themselves are in it, so it goes on without the files | nothing |
| **Network game: everybody the same** | the host sends its values | same list for all | compared before the start, each difference named (#2878); scripts wait for #2803 | #2803 |
| **Safety** | a script without an end stops the game; memory has a limit, work has none | not known | closed room, work and memory counted, the player's yes, each number with limits | #2806 |

**In one sentence:** we are ahead in safety, saves, windows of scripts, and the look of a mod for the player; level in packages, order, switches, names and sounds; behind in some values (population, devices, boarding, monsters), animations, texts, and in what a script may do with a galaxy.

### 16.2 The values, counted

Our document names 326 settings of 1.50. 41 are no rules (display, prompts, paths, a cheat). Of the other **285** a mod of ours changes **104 whole and 6 in part** (74 and 7 before pieces 2 and 7). 7 exist as a switch, which a mod can set since #2942, 1 stands in the player's own data, and **167 cannot be changed**
in any way: their number stands in our code, or they are another way of playing that we do not have. About 65 of them, by their names, are no number but a choice between two ways. A name with `*` counts as one. Counted by reading the comments of our tables against the names, not by playing each.

| Group | Settings | Whole | Part | Cannot | Examples of what is missing | Piece |
|---|---|---|---|---|---|---|
| Planets, food, production, research, money, government | 34 | 26 | 0 | 8 | which climates count as others, morale of androids, technologies that work under other governments: ways, no numbers | 2 **built** |
| People, freight, prices outside of the tables | 29 | 4 | 0 | 25 | growth, housing, people on the way (25 at once, 5 freighters each), colony ship, spy, refit, scrap | 3 |
| Weapons, drives, hulls | 51 | 24 | 2 | 23 | recharge of shields, threshold of a hit, engines that explode, the chance to shoot down a missile (2 more are switches) | 7 **built** |
| Devices, shields, bases, defence of planets | 32 | 3 | 0 | 29 | room of batteries, garrisons, cloaks, repair in battle | 8 |
| Boarding, ground troops, flow of a battle | 29 | 2 | 0 | 25 | rounds of a battle, raids, tanks and militia, commandos (2 more are switches) | 9 |
| Command points, scanners, spies | 18 | 3 | 0 | 15 | points of a base and of a ship, reach of scanners, effect of many spies, thresholds of theft | 13 |
| Leaders | 7 | 2 | 1 | 4 | price of a skill | 6 |
| Races | 6 | 4 | 0 | 0 | traits of the 13 races stand in the player's data; points for an own race are a switch (built) | 5 |
| Events, monsters, guardian, invaders | 35 | 13 | 1 | 21 | hit points and weapons of monsters, how long they stay, bribes | 19 |
| Galaxy | 14 | 13 | 1 | 0 | nothing: the single switches are built | 1 **built** |
| Start, research, technology, computer players | 30 | 10 | 1 | 17 | money and ships at the start, smaller and cheaper parts, what the computer players like (2 more are switches) | 20 |

Two numbers of the list of other projects do not stand in the names of 1.50: how many people a ship lands (4) is a number in the code, too, and goes with piece 3; a building list has 7 places because a colony's record has no more, so a longer one is a change of the save and not planned.
**The other way round** our tables hold what 1.50 does not name: the weights of the council, the feelings between races, the tempers of the computer players, the worth of planets at an advanced start.

### 16.3 Where a decision stands against it

Nothing here is changed by this plan. What each would bring, cost and risk:

| Decision | What lifting it would bring | Cost and risk | Proposal |
|---|---|---|---|
| **S209:** no script inside the calculation of a turn | rules that hang on the state of the game, for example growth that falls with every war | each forecast, tooltip and plan of a computer player asks the same numbers thousands of times in a turn; it would be slow, or the screen would show something else than what happens | stay with it. Most of it can be had between two turns: **the question below** |
| **B1:** values only, no new kinds of things | new buildings, technologies, races, ships | the records of a save have fixed places (212 technologies, 49 buildings, 40 devices), and computer players, pictures, help pages and the original's saves know only these. A large piece of work that reaches every screen | stay with it. Neither 1.50 nor the list of other projects has it, so we are not behind |
| **B5:** nothing of the 1.50 patch is read | its mods would run here | they hang on its inner workings and have no licence; after the pieces below an author can build most of them anew as a mod of ours | stay with it. A converter for a player's own configuration stays possible later |
| **S13:** pictures in the size of the original | sharper pictures by mods | each screen would need places for two sizes | stay with it; pieces 4 and 17 are enough for a par |
| **S31:** no own films (#290) | own beginning and end, own news | a decoder that reads files of strangers, three more libraries, larger files than a mod may have | stay with it. It is the one ability of others that stays open |
| **C5, Q66 and "never the program's own words"** | whole translations | see 2.7 | stay with it; piece 14 changes texts of the game only, never questions of the program |

**The one question (#2962; written, not asked): may a script of a mod change numbers of the rules while a game runs, between two turns?**

- A: **Yes, between two turns, and only numbers that the mod names beforehand.** The script works out a number at the end of a turn; the whole next turn, each forecast and each computer player uses it. Nothing is asked in the middle of a calculation, so S209 stays as it is. The player sees in the list of the game's scripts
  which numbers are changed now.
- B: Also in the middle of a calculation. Everything is possible, but turns get slower, and a tooltip can say something else than what happens.
- C: No. Numbers are fixed when a game begins, as today.

*Recommendation: A.* It gives authors nearly all that a rule worked out by a script can do, and the numbers on the screen stay true. Until the answer piece 21 waits; no other piece needs it.

### 16.4 The pieces

In the order of their use for players and authors. Each is one hand-in of one agent with its own tests; S, M as in section 13. Those with the same letter under "side by side" touch the same files and come one after the other.

| # | Piece | What is there then | Size | Needs | Side by side |
|---|---|---|---|---|---|
| 1, #2942 **built** | **Switches in a mod** | `"switches"` in a file of `rules/`: a mod sets the switches of the Rules window for a new game. The window shows who set what, and the player has the last word | M | | A |
| 2, #2943 **built** (16.6) | **Values: what a colony gives** | buildings, technologies, morale, governments, trade goods as tables | M | | B |
| 3, #2944 | **Values: people, freight, prices** | growth, housing, people on the way, what a ship lands, prices of colony ships and spies, refit and scrap | M | 2 | B |
| 4, #2945, **built** | **Pictures, part 1** | a PNG takes the place of one still picture (step 6) | M | | C |
| 5, #2946 | **Races as values** | traits of the 13 races (step 8) | M | | A |
| 6, #2947 | **Leaders as values** | skills, level and price of each leader, price of a skill (step 8) | M | 5 | A |
| 7, #2948 **built** | **Values: weapons and drives** | [Speeds, reach, arcs, racks, missiles and fighters](../modding/rules.md#battle-behaviour) | M | | D |
| 8, #2949 | **Values: devices, defence** | cloaks, shields, repair, bases, batteries and garrisons of planets | M | 7 | D |
| 9, #2950 | **Values: boarding, ground, flow** | raids, tanks and militia, commandos, bombs, rounds of a battle | M | 8 | D |
| 10, #2951, **built** | **A script sees single things** | stars, planets, colonies, ships, designs, leaders, spies, people on the way; the same words as the lists of #2847 | M | #2847 | E |
| 11, #2952 | **A script and the galaxy** | the moment `galaxy_made` before the first turn: planets, finds, colour and size of stars, later stars themselves | M | 10 | E |
| 12, #2953 | **Several files for a script** | `script/lib/NAME.lua`, `use("NAME")` | S | #2805 | E |
| 13, #2954 | **Values: command, scanners, spies** | with the number of foreign spies shown, as about, or not at all | M | 3 | B |
| 14, #2955 | **Texts of the game** | `texts/LANGUAGE.json`: single texts by place, with their gaps for names and numbers checked | M | | F |
| 15, #2956 | **Choices of a mod** | the author names up to 16 choices; the player sets them in the window Mods; numbers and scripts hang on them; the save keeps them | M | 1 | A |
| 16, #2957 **built** | **A mod that takes the place of older ones** | `"replaces"` in `mod.json` | S | | A |
| 17, #2958 | **Pictures, part 2** | animations; the tool writes a folder of PNG out of the author's own copy and back | M | 4 | C |
| 18, #2959 | **More moments and orders of scripts** | ship built, leader hired, treaty made, event begun; a building, a leader, a ship of an own design, a colony | M | 10 | E |
| 19, #2960 | **Values: monsters, guardian, events** | their ships, hit points, how long they stay | M | 7 | D |
| 20, #2961 | **Values: start, research, computer players** | money and ships of a start, smaller parts, likes of the computer players | M | 13 | B |
| 21, #2962 | **A script changes numbers between two turns** | only after the owner's yes (16.3) | M | 2, 10 | E |
| 22, #2963 | **A panel beside a battle** | `"battle"` as a fifth screen of `panels`, shows what the player sees there | S | #2846, 10 | E |
| 23, #2964 | **Lists, and a newer version in a running game** | a number for each star or colony; the author's own step from one version to the next, only when the player asks for it | M | 10, 15 | E |

Races, leaders, pictures were steps 6 and 8 of section 13 and keep what stands there. Campaigns that need mods (step 9) and the pages `pictures`, `scripting` and `sharing` are no part of the comparison and stay as planned. #2805 (pages and sample) describes what is built when it comes; each piece brings its own lines for the pages later.

### 16.5 What makes them safe

**Every piece:** Remake only, and a test proves that Classic is the same byte for byte and refuses it; without a mod the same draws, the same save, the same pixels. Every sentence in English and German. What is refused is refused whole, with file and line.

**Values (2, 3, 6 to 9, 13, 19, 20).**

- A number goes out of the code into a table with exactly the value it had, one piece of the code after the other. The proof is the comparison with the original, not the reading. No rule changes, so Classic uses the same table.
- New tables change the number of the base rules. A save of yesterday is opened with a line in the log, as after every change of tables ([`remake-save.md`](remake-save.md) "Other rules"). A recording with other rules is refused, as today.
- Each table has limits, is read by the searches of step 3 (`each_number_test.cpp`, `random_mods_test.cpp`), and a number that something is divided by is never 0. Where one value stands twice it is a pair (`kTwins`).
- **The computer players and the forecasts use the same table as the rule.** A second copy of the value in their code is looked for first; else a forecast lies.
- Help pages that state the number read it from the rules of the game, as the encyclopedia does.
- **Another way of playing is no value.** What is a choice between two ways becomes a switch with an issue of its own, and only when somebody wants it. The piece lists those it met and leaves them.

**Switches (1).** Only names the program knows; two that exclude each other are refused with the sentence of the window. They are written into the save as the switches of a player, so nothing new is in it, and the network compares them already. The player's own change in the window stays above the mod.
A switch that may be changed in a running game keeps that.

**Choices (15).** Values from a short list of the author, never free text. In the save as part of what the mod changed; a game never asks the file again. In a network game the host's choices count and are in what is compared.

**Pictures and texts (4, 14, 17).** At once, never in a save, never in a turn. Pictures: the exact size and colours, the rules go on reading the player's own data (2.5). Texts: each gap must be there once and of the same kind; length as the place allows; the game's own question boxes, saving, loading and links cannot be named.
The tool writes pictures only from the author's own copy to his own disk; our samples hold none.

**Races and leaders (5, 6).** As numbers in `RULE`. A government that does not exist and more than four leaders of a kind stay impossible (#1986). The balance between the computer players is measured with the shipped values before and after: no difference allowed.

**Scripts (10 to 12, 18, 21 to 23).** All in the closed room, with the counted work, one fault ends the script, the yes of the player, the state in `MSCR`.

- *Seeing (10):* the rule script sees the whole game (S17, B3), the windows still only the player's copy. Lists are numbered from 1 and sorted by place, each answer is a plain value, no record gets out. A test takes each field once, with a secret of an empire the player has never met: the rule script is told it, no window is. Built: [`scripting.md`](scripting.md) section 12.
- *Galaxy (11):* changes go through the same checks as the orders of campaigns (`change_planet`), then the galaxy is read again as a whole: every home can be reached, has its planets, and no count leaves its table; else the galaxy stays as it was made and the script has ended with a sentence. The dice are the script's own.
  In a network game the host makes the galaxy, as always.
- *Files (12):* only names inside the mod, at most 16, all together inside the 64 KiB of a script, each loaded once; they belong to the text that the player says yes to. No `require`, no path.
- *Orders (18):* only between two turns; a full table of ships, a leader in service, a place without room give `false`. Each says in its page what it does to the score.
- *Numbers between two turns (21):* only tables named in `mod.json`, inside their limits, checked as a whole as at the start; at most 64 in a turn. They stand in `RULE`, so the save and a network game have them without the script; a recording notes the turn in which they change.
- *A newer version (23):* never by itself. The old game is kept as a save of its own, the step runs once, and a fault leaves the game with its old version.

**Afterwards** the security reading (#2806) goes over pieces 10 to 12, 18, 21 and 23 as well; it should come behind them or once more.

### 16.6 What a colony gets (#2943, built 2027-01-02)

33 tables with 574 numbers in `economy.rules`; what they mean stands for authors in [`rules.md`](../modding/rules.md) "What a colony gets".

- **Rows of the buildings have 49 places,** like price and upkeep: any building that stays in a colony may give any of it (`sim::stays_in_colony`; for the others `mod check` warns and the encyclopedia promises nothing). `Economy::buildings_give` and `building_parts` are the only readers, so a later piece (#2962) can ask them for an empire
  or a colony: both know the colony, and its owner. Governments go through `EconomyRules::government_work` and `government_money`, prices of ships through `ship_price_under`, which the ship design uses as well.
- **Same results:** each formula with a share was written as percent or twelfths that round exactly as before; `tests/sim/colony_values_test.cpp` compares every price from -40,000 to 70,000 and each number of a building, and the
  recorded cases of the original go over the whole.
- **Saves and recordings of 0.172.0 go on:** the number of the rules leaves out a table that holds what the program held itself before (`core/colony_rule_defaults.hpp`), so it is the same number as then, also in a game with a mod. Only a
  recorded game whose mod passes the ends named next can come out otherwise; its replay stops there and says so.
- **With numbers of its own** (`stop_sums`) a game ends values at the end of their fields: one inhabitant's work at 100 (127 with his race; the forecasts for a planet and the boxes end at the same places), growth at 30 people a turn, a colony's food, industry, research and money and an empire's sums at 32767, and the
  computer players' rating of a planet at its highest. Without a mod nothing of that is asked.
- **Building 16** takes off what a step costs as soon as its price is another one than 2. The original's own bookkeeping takes off less, which its repair mends; with a higher price it would spend industry that is not there.
- **Left out, for they are another way of playing and no number:** which technology gives a thing, which climates count as others, a planet's climate under a shield, no morale for some governments, whether androids feel
  morale, which output pollutes, freighters of a government. Numbers of other pieces: population and freight (#2944), command points (#2954), leaders (#2947), wishes of the computer players (#2961).
  No piece has gravity, conquered people, a blockade and the sale of food yet.
