# Remake save format (issue #157)

Status 2026-12-17, design note for ADR [0007](../decisions/0007-saves.md) (amendment of 2026-12-17). Owner decision
of 2026-12-15 (open-decisions A6): **Classic** plays with the original's save files (`SAVEn.GAM` + the sidecar of
[`save-sidecar.md`](save-sidecar.md)); **Remake (Modern)** gets its own save format, loads original and
community-patch saves and can give a game back to the original when it fits. Implementation:
`src/save/include/openmoo2/save/remake_save.hpp`; tool page: [`../tools/save.md`](../tools/save.md).

## Goals

- One file per game that holds everything the Remake needs: the game state, the random generator state, the rule set
  with its options and hash, the numbers of mods, the program version and the command journal.
- Grows beyond the original's limits (#163: more stars, players, ships): no table has a fixed slot count in the format.
- Old saves never break (ADR 0007): versioned container, versioned record layouts, migrations, a compatibility test.
- Damage is detected (integrity check), never played.
- Our own format: own section names and keys; no layout taken from community patches.

## The container

All numbers little-endian. A file is a fixed start, a list of sections and a checksum section at the end.

| Offset | Size | Content |
|---|---|---|
| 0 | 16 | magic `OPENMOO2-SAVE` followed by `\r\n\x1A` (catches text-mode transfers and lets `type` stop early) |
| 16 | 2 | format major version (1) |
| 18 | 2 | format minor version (0) |
| 20 | ... | sections: 4-byte tag (ASCII letters, digits, space), u32 payload length, payload |

- **Tags:** an upper-case first letter marks a **critical** section (a reader that does not know it refuses the file:
  the game would be incomplete without it), a lower-case first letter an **ancillary** one (a reader that does not
  know it keeps it and writes it back unchanged). The idea comes from PNG's chunk naming.
- **Order:** `META` first (exactly once), `SUMS` last (exactly once, nothing after it); the rest in any order. The
  writer uses: `META GAME RAND TABL... BLOB... EMPS ROOM SIZE WIDE RULE CAMP PRIZ FILE AGIN MISN CDEF MDEF MSCR TURN jrnl ... SUMS`.
- **Integrity:** `SUMS` holds the SHA-256 (32 bytes) of every byte before its tag. A file whose sum does not match is
  refused (`checksum`, "the file is damaged"); there is no "load anyway". SHA-256 is already in `core` (rule-set and
  sidecar hashes); the cost is irrelevant for a file of about 200 KB.
- **Limits** (so a damaged or hostile file cannot make the reader allocate without bound): a file of at most 256 MiB,
  a record of at most 64 KiB, a table of at most 1,000,000 slots, a text section of at most 1 MiB (the message log and the notes on the map 8 MiB), a text line of at
  most 4,096 bytes, at most 1,000 sections (900 unknown ones). Every length is checked against the bytes that are left before it is used. The size of
  a file is looked at before it is read, and only the first bytes say that it may be so large: any other file counts as an original save, at most
  1 MiB; the sidecar beside one at most 64 MiB (`core/read_file.hpp`, #1061).
- No compression in version 1 (a 1.31-sized game is 208 KB; a later minor version can add a compressed ancillary
  section kind, a compressed state would need a major version).

## Sections of version 1.0

Text sections are UTF-8, one `key value` line each (`\n` ends a line, the value is the rest of the line after the
first space), the same style as the sidecar and the rule tables: readable in a hex viewer, easy to diff. Numbers are
decimal. Keys a reader does not know are kept in file order and written back unchanged.

| Tag | Kind | Content |
|---|---|---|
| `META` | text, critical | who wrote the game and with which rules (below) |
| `GAME` | text, critical | named scalars of the game: `stardate` (stardate x 10, u32, required), `save-slot` (u8), `description` (the save's name, UTF-8), `invader-prices` (optional, #223: the invaders' tables as in the sidecar, 19 numbers; older readers keep it as an unknown key), `turns` (optional: `<number> <stardate>`, the number of the turn's calculation the game has run by, [`replay.md`](replay.md), and the `stardate` it was written at; "The invaders' count" below), `names` (optional, #2149: `<language> <stardate>`, `en`, `de`, `fr`, `es` or `it`: the data in whose signs the names of the game are written, [`data-language.md`](data-language.md) "Names in a game"; it holds only for the `stardate` beside it, for the same reason; the word `unknown` in the place of the language holds for every date) |
| `RAND` | text, critical | the generator: `generator lcg-1.31` (the original's LCG, docs/re/rng.md; another name is refused) and `state` (u32) |
| `TABL` | binary, critical, repeated | one record table (below) |
| `BLOB` | binary, critical, repeated | one block of the original's file that the remake does not model as named data yet (below) |
| `jrnl` | text, ancillary | the command journal: one `<stardate x 10> <command text>` per line, oldest first ([`commands.md`](commands.md)); a line has at most 4,096 characters, a longer order goes on in lines `<stardate x 10> + <rest>` ([`commands.md`](commands.md) "Journal", #1332), and when the section is full the oldest orders are left out (nothing marks it; `save::journal_is_whole` tells from the size whether that may have happened) |
| `mlog` | text, ancillary | the message log (#293, [`message-log.md`](message-log.md)): one line per message, oldest first, `<turn> <kind> <place> <number> <text>`, and right after a message about a colony or a fleet what stays of its place (#1144): `at <planet>` or `at <star> <empire>`, and after that the names somebody gave that are also names of a thing (#2503): `names <bytes> <name>`, a blank between several, at most 8 of at most 60 bytes (a reader that does not know such a line skips it); the text is UTF-8 without control characters, a line has at most 1024 bytes. A game with several humans (hot seat) holds one log per empire: each group starts with a line `@<empire>` (0 to 7, up to 12 in a game for 13 empires); lines before any marker are one log of a save of before, which goes to the human of the game. Written only when a log is not empty; a file without it has an empty log, and the pinned compatibility hash of a game without a log is unchanged. It is not in the sidecar of an exported game. When the save is written, a message that is no such text gets a `?` for every wrong byte and is cut at 1024 bytes; a wrong place or mark of an empire is left out with what belongs to it. The log names the number of the line (#1264) |
| `bwai` | text, ancillary | what waits outside the build queues (#295, [`build-lists.md`](build-lists.md)): `<empire> <colony> <items>` or `<empire> <colony> new` (a new colony that waits for its list, #2073), one line per colony (of several the last counts, #1064), printable ASCII. Written only when something waits; not in a save in the original's format |
| `xplr` | text, ancillary | the ships that explore by themselves (#301, [`scouts.md`](scouts.md)): `<empire> <ship slot> <hash of the ship name>` per line, one per ship (of several the last counts), printable ASCII. Written only when a ship explores; not in a save in the original's format |
| `stat` | text, ancillary | the record of each person's empire (#2416, [`empire-record.md`](empire-record.md)): six numbers of every turn, counters of colonies, ships and wars, printable ASCII, a group per person behind a line `@<empire>`. At most 8 MB; a program that does not know the section keeps it and notes nothing. Written from the first turn end on; not in a save in the original's format |
| `nums` | text, ancillary | the numbers by which people at other computers know the records of the game (#1722, [`one-door.md`](one-door.md)), printable ASCII: `<empire> planets <first number> <planet> ...`, `<empire> colony <number> <planet> <known 0/1> <gone>`, `<empire> ship <number> <slot> <gone> <owner> <builder> <built> <look>`. A number that is none of this, or leads out of a table, is left out. At most 8 MB, as the message log; a program that does not know the section keeps it. Written only when somebody plays at another computer |
| `seat` | text, ancillary | the people of a network game (#2766, [`network-step-5.md`](network-step-5.md) section 2), printable ASCII: `game <32 hexadecimal digits>` (the number under which the deciding computer has the secrets of the seats; never a secret), `<empire> elsewhere` for each living person at another computer, and `<empire> news <stardate x 10> <form> <hex>`, the news somebody there has got and not read, in the form of the messages with that number; a long one goes on in further lines. Whoever is no living person, and news of another turn or form, are left out. Written only in a game in which somebody sat elsewhere; not in a save in the original's format |
| `wind` | text, ancillary | the windows after the turn that still wait for the player (#554, [`battle-save.md`](battle-save.md) "A window after the turn"): one block per person who has something waiting (#1008): `empire N`, then `invaders <room 0/1> <line>`, `news <kind> <opening>\|<story>`, `report <text>`, `summary`, `landing <planet>` (a new colony whose landing scene or name prompt was open, #1145; a program of before leaves the line out); `fallen N` for each human who has not been told yet that his empire fell (#599), whoever `empire` is; `ended N M` for each empire that left the game in the turn whose news this human has not heard, M = whom it gave itself up to, `-` = beaten (#1437, several people at one computer only; a program of before leaves the line out and tells one empire); `gone C P` for each colony that went with its star in that turn, C = its number, P = its planet, so that the news still name the place for whoever reads them later (#2005, several people at one computer only; a program of before leaves the line out and names no place); `unheard` when the only person left sat at another computer and has not heard the news of the last turn, which a turn otherwise gives out itself (#2482; a program of before leaves the line out, and then they are not told); `notice <text>` for what the program still has to say to whoever sits down next, a failed save for example (#1540; a program of before leaves the line out). There is no largest number of reports (#1543). Printable ASCII; other bytes of a text, `%` and the bar inside it are `%XX`. Written only while something waits; not in a save in the original's format |
| `gone` | text, ancillary | several people at one computer: what the orders of this turn have changed at once, as it was before, for the others (#1617, `save/before_orders.hpp`): `<stardate x 10> ship <slot> <the 129 bytes of its record in hex>` and `<stardate x 10> people <slot> <buildings as bits> <word of the list per inhabitant>` (#1765), and `<stardate x 10> turns <slot> <empire> <turns> <others 0/1>`: turns left of a ship as that empire, or everybody else, reads them (#2099, #2114) (the first version wrote `<stardate x 10> colony <slot> <people> <bases as bits>`, which is still read). Lines of another date count for nothing (an older program keeps the section and does not read it), nor do lines that do not fit the game, nor a second line about the same ship or colony (`turns`: one for the others and one for each empire whose own order it was, #2355). Written only when there is something; not in a save in the original's format: exporting to it lets a held sale of building 45 take effect |
| `note` | text, ancillary | the notes on the map (#304, [`find-and-notes.md`](find-and-notes.md)): per empire a line `@<empire>`, then one line per note, `<star> <sign> [<text>]`; UTF-8 without control characters, a line break in the text is U+2028 (#1459). At most 8 MB, as the message log: more than three times what 13 people can write at 255 stars, so no note stops a save (#2143); a program from before 2026-12-29 takes 1 MB and refuses a save with more, with a message. Written only when there is a note; not in the sidecar of an exported game. A bad line is mended or left out as in `mlog` |
| `rply` | binary, ancillary | what the game keeps to be watched again (#300, [`replay.md`](replay.md)). Written only while recording; not in the sidecar of an exported game |
| `CAMP` | text, critical | a game of a campaign (#620, [`campaign.md`](campaign.md) section 10): the run, a line each: `campaign <id> <version> <SHA-256>`, `seed <n>`, `level easy\|normal\|hard`, `station <id> <attempt>`, `variable <n>` per variable of the campaign (as the map was entered), `chosen <option> <value>` per answer at the start of a campaign that asks for one (#994, [`campaign-start.md`](campaign-start.md) section 8), `result <station> <result> <turns> <attempts> <points> <medal> <level>` per finished map, `choice <station> <option>` per choice the player has made in the story (#1778), `bag money\|technologies\|fields\|levels\|leader\|ship\|design ...` for what can come along into a later map, only in a campaign that takes something along (#2488, [`campaign.md`](campaign.md) section 26). Printable ASCII. Written only in such a game, always together with the next two |
| `PRIZ` | text, critical | only of a run in whose bag a ship waits that nobody builds, the guardian's prize or one of the invaders (#2860): one line `prizes <n>`, how many. It belongs to the lines of `CAMP` and stands behind that section, before `FILE`. 0.167 and 0.168 may refuse such a ship, and say with it that a newer program wrote the save |
| `FILE` | text, critical | only of a run that was started from a campaign in one file (#465): one line `file <SHA-256>`, the number of that file. It belongs to the lines of `CAMP` and stands behind that section, before `AGIN`; it has its own for the same reason as `AGIN` |
| `AGIN` | text, critical | only of a run through a campaign that was begun again from a station (#2103): one line `again <n>`, its number. It belongs to the lines of `CAMP` and stands behind that section; it has its own so that a program from before it says that a newer one wrote the save |
| `MISN` | text, critical | Fleet arrivals and their report use `along ship`, `along design`, `along fleet`, `along plans` and `along command` (section 26 of `campaign.md`). `CAMP` and the run use `bag ship` and `bag design`. Both campaign sections allow 16 MiB for fleets. The rest describes the map in file order. `goal open\|reached\|failed <shown 0/1> <turns held>`, `failure <turns held>`, `event <times> <last turn>`, `variable <n>` (as it is now), `start <n>` (a number of the start of the map that a condition asks for), `count <kind> <who> <whom> <detail> <n>` (what the map has counted, [`campaign.md`](campaign.md) section 22), `group <ships ever put into it>`, `scene <n> <turn>` (a scene of the campaign that waits for the player, by its place in the file, since the end of this turn; #1937), `talk <scene> <turn> <used> <reply> <before>`, `reached <goal> <turn>`, `shown <scene> <turn>`, `asked <empires>`, `play_on offered\|chosen <turn>` (a question on its way, and what only some maps ask for; #2101, [`campaign.md`](campaign.md) section 25), `result <name>` once the map has ended; then `guide <step>` when the map has a guide that has begun (#532), `date <stardate x 10>` when the map shows another date than the rules count (#2101), `along money\|technologies\|fields\|levels\|leader ...` for what came along into this map (#2488), and what the campaign notes beside the records (#621): `ship <slot> <group> held\|free`, `treaty <empire> <empire> <locked until stardate x 10>`, `council_war <other candidate> <human>` for a declaration delayed by the lock (#2326, absent in older saves; a program from before calls a save with this line damaged, which it has only while the declaration waits), `raid <slot>` for a ship of a raid and `roads <turns>` for how long the story still keeps the roads closed (#2928, only while there is a raid or the roads are closed; a program from before refuses such a save and says that a newer version has saved it: tried with 0.165.0 to 0.170.0), `research <empire> <word> <number>` for technologies that are locked (#2502), `service 0 <word> <number>` for the leaders who were let go and for the empire whose leaders are watched, `reserved 0 <word> <bits>` for leaders reserved for the story (#2543, words 0 to 2, one bit per leader, missing words mean none), `guardian 2` if a story event gave officer 65. An arrival from the bag needs only its `along leader` line (#2488, [`campaign.md`](campaign.md) section 26) |
| `brif` | text, ancillary | what the briefing of the campaign's map was told with (#2365, [`campaign.md`](campaign.md) section 25): `map <station> <attempt> <maps behind the player>`, then `value <n>` for each variable in their order. Printable ASCII. Written only on a map with a scene before its briefing, once that has been told; lines that are of another map or do not fit are left out with a line in the log, and the save is loaded |
| `pick` | text, ancillary | confirmation of the choice of leaders and ships on the first turn (#2524, #2525). `map <station> <attempt> <maps behind the player>` followed by `leader <record>` for each leader in record order and `ship <bag position>` for each selected ship. The map line alone confirms an empty choice. Older programs can skip it. The game uses `MISN` for arrivals even if the confirmation is missing or stale. |
| `came` | text, ancillary | the ships that came along to the campaign's map from an earlier one (#2885, [`campaign.md`](campaign.md) section 26). First `map <station> <attempt> <maps behind the player>`, then `ship <slot>` for each, ascending. 0.169 and before keep it as it is; lines of another map, or one that does not fit, take the whole section out, never the save |
| `card` | text, ancillary | what the card at the end of a campaign tells of each map (#2929, [`campaign.md`](campaign.md) section 30), printable ASCII: `map ...` for each map behind the player, `tried ...` for the failed attempts at this one, `now ...` with its playing time. Written only when there is any of it. 0.170 and before keep it as it is; a line that is none of these or fits no map of the run says nothing |
| `camx` | text, ancillary | what else belongs to the campaign's map (#2702, #2703, [`campaign.md`](campaign.md) section 28). First `map <station> <attempt> <maps behind the player>`, then `hired <word 0 to 2> <number>` with one bit for each leader hired on this map, and before the first turn `opening` with the messages of the start in their order: `message <speaker> <key>`, `script <speaker> <key>` or `stopped`; speaker -1 = nobody. Lines of another map, or one that does not fit, take the whole section out, never the save |
| `CDEF` | binary, critical | the author's files the run was started with (at most 5 MiB): number of files (u32), then per file the name and the text, each with its length (u32) in front; `campaign.json` and `text/<language>.json` only |
| `TURN` | text, critical | the turn that waits in a battle or at a question (#439, [`battle-save.md`](battle-save.md)): the answers and the moves of the battles since the turn began; `GAME` and the tables are the game before the turn. Printable ASCII, written only while a turn waits |
| `MDEF` | binary, critical | the scripts of mods the game was begun with (#2801, [`mods.md`](mods.md) section 9): a zip archive with stored entries `1.ommod`, `2.ommod` ..., at most 8, each a small mod with `mod.json`, `text/<language>.json`, `script/main.lua` and, when it has pages, `script/window.lua` (#2804). Read with the checks of any mod. Written only in a game with such scripts |
| `MSCR` | text, critical | how they stand, in the same order: `script <SHA-256 of the text> <number of the script rules> runs\|stopped\|ended\|declined <turn> <instructions> <messages> <orders>`, then `stop <fault> <event> <turn>` for a stopped one and `value <name> <n>` for each flag and counter that is not as at its start, and `shown <empire> <name> <number>` for each number noted for the pages of a person (#2804; empires from 1). What does not fit ends the script and never refuses the save |
| `RULE` | text, critical | the numbers of the rule tables this game has changed (#158, [`mods.md`](mods.md) section 7): `<table> <row> <column> <value>` per line, counted from 0, sorted by name, row and column, each place once, at most 20,000 lines. Only numbers that differ from the base set. Written only in a game that began with mods. The game goes by these lines alone; the lines `mod` of `META` say where they come from |
| `EMPS` | binary, critical | only in a game for 13 empires (#573, [`more-empires.md`](more-empires.md) section 2.5): what the end of the original's file has no place for (below) |
| `ROOM` | text, critical | only in a game with more colony and ship records than the original's (#1382, [`large-galaxies.md`](large-galaxies.md)): `colonies <records>` (250 to 1275) and `ships <records>` (500 to 2000). The two tables say the same and must agree. The section is there for programs from before it: they refuse the file and say that OpenMOO2 has to be updated |
| `SIZE` | text, critical | only in a game whose galaxy is larger than 5400 x 2160 or shown whole at a scale above 107 (#1683; a mod with few stars on a large map and a wide shape): `width`, `height` and `scale`. The original's tail says the same and must agree. The section is there for programs from before the higher limits: they refuse the file and say that OpenMOO2 has to be updated |
| `WIDE` | text, critical | only in a game with a number above what the original's field holds (#1777): so far `supernova <research still needed>`, above 32,767 (#1791). The slot of the event says the same (its second value is 0x80 above the third byte of the number) and must agree. The section is there for programs from before it, which would read the number wrong: they refuse the file and say that OpenMOO2 has to be updated. In a save without the section the second value means nothing. An export to the original sets the number to 32,767 |
| `SUMS` | binary, critical | SHA-256 of everything before |

**Travelling ships.** A ship row can include `captured`, `refit` and `extra <bits>` before its design.
In `CAMP`, `bag twin <index> <level> <xp> [name]` reuses a previous ship's parts and flags.
In `MISN`, `refit <slot> <words>` keeps the design from before a pending refit. The 25 words are eight
hex digits each, in record order, little-endian within each word. The final byte is 1 after the 99 design
bytes. These words are used only to extract checked parts on departure. Earlier saves omit them.
See [campaign section 26](campaign.md) for all fields and the separate run history.

**`META` keys:**

| Key | Meaning | Rule |
|---|---|---|
| `remake` | version of the program that wrote the file (`major.minor.patch`) | required |
| `ruleset` | base rule set id (`classic-1.31`) | required |
| `overlay` | one overlay rule set per line, in the order applied | repeatable, at most 1,024 |
| `option` | one enabled rule option (`fix.*`, `opt.*`, ADR 0006, [`rule-options.md`](rule-options.md)); with a minus before the id one that is off although the Remake always did so (#1030, "Running games" there; older readers keep it) | repeatable, at most 1,024; a load keeps each once and the first 512 of those it does not know |
| `mod` | `<id> <version> <sha256>` of one active mod (ADR 0009), whose numbers stand in `RULE`: id (at most 80 characters), version, number of its content ([`mods.md`](mods.md) section 7). Without `RULE` the file is refused ("Other rules") | repeatable |
| `moved-settings` | how many of the settings that became rules `option` speaks for (as the sidecar, #940) | optional: an older game takes them over when it is loaded |
| `rules-hash` | SHA-256 of the resolved rule set (as the sidecar) | optional: an import without a sidecar does not know it; the program writes it with the next save |
| `own-rules` | `yes`: the game was saved while the program ran with the player's own rule tables (#936); see "Other rules" | optional; left out with the tables of the program |
| `origin` | where the game came from: `new-game` (started in the remake), `original-1.31` (imported from an original save of the 1.31 layout, which 1.40b23 shares) | required |
| `origin-sha256` | SHA-256 of the imported file | only for imports |

**The invaders' count** (`GAME` `turns`, #1766): before number 9 a ship of the invaders that left a star was never counted as home. A game with a lower number, or without the key, is put right once when it is loaded:
no size counts more ships as sent out than are on the map. Two rules keep that safe. A game saved in the middle of a turn is left as it is, because that turn has to run as it was saved (#439);
its saves keep the old number until a load without a waiting turn has done the count. And the number holds only for the stardate beside it: an older program does not know the key, writes it back as it
was and plays on by its own rules, so a date that does not fit means "not counted" (so does a number without a date, as programs from the middle of batch 153 wrote it).
Ships count by their builder, so a captured one stays counted as sent out, as in the original. The [export](#export-to-the-original) of a game with a lower number is put right in the file itself, for the original cannot do it; a game that was
taken over from the original and not saved by the program since goes back byte for byte. The export's sidecar holds no number, so it is counted again at every load, which gives back only an invader ship that was captured and then scrapped or lost. A save
of the original is not counted, also not after the program or `save convert` has taken it over: `save convert` writes today's number then.

There is no `mode` key: the format is the Remake mode's (Classic keeps the original's files). A Remake game is a
Remake game for good; [Export](#export-to-the-original) gives the original a copy.

**`TABL` payload:** u8 name length, name (`[a-z0-9-]`, 1-32 bytes), u16 record layout version, u32 record size, u32
slot count, u32 count, then slot count x record size bytes. The name says which table; the count is the table's
count field (the used part, or the high-water mark for colonies; equal to the slot count for tables that have none).
The slot count is free: a Remake game with 1,000 stars is the same format, only the slot count differs.

Version 1 tables, layout 1:

| Table | Record size | Slots of a 1.31 game | Count |
|---|---|---|---|
| `colony` | 0x169 | 250 | the high-water mark of the colony table |
| `planet` | 0x11 | 360 | planets of the galaxy |
| `star` | 0x71 | 72 | stars of the galaxy |
| `leader` | 0x3B | 67 | 67 (no count field) |
| `player` | 0xEA9 | 8 | empires in the game |
| `ship` | 0x81 | 500 | the ship table's count field |
| `event` | 9 | 36 | 36 (no count field) |

**Record layout 1** is the record layout of the simulation (`sim::RecordTable`, the tables of `sim::TurnState`):
the remake's ports work on these bytes and every field has an own name in the save layer (`src/save/src/fields.cpp`,
[`../re/formats/save.md`](../re/formats/save.md)). Today it equals the 1.31 record layout, because Classic parity
needs exactly that layout in memory. When the simulation gets records of its own (wider counters
`fix.economy.wide_counters`, ...), they become a new layout of that table with a
migration from the one before; the format around them does not change.

**Record layout 2** (#573) is for games with 9 to 13 empires; a game keeps the layout it was started with, so nothing is migrated. The
tables `star`, `player`, `colony` and `ship` have it together, with 13 player slots and the section `EMPS`, or none of them.
The first bytes of a record are those of layout 1, an extension follows ([`more-empires.md`](more-empires.md) section 2;
the lists of the fields are in `openmoo2/sim/empire_fields.hpp`):

| Table | Record size | Difference |
|---|---|---|
| `star` | 0xAA | 57 bytes: entries and bits of the empires 8 to 12 |
| `player` | 0x1090 | 487 bytes: the same |
| `colony` | 0x187 | 30 bytes: the same, growth for 15 kinds of people; androids and natives are the kinds 13 and 14 |
| `ship` | 0x81 | only the codes of the owners that are no empire: 24 to 30 instead of 8 to 14 |

**`EMPS` payload** (1765 bytes): three bytes with the bits 8 to 12 of the masks "reports read", "messages read", "news read"; five bytes each
for "something happened" and the first message, the most messages and the number of messages of the empires 8 to 12; the messages 101 to 163 (18
bytes each); the spy reports 51 to 82 (19 bytes each).

**`BLOB` payload:** u8 name length, name, then the bytes. Version 1 has two:

- `original-header`: the 0x25D bytes before the colony table of the original's file (format word, settings block,
  options; the named values of `GAME`, `RAND` and the colony count are also in there, see the precedence rule below).
- `original-tail`: every byte after the ship table (map popups, galaxy block, history, reports, messages, council,
  race 13 state, the reserved block; the `event` table is also in there). In a galaxy with more than 72 stars the first 23 bytes of the
  reserved block (0x32898) hold the marks "no colonise question left" of the stars from 72 on, one bit per star (#1007); no save of the original has such stars.

These blocks keep the parts of a game that the remake reads and writes in the original's layout and has not given a
named section yet; they make the export byte-exact. **Precedence:** the named values (`GAME`, `RAND`, the table counts)
and the `event` table are the game; the blob bytes at the same places are what the original file held when it was
last exported and are overwritten on export. A later version moves more of the blobs into named sections (new
section or key, minor version) without breaking older files: an older file still has the blob, and its values are
read from there.

## Compatibility

- **Major version** higher than the reader's: refused (`newer_format`), the message names both versions ("written by
  a newer OpenMOO2 (format 2.0); this program reads format 1.x"). A major version changes only when a file of it
  cannot be read correctly by an older program.
- **Minor version** higher: read, flagged `from_newer` (the program warns once); unknown ancillary sections and text
  keys are kept and written back. A minor version may only add things an older reader can ignore; anything it must
  understand is a critical section (refused by older readers) or a major version.
- **Older versions** (major or layout): migrated on read, oldest first, one step per version; the writer always
  writes the newest. Version 1.0 is the first, so there are no migrations yet.
- **Record layout** per table: a layout above the reader's is refused (the state would be misread). Layout 1 and 2 stand side by side: they are
  for different numbers of empires. The record size must equal the layout's record size.
- **Compatibility suite:** `tests/save/remake_save_test.cpp` builds a fixed synthetic game, writes it with a fixed
  program version and checks the SHA-256 of the file against a pinned value (any change of the writer's output for the
  same game is seen and must come with a format or layout version); a hand-written version 1.0 file in the test
  source must load in every later release. From the first release on, each release adds its own file to the suite.
- **Never a crash:** every error is a value naming the file, the section (tag and offset), the field and the value.
- **Nothing is lost by saving again** (#936): unknown keys of `META`, `GAME` and `RAND` and unknown ancillary sections go with the game in the session
  (`save::KeptParts`) into every save it writes. Only when the game itself would not fit into the file any more are they left out, with a warning in the
  log: a game has to stay savable, whatever a stranger's file brought. The sidecar of a Classic save keeps the lines of a newer version in the same way, and
  its version number with them. When the Remake takes such a game over, these lines go into `META` as `sidecar-line <version> <key> <value>` (#1220): this
  program does not use them, a newer one finds them there. A line longer than a save's line may be, or that is no UTF-8 text, and what is above 256 KiB together
  is left out with a warning in the log.

## Other rules (#936)

The program compares the rules a game was saved with with its own when it loads (`app/saved_rules.hpp`), before the running game is given up. **The shipped tables
change from version to version**, so another number alone means nothing to a player: every save of yesterday has one. Two things tell more: the key `own-rules`, and
whether the program itself runs with tables that are not its own (it is built with the number of the shipped files, `content::shipped_rule_set`).

| The save | The program | What happens | Why |
|---|---|---|---|
| same `rules-hash`, or none (an import) | any | nothing | the same rules, or nothing to compare |
| another number, no `own-rules` | its own tables | one line in the log | an update; the game goes on with the newer tables, as always. Saves of before the key land here too |
| another number, `own-rules yes` | its own tables | a sentence over the map: goes on with the rules of OpenMOO2, and how to get the own tables back | the player would otherwise play another game without knowing. The next save has no mark, so it is said once |
| another number | the player's own tables | a sentence: goes on with your tables | he started them himself; after the next save the numbers are equal |
| another number and a higher `remake` version | any | a sentence with both versions | a newer program knows rules this one lacks |
| a switch (`option`) this program does not know | any version | a sentence with the names (at most three), once per run | two builds of one version can differ; the switch stays in the save, so a program that knows it finds it again |
| `RULE` with lines the tables have a place for | any | nothing: the game goes on with its own numbers, and the numbers of the rules are compared with them laid over the program's tables | a mod is not needed any more once its game has begun (#158) |
| `RULE` with a place the tables do not have, or a value they do not allow | any | **refused** with a sentence | the game would go on with other rules |
| `overlay`, `mod` without `RULE`, or another `ruleset` than `classic-1.31` | any | **refused**, with the names (at most three of each); the lists of saves show the game's name and "needs other rules" before anybody clicks | the game would go on with other rules, and the next save would forget what it needs |

**How often:** a sentence comes at most once while the program runs (for own tables of the player: one in all; else one for each set of rules), and never again for a game that was saved
since (switches this program does not know stay in the save, so their sentence comes once in each run). Loading never writes, so a game that was refused or told about lies there as before. A run of Classic shows none of the sentences (rule 0), only the log.
The lists of saves look only at what a save needs, not at the number. A replay is still refused with other rules. The sidecar beside an original save has no `own-rules`: its format is that of Classic
and stays as it is.

## Import of an original or community-patch save

1. The file is read with the existing reader (`parse_save`, any 1.31-layout file) and, if present, its sidecar
   (`load_save_with_sidecar`; a stale or broken one is ignored with a warning, as for Classic).
2. `from_original_save` converts: the seven tables are cut out at the 1.31 offsets, the header and the tail become the
   two blobs, the named values are read from the header (stardate as u32 at 0x29, save slot at 0x43, generator state
   at 0x257, description at 0x04 as Latin-1 converted to UTF-8).
3. The rules: a trusted sidecar gives the rule set, overlays, options, rules hash and journal; without one the game
   gets the base rule set `classic-1.31` and no options (that is how the original played it) except what the Remake always
   did ([`rule-options.md`](rule-options.md) "Running games"), the hash is filled in by the program on the next save.
4. The origin is recorded: `origin original-1.31` and `origin-sha256` of the file read. The original file is never
   changed.

**Which saves:** 1.31 and 1.40b23 saves (one layout, verified 2026-12-16, [`../re/formats/save.md`](../re/formats/save.md)
"Version differences"). Saves of the community 1.50 line before 1.50.25 are expected to share the layout
(hypothesis) and then import the same way, recorded as `original-1.31` because the bytes cannot tell them apart. The
1.50.25+ layout is not known (#157, owner decision C4 of 2026-12-15: the 1.50 line is ignored for now, later best
effort); its import becomes an own origin value (`community-1.50.25`) and converter once its layout is decoded.

**In the program (#203, owner decision A6):** `--load` takes either format (by the magic, not the file name).

- **Classic run:** an original save stays an original save (GAM + sidecar as before); the Remake format is written for
  Remake games only. Converting explicitly is `openmoo2-tool save convert SAVE1.GAM GAME.omsave`.
- **Remake run:** an original 1.31/1.40 save is **imported on load**: the game becomes a Remake game (mode Modern),
  `origin original-1.31` and the SHA-256 of the file are recorded, and the first save writes the Remake format. A
  trusted sidecar next to the original (Classic options, or an export of a Remake game) carries its rule set, options and
  journal over; a Classic sidecar gets the switches the Remake always had added, and then the Rules window opens once with a sentence why (#1819).
  **Without a sidecar** the game keeps the 1.31 rules (only what the Remake always did is on) and the
  **Rules window opens once over the map before play continues** (with just these selected; Accept stores the chosen options in the game, they appear in the
  next save's `META`; Back/Escape keeps the 1.31 rules). Closing the program at this window is no answer: nothing is saved, and the original save asks again (#1216). Scripted runs that give `--turns` or `--order` skip the window
  and keep the 1.31 rules.
- **Where the first save goes:** into the player's own save folder (the auto-save folder, or the `--save-to` path),
  as `<stem>.omsave`: a different extension, so the original's `SAVEn.GAM` is never replaced. Reason: the original save
  often lies in the game's install folder (read-only, or updated by a store client), and the player may want to go
  back to it. A Remake save written to a path that holds an original save is refused with a
  message, so `--save-to SAVE1.GAM` cannot destroy it either; a file that is no save at all is kept as `.backup` and written over
  ([`save-games.md`](save-games.md) "Damaged files").
- **Community 1.50 saves:** the layout of 1.50.25 and later is not decoded (owner decision C4: the 1.50 line is
  ignored for now), and the bytes carry no version field. The one sign is the **file size**: every 1.31/1.40 save has
  208,000 bytes. A file of another size is **refused with a message** that names the size and the
  likely cause (the community line) instead of being misread as the 1.31 layout, in both modes ([`save-games.md`](save-games.md) "Saves of another size", #993). Saves
  of the 1.50 line before 1.50.25 with the standard size import like 1.31 saves (hypothesis: same layout; recorded as
  `original-1.31`). A real converter and an own `origin` value follow once the layout is decoded.
- The load lists of the program call the same function, so they import as well.

## Export to the original

`to_original_save` builds a `SaveFile` from a Remake save when it **fits the original's limits**: every one of the
seven tables at layout 1 with the 1.31 record size and slot count, counts within the original's fields (u16), both
blobs present with the header at 0x25D bytes and the tail long enough for the event table, the generator
`lcg-1.31`, no game for more than 8 empires, no turn that waits in a battle (`TURN`), no game of a campaign (`CAMP`) and none that needs a mod. Otherwise the error names the first thing that does not fit ("table ship has 600 slots, the original holds
500"). The file is then the 1.31 bytes: tables at their offsets, the counts before the planet, star, player and ship
tables, the colony count and the named values written into the header, the event table into the tail. A Remake save
imported from an original save and exported unchanged gives the original file **byte for byte** (tested with
synthetic saves and, data-gated, with real ones).

The options, overlays, rules hash and journal go into a sidecar next to the exported file (mode `modern`), so the
remake loads the export as the same Remake game; the original ignores the sidecar and plays with its own rules (as
ADR 0007 says for sidecar saves). Tool: `openmoo2-tool save convert GAME.omsave SAVE1.GAM`.

## In the program

- **Writing:** `app::write_game_save` writes the Remake format when the game's mode is Modern and the original's file
  plus sidecar when it is Classic. The auto-saves of a Remake game are `SAVE10.omsave` and `AUTOSAVE.omsave`;
  `--save-to PATH` writes the format of the game's mode at the path given (a warning when a Remake game goes to a
  `.GAM` name, since the original cannot load it). Writing goes through a temporary file in the same folder that
  replaces the target.
- **Loading:** `load_save_with_sidecar` recognises the format by its magic; a Remake save gives the same `LoadedSave`
  (the state as a `SaveFile`, the settings as a trusted sidecar with mode Modern and the journal) plus its `META`, so
  the session keeps the origin when it saves again. A Remake save whose tables are larger than the simulation can hold
  is refused with that reason: since #163 step 1 the star and planet tables may have more slots than the
  original's (`to_game_save`, at most 255 star slots, [`large-galaxies.md`](large-galaxies.md)), and with the section `ROOM` the
  colony and ship tables; the others keep the 1.31 sizes, except in record layout 2 (9 to 13 empires, above).
- **File extension** `.omsave`; it is game data of the player's own copy (the state comes from the player's data), so
  `.omsave` is in `.gitignore` and in the CI game-data guard.

## Verification

- Unit tests (`tests/save/remake_save_test.cpp`): container round trip, every refusal (magic, versions, checksum,
  critical unknown section, bad lengths, layouts, limits), unknown ancillary sections and keys kept, original save ->
  Remake save -> original save byte-equal, state equal (`to_turn_state` of both), export refusals, the pinned
  compatibility hash and the hand-written 1.0 file.
- Data-gated (`MOO2_SAVE_DIR`): every real save converts to a Remake save and back byte for byte.
- App tests: a Modern game writes and reloads the Remake format (mode, options, journal, origin), Classic keeps the
  original's file and sidecar.
- Fuzzing: `fuzz_remake_save` (`tests/fuzz/remake_save_fuzz.cpp`, seeds from `tests/fuzz/make_remake_save_seeds.py`):
  arbitrary bytes never crash; with the checksum check off as well, so the fuzzer gets past it; an accepted file
  serialises to a file that parses to the same content. `fuzz_links` changes bytes of a game (links and counts),
  `fuzz_lines` reads the lines of `TURN`, `wind`, `note`, `mlog`, `bwai`, `xplr`, `stat`, `nums`, `seat` and `gone`, the sidecar and the small files of
  the program, `fuzz_settings` reads `openmoo2.ini`, `fuzz_png` pictures; seeds from `tests/fuzz/make_reader_seeds.py`. `fuzz_picture` reads the other kinds of own pictures ([`own-pictures.md`](own-pictures.md)).
