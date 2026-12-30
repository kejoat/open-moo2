# Up to 13 empires (issue #434)

Status 2026-12-24: all steps of section 5 are built: a new game of the Remake offers up to 13 empires (section 4.6). Decided by the owner: the Remake allows as many empires as there are races, **up
to 13, each race once**; a custom race takes the place of the race whose picture it uses; **Classic stays at eight**.
This is step 4 of [`large-galaxies.md`](large-galaxies.md) (#163). Offsets are those of
[`../re/formats/save.md`](../re/formats/save.md). *Estimate* marks what was not measured.

**In short:** a game with up to 8 empires keeps today's records, codes and saves, in both modes. Only a Remake game
*started* with 9 to 13 uses a second record layout: the original record unchanged plus an extension at its end. All code
reaches per-empire fields through helpers that take the old path for the empires 0 to 7.

## 1. Where eight empires are built in

### 1.1 Counts of the search

Two throw-away scripts read the 854 tracked files under `src/`. Hits are raw lines; most are not about empires.

| Pattern | Lines | Files | Of these about empires |
|---|---|---|---|
| named constants with the value 8 | 39 | 36 | nearly all (1.2) |
| loops up to 8 | 116 | 45 | about 35 to 40; the rest are 8 weapons, devices, bits, points |
| arrays of 8 | 166 | 92 | about 80 |
| comparisons with 7 or 8 | 605 | 153 | the special owners and "is it an empire" tests (1.5) |
| strides `* 8` | 98 | 46 | about 35, nearly all AI tables |
| masks and shifts | 741 | 230 | about 150, mostly star marks |
| comparisons with owners 9 to 15 | 35 | 22 | nearly all |
| accesses to per-empire arrays of the player record | 841 | 52 | nearly all: `diplomacy.cpp` 285, `diplomacy_ai.cpp` 141, `diplomacy_talk.cpp` 116, `commands_diplomacy.cpp` 42, `diplomacy_player.cpp` 40, `turn_small.cpp` 25 |
| accesses to per-empire masks of the player record | 25 | 14 | about half (+0x58C, +0xE60) |
| accesses to per-empire arrays / masks of the star record | 49 / 154 | 23 / 57 | all / most |

156 loops already run over the number of players and need nothing.

**What the search cannot find** (each kind was seen while reading): a random draw over 8 slots
(`galaxy_generator.cpp:2327`); sizes hidden in products (0xA200, 0x28800, 0x2D000 in `ai_fleets.hpp:42-47`; 0x31 = 1 + 6 x 8);
`owner & 7`, which **silently turns empire 8 into empire 0**; codes such as `attacker + 8`; places for 5, 6 or 7
others on a screen; formulas for picture numbers; texts with a fixed width; fields read past their end into the next
array. So step 1 (section 5) adds checked helpers, and step 11 plays long games with 13 empires under the sanitizers.

### 1.2 Constants

Paths under `src/<module>/src` or `.../include`. Kind: replace by the capacity (13) or the game's own count. Risk low:
a forgotten one shows as a range error or a missing row.

- **sim:** `galaxy.hpp:25`, `economy.hpp:30`, `new_game.hpp:25,27`, `tactical.hpp:41`, `colonies_list_view.hpp:68`, `invaders.hpp:24`, `colony_view.hpp:27-28`, `ai_fleet_misc.cpp:29-30`, `battle_forecast.cpp:19`, `commands_fleet.cpp:42`, `diplomacy_galaxy.cpp:253`, `explore.cpp:13`, `fleet_details.cpp:23`, `score_view.cpp:16`, `ship_window.cpp:21`, `turn_reports.cpp:235`, `turn_small.cpp:69`
- **save:** `save.hpp:35`, `leaders_screen.cpp:41`, `message_queue.cpp:17`, `planets_list.cpp:34`, `player_marks.cpp:13`, `races_screen.cpp:22`, `trip_planner.cpp:21`, `fleet_panel.cpp:27` (9 = eight and the invaders)
- **ui:** `battle_access.cpp:17`, `hotseat_screens.cpp:304`, `map_star_names.cpp:19`, `ship_window.cpp:32`, `tactical_beams.cpp:52`, `tactical_devices.cpp:377`, `tactical_panel.cpp:29,872`, `access.hpp:36`, `fleet_panel_view.hpp:40` (9), `races_screen_view.hpp:18` (7), `council_screen.hpp:37` (6)
- **app, core:** `battle_log.cpp:29-30`, `battle_questions.cpp:53`, `forecast.cpp:25`, `map_notes.hpp:20`, `build_lists.cpp:180`

### 1.3 Record fields (change: an extension of the record, section 2)

| Record | One number per empire | One bit per empire | Risk |
|---|---|---|---|
| star (0x71 bytes) | +0x17 last colony, +0x42 leader, +0x54 ship target (words), +0x67 promised to | +0x2A, +0x33 to +0x36, +0x38, +0x39, +0x3B to +0x41; +0x2B is eight masks of eight bits | **high**: the fields lie side by side, bit 8 is lost without an error |
| player (0xEA9) | about 53 arrays between +0x584 and +0x897, spies +0xE57 | +0x58C new contacts, +0xE60 ignored | **high**: entry 8 of one array is entry 0 of the next |
| player | +0x26 colour 0..7; +0xE71, +0xE72 hold one empire number | | low |
| colony (0x169) | growth +0xB4, +0xC8: ten kinds of people (8 empires, androids, natives) | people words +0x0C: bits 0-3 kind, bits 4-6 home empire | **high**: three bits end at 7, and 8 and 9 are taken |
| ship (0x81) | owner +0x63, builder +0x5D as bytes | | the codes 8 to 14 (1.5) |
| leader, event, message | one empire number as a byte | | low, 13 fits |
| end of the save | "something happened" 8, message shares 3 x 8, | reports done, messages shown, the event empire's mask | medium |

### 1.4 Loops and arrays at run time (change: 13 or the game's own count; strides from the slot count)

- **Economy, people:** `economy.cpp:20,327`, `colony_breakdown.hpp:58`, `colony_panel_view.hpp:62`. Medium.
- **Turn:** `turn.cpp:871,883,936,2260,2489,2771-2773,2886,2909`, `turn.hpp:276`, `turn_small.cpp:252,305,477,521,558,577,601-603`, `turn_small.hpp:71,138`, `movement.hpp:69`, `movement_retreat.cpp:104`, `events.cpp:337,367,462`, `events.hpp:136`, `explore.hpp:21-22`, `espionage.hpp:40`. Medium.
- **AI:** `ai.hpp:38-48,211`, `ai_fleets.hpp:40-54,62,293`, `ai_data.cpp:183,289`, `ai_fleet_data.cpp:361,807-813`, `ai_fleet_misc.cpp:960`; strides in `ai_fleet_colony.cpp:40`, `ai_fleet_data.cpp:151,258,589-626,780,916`, `ai_fleet_defence.cpp:106,140,237,475`, `ai_fleet_misc.cpp:207,291,932`, `ai_fleets.cpp:57-65`, `ai_needs.cpp:71`, `ai_power.cpp:351-416`, `ai_worth.cpp:226`, `ai_buildings.cpp:53`. **High**: a wrong stride still gives a plausible number.
- **Battles:** `battles.hpp:35,119`, `battles.cpp:64-69,832`. Medium.
- **Diplomacy, council, end:** `diplomacy.hpp:310`, `diplomacy_galaxy.hpp:18-19`, `diplomacy_ai.cpp:286,309`, `diplomacy_talk.cpp:908`, `council.hpp:94`, `endgame.hpp:88`, `endgame.cpp:171`, `score_view.cpp:112-114,208`. Medium.
- **New game:** `galaxy_generator.cpp:920-926` (star fields), `:2315-2340,2404`, `:2900` (refuses more than 8), `new_game_start.cpp:412,425`, `new_game_state.cpp:338,466,647`. The banner draw (`new_game_start.cpp:307-347`) **would never end** with more players than banners.
- **What a player may see:** `galaxy.hpp:37-42` with byte masks for seen, gates, known, allies; `player_view.cpp:33,53`. **High**: a lost bit shows or hides foreign things.
- **Save:** `save.hpp:102`, `save.cpp:109-112`, `game_state.cpp:169-224,359`, `fleets.cpp:95`, `message_queue.cpp:73,96`, `player_marks.cpp:116`, `economy_state.cpp:50,108`, `remake_save.cpp:58`, ranges `0..7` of the sections `mlog`, `note`, `bwai`. Medium.
- **App, ui:** `app.hpp:160`, `hotseat.hpp:38`, `new_game.cpp:216`, `scouts.cpp:50,98`, `new_game_screens.cpp:1065-1100`, `star_system_popup.cpp:1027`, `score_screen.cpp:340`, `tactical_panel.cpp:551`. Low.

`owner & 7` and the 3-bit home empire (**high**, silent): `advanced_start.cpp:242,277,317`, `ai_colonies.cpp:363`, `ai_colonise.cpp:134,188-207,254,291-301`, `colony_loss.cpp:383,452-461`, `commands_colonise.cpp:126,245`, `commands_fleet.cpp:91,376`, `economy_production.cpp:171,418`, `economy_turn.cpp:24,179,234`, `movement.cpp:144-149`, `new_game_start.cpp:425`, `turn.cpp:739`, `turn_small.cpp:582,769`, `turn_windows.cpp:55,78`, `events.cpp:210,494`, `info_view.cpp:38`, ui `battle_access.cpp:43`, `tactical_beams.cpp:448`, `colony_boxes.cpp:330`, `galaxy_map.cpp:665`, `map_star_names.cpp:39`; app `battle_questions.cpp:309`.

### 1.5 Owner codes from 8 on (change: named tests and codes, section 2)

- **Ships and battles:** 8 invaders, 9 guardian, 10 to 14 monsters. Tests and small tables in `ai_power.cpp:179-197`, `battles.cpp:454,699-714,929,996,1088`, `colony_attack.cpp:199,319-357`, `movement.cpp:151`, `movement_retreat.cpp:114,148`, `ship_design.cpp:277-974`, `tactical_geometry.cpp:115,548`, `tactical_setup.cpp:177-195,354,388,1057`, `tactical_play.cpp:69,92,1618`, `tactical_end.cpp:223,333`, `player_view.cpp:148,422,516`, `galaxy_map.cpp:133`, `fleet_panel.cpp:243`, `planets_list_screen.cpp:826`; 8 also marks a free ship slot (`ai_fleet_misc.cpp:29,1118`). **High.**
- **People:** 8 androids, 9 natives in `economy.cpp:93,177-203,338,411`, `economy_growth.cpp:40`, `economy_production.cpp:361-418`, `economy_turn.cpp:131,184,280`, `colony_breakdown.cpp:66,132-155`, `colony_loss.cpp:457,958`, `ai_worth.cpp:102`, `ai_buildings.cpp:414,638`, `turn_small.cpp:461,758`, `build_screen_view.cpp:261,294`, `score_view.cpp:52`. **High.**
- **Stars:** the controller +0x37 uses 8 during its scan; the hand-over mark +0x67 is `attacker + 8` (`colony_attack.cpp:523`, cleared by `> 7` in `ai_data.cpp:405`). Medium.

## 2. Data model

**The layout is chosen once, when a game starts, and never changes:** up to 8 empires use layout 1 (always in Classic),
9 to 13 use layout 2 with 13 slots. So a Remake game with 8 empires still exports to the original.

**Layout 2 = the original record + an extension at its end.** Entries 0 to 7 stay at their offsets, entries 8 to 12 and
the mask bits 8 to 12 lie in the extension: 57 bytes per star, 487 per player, 30 per colony. The ship record keeps its size.

```
per_empire(record, field, e):  e < 8 -> field.base + e * field.size          (as today)
                               else  -> field.extension + (e - 8) * field.size
empire_bits(record, field)  -> 16 bits: the old byte, plus the extension byte in layout 2
```

| Other way | Why not |
|---|---|
| widen every array in place | all offsets move; every one of the hundreds of offsets becomes a run-time value |
| new typed records for both modes | cleanest, but rewrites the simulation at once; no small steps |
| layout 2 for every Remake game | two layouts for the same rules; loses the export to the original |

**Speed in Classic:** one comparison per access; the table strides become variables. **Limit (owner, 2026-12-24): all steps together may
cost at most 2 % of the turn time of batch 112**, the last program before step 1; measured directly against it (section 2.5).

**Codes** go through one small per-game description (`EmpireLayout`: slots, first special code, android code, native code):

| Meaning | Layout 1 | Layout 2 |
|---|---|---|
| empires | 0..7 | 0..12 |
| invaders, guardian, monsters | 8, 9, 10..14 | 24, 25, 26..30 (still positive as a signed byte; `code & 15` is the old one) |
| androids, natives in a people word | 8, 9 | 13, 14 (fit the 4 bits; growth arrays get 15 entries) |
| home empire in a people word | bits 4-6 | bits 4-6 and bit 11 (never set in the 6,248 people words of the 136 reference saves, nor in the same games 40 turns later; no code writes it) |
| star promised / handed over | 0..7 / 8..15 | 0..12 / 16..28 |

Code asks `is_empire(owner)`, `is_special(owner)`, `special_kind(owner)`; raw comparisons with 8 disappear, and a check script
keeps them out. **Runtime views** simply grow: arrays to 13, masks to 16 bits. The AI tables take their strides from the slot
count. With 142 stars and 13 empires the four largest need about 3.3 MB (*calculated*), no concern.

One quirk: `events.cpp:210` reads the contact *array* as if it were *bits*. Layout 1 keeps that; layout 2 reads the entry of
the empire, because there the old result would have no meaning.

**Save:**
- Layout 1 writes exactly today's bytes, in the original's format and in the Remake's.
- Layout 2 exists only in the Remake format: record layout version 2 for star, player, colony and ship (the ship for its codes), 13 player slots, and one new critical section (`EMPS`) for the values per empire from the end of the original file. Older programs refuse such a file with a clear message, as the format already demands.
- `SaveLayout` (`save.hpp:183`) gets the player slots and record sizes. Export to the original, and the original's own format, are refused with more than 8 empires, with the reason.
- **Migration:** old files load as layout 1 and stay so; nothing is converted on disk. A function 1 -> 2 (append zeros or "none", translate the codes) exists for the generator and tests: *1 -> 2 -> 1 gives the same bytes*.

### 2.1 What step 1 built

`openmoo2/sim/empire_layout.hpp` holds both layouts (`kLayout8`, `kLayout13`). `layout_of(players)` tells the layout of a
game from the number of records of its player table, so nothing is stored or passed on; the save layer uses
`layout_for_slots(save.players.size())`, the views of the map carry it as `layout`.

| Asked | Instead of |
|---|---|
| `empire(o)`, `special(o)`, `from_guardian(o)`, `from_monsters(o)`, `monster(o)`, `is(SpecialOwner::..., o)`, `special_kind(o)` | comparisons of an owner or side with 7 to 15 |
| `special_index(o)`, `monster_kind(o)` | `owner - 8`, `owner - 10` in masks and tables |
| `people_of_empire(k)`, `android()`, `native()`, `people_kinds()`, `home_of(word)`, `home_bits(e)` | 8, 9, 10 and the bits 4 to 6 in people words |
| `handed_over(e)`, `is_handed_over(mark)` | `attacker + 8`, `> 7` at star +0x67 |
| `bit(e)` | `1 << (owner & 7)` |
| `empire_entry(array, e)` | `array[p & 7]` |
| `empire_colour(value)` | `colour & 7` |

A number outside the empires is written to the log as an error, with the number, the limit and the place in the code (the
first 50 of a run). It then has no bit and an empty entry of its own, so nothing outside an array is touched;
before, `& 7` gave it the bit and the entry of another empire. `scripts/ci/check_empire_codes.py` (CI) refuses new
raw numbers in `src/sim`, `src/save` and `src/app`.

Measured in Classic (CPU cycles per turn, 30 runs of 300 turns on two saves, before and after): median +0.9 % and +0.4 %, with
quartiles 2 to 5 % around the median. 136 saves played 40 turns gave the same bytes in both modes.

**Left for later steps on purpose:**
`1 << player` on star masks (step 2); fields read with `field + owner` (steps 2 and 3); the drawing code in `src/ui`,
which still compares owners with 8 to 14 (step 10), and the owner codes of the guards that the generator lists (step 8).

### 2.2 What steps 2 to 4 built

`openmoo2/sim/empire_fields.hpp` lists every field with an entry or a bit per empire: 4 arrays, 14 masks and the array of
masks of the star, 65 arrays and 2 masks of the player, 4 arrays of the colony (growth and its rest per kind of people; food
and industry used up per empire, +0x104 and +0x10C). The places in the extension follow from the order of the lists. Only a
record for 13 empires has another size, so the size of a table's records tells its layout.

| Asked | Instead of |
|---|---|
| `table.u8_of(record, array, e)`, also `i8`, `u16`, `i16`, `u32` and `w8_of` ... | `u8(record, array + e)`, `i16(record, array + 2 * e)` |
| `table.mask(record, field)`, `mask_has(record, field, e)`, `set_mask`, `add_to_mask`, `remove_from_mask` | `u8(record, field)` and shifts |
| `table.star_mask_of(star, e)`, `set_star_mask_of` | `u8(star, 0x2B + e)` |
| `empire_u8(raw, array, e)`, `empire_u16`, `empire_mask`, `empire_mask_has`, `set_empire_u8`, `set_empire_mask` | the same for the records of a save |

- In a record of the original's size every access is the original's plain offset, also for a number that is no empire (the
  original then reads the neighbouring field). In a wide record such a number has no place: the access is written to the log
  as an error, reads 0 and writes nothing.
- The quirk of the contact bytes read as bits (above) stays in layout 1 only. Another one stays in both, because it does not
  ask for an empire: the ships of a side that is no empire count as at home when a bit of the byte *after* the mask of the
  colonies is set.
- The places that still cut a home empire to three bits or named the androids and natives by 8 and 9 ask the layout now.
- `check_empire_codes.py` reads the lists and refuses a plain offset of such a field in `src/sim` and `src/save`. It
  knows short names of a table (`auto& st = s_.stars`), but does not see offsets that come from a loop or a parameter.
  A throw-away build that reported every plain access while it ran found the rest: the masks in the tables of the
  computer players' fleets, the spies called home, the treaties of an empire that is out. Played: 136 saves over 40
  turns in both modes, the unit tests and the comparison of the rules with the original.

**Checked:** each empire 0 to 12 writes only its own bytes and bits, in every field; all generated economy cases give
the same in wide records, three turns long; colonies of an empire 12 with foreign people, androids and natives give
what those of an empire 0 give; 136 saves played 40 turns give the same bytes in both modes; turn time in Classic:
median +1.8 %, +1.4 % and -0.8 % CPU cycles against the program before step 1 (30 runs of 300 turns on three saves;
the quartiles lie 1 to 19 % around the median).

**Left for later steps on purpose:** the generator's own star fields (8), and a record table of the right size when a game
starts or is loaded (7).

### 2.3 What step 5 built

`openmoo2/sim/ai_rows.hpp` (`AiRows`) is the only place that knows how long a row of the computer players' tables is. The
tables (`AiData`, `AiFleetData`) carry one as `rows`; `size_for(stars, planets, empires)` sizes them from the game's layout.

| Asked | Table |
|---|---|
| `at(row, e)` | [ship, star, planet or pair of stars][empire]: strengths, worth, threat, sighting; `turns_at(a, b, e)`, `stop_at(a, b, e)` for the travel tables |
| `turn(star, e, t)`, `foe_turn(star, e, foe, t)` | ships on the way; strength at a star and within reach |
| `star(s)`, `counter(s, e, k)` | the record per star: 1 + 6 bytes per empire (0x31 with 8). The assignment of leaders reads it too, which the plan did not know |
| `info(e, offset)`, `known(other)`, `strength(foe)` | the record per empire: the original's 0x3A bytes, then 5 bytes for each empire from 8 on |
| `AiNeeds::ships(e)`, `strength(e)`, `spies(e)` ... | the needs table: the original's addresses for the empires 0 to 7, a block of 76 bytes behind it for each other one |

- The range masks (`range`, `range_ext`) have 16 bits.
- **Masks of all sides:** `EmpireLayout::side_index(owner)` is the bit and the place in an array per side: the empires, then
  invaders, guardian, monsters. With 8 empires it is the owner code. With 13 that makes 20 bits, so `presence.needs` and the
  threats of the defence planner have 32 bits, not 16.
- `check_empire_codes.py` refuses the row lengths of 8 empires and masks cut to 8 bits in `ai*`, `leaders_ai` and
  `battles`. It finds 59 lines in the code before this step; arrays of 8 and offsets from a named constant it does not see.

**Checked (2026-12-24):** the 30 generated cases of the computer players give the same in records for 13 empires, value by value in
every table, then after the needs, the colony planners and the fleet planners, with the same random numbers; with the
last empire as number 12 every table of the data pass but the ratings (they count empires that are out) holds the same
values at its new place. The 126 touched comparison groups with the original: 419 tests equal. 136 saves played 40 turns
give the same bytes in both modes. Turn time in Classic: median -0.1 % and -0.7 % CPU cycles (30 runs of 300 turns
on two saves; the quartiles lie 3 to 18 % around the median); the largest Remake galaxy: about 10 ms a turn before and after, 320 ms
with ranges over the whole map (three rounds of 40 turns, medians -2 to +1 %, up to 4 % for one round).

This test also found two places outside the tables that still cut a mask of empires to 8 bits: the held zones in `movement.cpp`
and the colony mark of a star that changes hands at an empire's end in `endgame.cpp`. Both are repaired; the check script now refuses such cuts, except in the
files whose masks steps 6 and 7 widen.

### 2.4 What step 6 built

`empire_layout.hpp` has two types for what the program keeps per empire while it runs; both have room for the most
empires, and every loop over them ends at the game's own number.

| Asked | Instead of |
|---|---|
| `PerEmpire<T>`, `for_each_empire(value)` | arrays of 8: colonies, relocation and promises of a map star, war targets, event weights, spies' values, presence at a star, hand-over marks, quotas, the hot seat's drawers and logs, the map notes |
| `EmpireMask` (16 bits), `all_empires()` | bytes: who explored a star, its gates, whom an empire knows, its allies, whose reports are done |
| `side_place(o)`, `side_slot(o)` | an owner code as the index of a battle's values per side (plans, end of turn, ordnance, fighters' weapons) |
| `find_mark(mark, e)`, `is_find`, `finder`, `find_kind` | `50 + 10 x find + empire` at star +0x28 |

- **A find would have been told to the wrong empire:** the mark of a find is ten apart per kind, so empire 12 with the
  first kind (50 + 12) looks like empire 2 with the second (60 + 2). With 13 empires the marks lie 15 apart (50 to 122). The
  plan did not know this field.
- **What a player may see** goes through the same functions for every number: the map view with its fleets, gates, shares
  and promises, the fleet panel (a foreign warship shows its class only, also one of empire 8 to 12), the star box, the
  reports of the turn and who has read them, the warning of the invaders, the information screen, the attack forecast, the
  scouts' idea of danger, the message log and map notes of each human of a hot seat. An empire's race names are a list as
  long as the game's empires, because the numbers behind it are androids and natives.
- The original reads behind the table of the fighters' bombs when the guardian or a monster shoots, and gets the beam
  weapons of the first empires. Both layouts keep that, so a battle gives the same in both.
- The text form of a battle writes the original's number of values unless its player table has wide records.
- An order names an empire up to 12; a game with eight refuses 8 to 12 as "not one of this game".
- `check_empire_codes.py` reads `src/app` too and refuses arrays of 8, loops to 8 over an empire, constants with a number of
  empires, `kLayout8` by name and masks cut to a byte. In the code before this step it finds 83 lines.
- It reads `src/ui` and `src/render` as well and refuses an empire compared with a constant from 7 to 15 (#788: the colonies list
  and the score took the people of the empires 8 and 9 for androids and natives by such constants). Arrays of eight are allowed
  in these two folders: a letter has eight colours, and the eight old empire colours have tables that `EmpireInk` reads.

**Checked (2026-12-24):** the tests of `wide_sight_test.cpp` and `wide_turn_test.cpp`: 40 generated maps, each seen by eight
empires in both layouts, with the last one as number 12; the small turn steps and the battle search on the 30 generated games, with
the same numbers and with the last empire as 12 (the two steps that begin with the empire of the date only with the same
numbers), every colony, player, star and ship and the random numbers equal. 136 saves
played 40 turns give the same bytes in both modes. The 128 touched
comparison groups with the original: 426 tests equal, none failed, 3 did not run. Turn time in Classic (CPU cycles, 300 turns a run): median +1.3 % and +1.4 % in a first measurement (30 runs), +0.8 %, +0.7 % and
+1.4 % in a second (40 runs, three saves); the old program against itself +0.3 % and -0.2 %. So the
target of 1 % is missed in three of five values. A build that counts per step of the turn was 0.3 % faster in all; there the steps
changed here cost at most 0.02 % more each, and the largest difference (+0.3 %) lies in the colony planners (step 13), whose
code did not change: probably the place of the code in the program (*hypothesis*).

**Left for later steps on purpose:** the bytes behind the ship table of a save have 8 entries and bits per empire
(`kTailEmpires`: who has read the reports, the news and the messages, the message shares, "something happened"); they and
the ranges of the sections come with the save (7). The generator (8), the colours and picture numbers (9), the
comparisons of owners in the drawing code of `src/ui` and the command line's `--report` and `--audience` (10).

### 2.5 What step 7 built

A game for more than 8 empires can be kept in memory, saved, loaded and played; only tests make one so far.

| Part | What |
|---|---|
| `save::RecordBytes` (`raw` of a star, player or colony) | the original's bytes, or those and the extension; `size()` tells which |
| `SaveLayout::wide` | 13 player slots, the wide record sizes, and at the very end of the image `SaveFile::wide_tail` |
| `wide_tail` (`src/save/src/tail_values.hpp`) | what the end of the original's file has no place for: the bits and entries of the empires 8 to 12 for "reports read", "messages read", "news read", "something happened" and the message shares; 63 more messages and 32 more spy reports |
| `widen_save`, `narrow_save` (`openmoo2/save/wide_save.hpp`) | layout 1 -> 2 -> 1, the same bytes. New places are empty (0; "none" for the leader, the target of new ships and the promise at a star). The generator (step 8) can start from it |
| Remake format | [`remake-save.md`](remake-save.md): record layout 2, section `EMPS` |
| recording of a game | begins with `RPL2` instead of `RPL1`; otherwise the same (`RPL3` with more colony and ship records, [`replay.md`](replay.md)) |

- **The lists shared by the empires grow in proportion** (section 3): 163 messages instead of 100, 82 spy reports instead of 50.
- **Who refuses such a game**, always before anything of the running game changes: Classic, in English and German (loading; it also
  never writes one); the export (`openmoo2-tool save convert`) and the original's format, with the reason; an older
  program: the ones of steps 5 and 6 were tried and say that the record layout is newer and that OpenMOO2 has to be updated. From now on a file of a later
  program is named as such in the lists too, in both languages, and no longer as damaged.
- **A quirk stays behind:** attacks of the invaders and monsters write "points taken" of the owners 8 to 14 behind the array
  +0x6FF of the original's player record (into +0x70F to +0x71C, so also into the turns of a war against the empires 0 to 5). In a
  wide record these owners have no place, and nothing is written.
- **Found by playing:** the computer players' spies had a list of eight weights. With more empires it wrote behind the list, and the same
  game came out differently from run to run. Repaired; the check script refuses such lists now. And a battle against monsters or invaders could not open, because
  its pictures were found by the numbers 8 to 14: the battle screen, its panel, windows and explosions ask the layout now (from step 10).

**Checked (2026-12-24):** four saves of battles, played further with the player's data (group `wide-game`): the same game in both
records is equal byte for byte after each of 40 turns (but for the quirk above and the message list, which is longer); filled up to 13 empires, 40 turns played through
equal the same turns with saving and loading after every fifth; the battle or question of each with the second empire as
number 12, saved and left at every question, ends like the one played through; two humans, one of them empire 12, change places, and the save
keeps the log of each. Without the player's data: 40 turns in both records, 60 turns of war of 13 empires with saving and loading in between, 660 damaged
files, also under the sanitizers. 136 real saves go into the wide records and back with the same bytes. Games for 8 empires: 136 saves
played 40 turns are equal in both modes to the program before this step (272 of 272); the 128 touched comparison groups with the original are equal.

**Turn time in Classic against batch 112:** the limit is 2 % for all steps together. Measured (release builds, CPU
cycles, 300 turns a run, five saves, 40 rounds each, the programs one right after the other in every round): **+1.1 %**, the median of the
200 ratios (95 % range +0.3 to +1.6 %); the old program against itself gives +0.8 % (+0.1 to +1.4 %), so most of it is not told
from noise, because other work ran on the PC. Per save -0.9 to +1.8 %.
This is without the automatic save, which was measured apart: since #556 it reads the old file of its place first, to see
whether it belongs to another game. With it, the time per turn is 15 % above batch 112, in the main without this step too (+14.7 %). That time comes from
#556 and not from these steps; before #556 the total with the automatic save was +1.1 to +1.3 % (25 runs on each of the five saves).

**Left for later steps on purpose:** the generator (8), the colours and picture numbers (9), the comparisons of owners in the
other drawing code (map, fleet panel, lists, star box, ship window) and `--report` / `--audience` (10).

### 2.6 What step 8 built

A new game with 9 to 13 empires starts, in the Remake only: `sim::NewGameSettings::players` goes up to `kMostPlayers`. The windows
offer them since step 11 (section 4.6); a headless run also gets such a game with `--empires N`.

| Part | What |
|---|---|
| Races | the original's draw: again until a free race comes. With 13 of 13 it still ends, because before the last empire at most 12 are taken. A custom race stands in the place of the race whose picture it uses, so that race is taken |
| Banners | numbers 0 to 12 (`banner_count(players)`), drawn as in the original: the next free one upwards. Up to 8 empires the rule table's eight. The pictures and colours of the numbers 8 to 12 come with step 9; until then they show one of the eight |
| Homes | the original's formula and its minimum: 4.1 parsecs (15,000 squared units, 4.08). After 50 maps without room the generator ends with `kNoPlaceForHomes`, and the program says so in English and German over the screen the player is on (about 10 ms for 50 small maps). A map on which a home gets no neighbour or no food world counts as one without room; with up to 8 empires that stays an error |
| Guards | the generator lists guardian and monsters with the codes of the game's layout (25, 26 to 30); the kinds are drawn as before |
| Advanced start | the order in which the empires pick planets has 13 places instead of 8. In a galaxy with too few stars per empire nobody gets one more planet (the original would divide by zero) |
| Start state | built in the wide records at once, not widened afterwards: black holes count as visited by all 13, the message list is shared as at every turn, unused empires are empty |
| Refused | Classic with more than 8 empires, in English and German, before any file is read; a rule table with fewer races (or, up to 8 empires, fewer banners) than empires, which would draw for ever |

**How many empires a galaxy holds** is `sim::most_empires(size, options)`, for the window of step 11. A number counts as held when
every one of 1000 seeds gives a map within 50 tries.

| Size | Stars as in the original | 1.5 times | twice | 3 times |
|---|---|---|---|---|
| small | **8** (9 would fit; decided in S59: the smallest stays at eight) | 13 | 13 | 13 |
| medium | 13 | 13 | 13 | 13 |
| medium, stars on the small map ("cluster") | **11** | 13 | 13 | 13 |
| large, huge (also "cluster") | 13 | 13 | 13 | 13 |

**Other numbers of stars** (#1693, 2026-12-27, 1500 seeds each): half the stars 3, 7, 10 and 13 empires (small to huge), three quarters 6, 10, 13 and 13, one and a quarter times 10 in the
smallest galaxy, else 13; the same with the stars on the next smaller map. That is at least 2.5 stars for each, and every seed gave a map. With fewer stars than the original's a wide shape counts as the largest number of stars
in the table that it reaches (half the stars at 16:9 as half, at 21:9 as three quarters, at 32:9 as 1.5 times).

A wide galaxy (#1430; measured again for #1683) with the usual number of stars or more holds 13 in every size, also the small one with 29 stars and the medium one on the small map; the wide shapes of before hold what the table says. Homes set closer together would let 13 into every galaxy, but only 2.9 parsecs apart; the number does not rise with that setting.

**Measured (2026-12-24, with the player's data):** 1000 seeds for each size, number of stars, shape or mixture of settings and number of empires (640,000 new
games; all ages, difficulties and start levels). Every race and banner at most once in all of them; no two homes nearer than 4.08 parsecs but with the
setting "closer". Every galaxy and number not listed gave a map for all seeds, at least 95 % of them at the first try. The wide shape, and all other settings at their least or their most, give the same picture; with "closer" only the small galaxy is tight (13 empires: 257 at the first try, 26 tries at most).

| Galaxy | Empires | Seeds with a map | At the first try | Tries, mean (most) | Nearest home, smallest and mean (parsecs) | Colonies per empire, advanced start included |
|---|---|---|---|---|---|---|
| small (20 stars) | 9 | 1000 | 323 | 3.0 (15) | 4.1 / 4.7 | 1.3 |
| small | 10 | 906 | 50 | 16.4 (50) | 4.1 / 4.5 | 1.0 |
| small | 11 | 106 | 1 | 24.4 (50) | 4.1 / 4.4 | 1.0 |
| small | 12, 13 | 0 | 0 | | | |
| small, 1.5 times the stars (30) | 11 | 1000 | 925 | 1.1 (3) | 4.1 / 4.8 | 1.3 |
| small, 1.5 times | 12 | 1000 | 621 | 1.6 (7) | 4.1 / 4.7 | 1.3 |
| small, 1.5 times | 13 | 1000 | 237 | 4.6 (27; 45 with every other setting at its least) | 4.1 / 4.6 | 1.3 |
| small, twice (40) | 13 | 1000 | 998 | 1.0 (2) | 4.1 / 4.9 | 1.3 |
| medium (36) | 13 | 1000 | 999 | 1.0 (2) | 4.1 / 5.0 | 1.3 |
| medium on the small map | 10 | 1000 | 736 | 1.4 (7) | 4.1 / 4.5 | 1.3 |
| medium on the small map | 11 | 1000 | 260 | 3.9 (25; wide 29) | 4.1 / 4.5 | 1.3 |
| medium on the small map | 12 | 715 | 33 | 19.1 (50) | 4.1 / 4.4 | 1.3 |
| medium on the small map | 13 | 35 | 1 | 23.3 (50) | 4.1 / 4.3 | 1.5 |
| large (54) | 13 | 1000 | 1000 | 1.0 (1) | 5.7 / 6.8 | 1.3 |
| huge (71) | 13 | 1000 | 1000 | 1.0 (1) | 9.8 / 11.8 | 1.7 |

This replaces the estimate of section 3, which looked at single maps and stopped at the choice of the homes. The measurement is the hidden test
`[.empires-held]`; it fails when a number of the table is not held any more.

**Checked (2026-12-24):**
- **Up to 8 empires nothing changed:** 4200 new games of all sizes, 2 to 8 empires, all start levels, difficulties and five sets of rule options (the original's and
  the Remake's) have the same random draws and the same save, byte for byte, as with the program of batch 125 (hidden test `[.new-game-digest]`).
- 9 to 13 empires with the player's data (group `wide-game`): six new games, all start levels and difficulties, both kinds of battles, 40 turns each played
  through and with saving and loading after every fifth: equal after every turn, no error. The same without the player's data, and the start state of 30 games field by field.
- The program itself, headless: a new game with 13 empires from the menu, and the refusal of a small galaxy, in English and German.

## 3. Rules to choose (all decided on 2026-12-23: S59, S60, S62)

| Rule | Facts | Recommendation |
|---|---|---|
| Starting distance | measured with the project's model of the generator, see below | keep the formula and its minimum of 4.1 parsecs; the window offers only as many empires as the galaxy holds and says why (question 1, decided: S59) |
| No place found | the original makes a new galaxy, without a limit | layout 2: after 50 tries a clear message instead of a hang |
| Races | the draw repeats until a free race comes, which still ends with 13 of 13 | keep it; a custom race marks its picture's race as taken, as in hot seat |
| Banners | 8 colours for 13 empires | 13 colours (section 4) |
| Council | from turn 25 every 25 turns; votes by population; two thirds elect; two candidates | same rules; up to 11 voters instead of 6, in two rounds in the chamber (question 2, decided: S60) |
| Meeting others | contact by range; each contact opens an audience | same rule. The list planned for more than two new contacts in one turn is not built: each contact is an event of its own |
| Treaties, spies | every empire deals with every other: 156 instead of 56 directions | same rules; the list of spy reports (50) and the message shares (100 for all) grow in proportion |
| Difficulty | bonuses per computer player, no dependence on their number | unchanged; more neighbours are harder early and leave more victims later: say so in the help text |
| Colonies, ships | 250 and 500 slots for all: 19 colonies per empire instead of 31 | a game with more than eight empires has 2000 ship slots and a colony slot per planet (step 3 of `large-galaxies.md`, #1382) |
| Turn time | tables per pair of empires grow 2.6 times, work per empire 1.6 times (*calculated*) | target: at most 3 times today's turn with 8 empires on the same map; measure in step 5, not at the end |

Maps on which enough homes were found with the original's distance rule (100 seeds each, single maps, before step 8; what the program does now: section 2.6):

| Size (stars) | 8 empires | 10 empires | 13 empires | mean distance reached for 8 / 13, in parsecs |
|---|---|---|---|---|
| small (20) | 79 % | 8 % | **0 %** | 4.1 / - |
| medium (36) | 100 % | 100 % | 99 % | 5.4 / 4.1 |
| large (54) | 100 % | 100 % | 100 % | 8.6 / 5.7 |
| huge (71) | 100 % | 100 % | 100 % | 15.8 / 10.8 |
| small, 1.5 times the stars (30; 60 seeds) | 100 % | 100 % | 18 % | 4.1 / 4.1 |
| small, twice the stars (40; 60 seeds) | 100 % | 100 % | 100 % | 5.2 / 4.1 |

The model stops at the choice of homes; the later repair of a home's neighbourhood (a planet within 4, food within 6
parsecs of every home) can still reject a map. A small galaxy also has fewer than two stars per empire with 13.

## 4. Pictures

### 4.1 Five more colours

The player's data has every coloured picture eight times: fleet icons (`galaxy_map.cpp:448`), ships (50 per colour, `fleet_panel.cpp:20`, `fleets_screen.cpp:32`, `refit_popup.cpp:24`, `ship_design_screen.cpp:30`), battle ships (45 per colour, `tactical_screen.cpp:362`), banners per race and colour (`new_game_screens.cpp:1066`, `hotseat_screens.cpp:304`), and about ten small tables of palette entries (`map_star_names.hpp:18`, `fleets_panel.cpp:28`, `leaders_screen.cpp:59`, `star_system_popup.cpp:93`, `colony_panel.cpp:39`, `info_draw.hpp:26`, `races_screen.cpp:77`, `report_screen.cpp:35`, `ground_screen.cpp:41,51`, `planets_list_screen.cpp:480`).

**Way:** at run time take the pictures of one existing colour and replace the entries of that colour's ramp, dark to light, by a ramp of the new colour. Nothing is added to the repository and nothing is written to disk. The ramp is found in the data itself: pixels that differ between two colour versions of one picture are the ramp. Where a picture carries its own palette part (ships), that part gets the new ramp; elsewhere the nearest entries of the screen's palette serve.

How near the palettes come (largest error in four shades, 0 = exact, scale 0 to 63; above about 12 the colour looks different):

| Colour | map | colony | battle | fleets | new game |
|---|---|---|---|---|---|
| cream white | 5 | 4 | 10 | 5 | 16 |
| dark blue | 4 | 11 | 4 | 4 | 14 |
| dark red | 3 | 5 | 10 | 3 | 5 |
| pink | 10 | 11 | 11 | 10 | 18 |
| olive | 11 | 8 | 12 | 11 | 14 |
| turquoise | 26 | 17 | 25 | 26 | 35 |

**Decided (S62, 2026-12-23): only new colours, no signs that show by themselves.** They are chosen by measurement, not from the list above by eye: the largest smallest distance to the eight old ones and to each other, in a perceptual colour space, also calculated for the common kinds of colour blindness, with enough brightness against the dark map. The candidates above are the start; dark red and dark blue are near red and blue and must win against others or go. The new-game palette has 129 black entries, where exact ramps may fit after a check that no picture uses them. The optional shapes of [`accessibility.md`](accessibility.md) get five more (#463). The owner sees pictures of all 13 colours first. **Measured on 2026-12-23:** four sets, their numbers and the palette entries they need stand in [`accessibility.md`](accessibility.md) "Colours of the empires 9 to 13". **Decided (S71): set a**, kept as a table in `ui/empire_colours.hpp`. Built in step 9, section 4.3.

### 4.2 Screens

| Screen | Today | With 13 |
|---|---|---|
| Race relations | 7 panels | pages of 7, below |
| Council | 6 seats, a head picture per race and seat | rounds of 6 voters, below |
| New game: number (built, 4.5) | pictures for 2 to 8 | 9 to 13: a stone number put together from the others, and the number as text; the arrows come with step 11 |
| New game: banner (built, 4.5) | 2 rows of 4 | 3 rows: 5, 4, 4, smaller spacing |
| Hot seat: who is next (built, 4.5) | row 36 high, at most 10 rows fit 480 | above 10 humans rows of 33, 30 or 27, the same banners and font |
| Hot seat: box of humans (built, 4.5) | the numbers 1 to 8, 9 apart | two columns of 7 and 6 |
| Information: curves | names 3 x 3 | names in 5 columns of 3 in a smaller font; a click lights one curve |
| Information: statistics | cards by pages | more pages, no change |
| Race report, audience (built, 4.5) | lists of names | the report's list scrolls above 8 names; the audience's longest list (11 names) fits on its page |
| Score (built, 4.5) | up to 8 defeated, 44 apart | one row; at 640 columns the pictures overlap like cards. Two rows of 6 have no room at 480 rows |
| Star box, gates (built, 4.5) | owners as text | the text wraps, as it did; the fleets' icons stand closer |
| Lists, map, battle | colours only | the new colours; a battle has two sides, no change |

Race relations (12 others; the arrows appear only when there are more than 7):

```
+----------+----------------------+----------+
| race 1   |  treaties, spies     | race 5   |
| race 2   |                      | race 6   |
| race 3   |                      | race 7   |
| race 4   |                      |          |
+----------+--- < page 1 of 2 > --+----------+
```

Council (11 voters; the tally stays in sight over both rounds):

```
round 1:  [1] [2] [3] [4] [5] [6]      round 2:  [7] [8] [9] [10] [11] [ ]
          candidate A  41 : 28 candidate B       candidate A  63 : 51 candidate B
```

### 4.3 What step 9 built

One place makes the picture of an empire's colour: `ui/empire_look.*` (#616).

- **Colours 0 to 7** are the player's own pictures and palette entries, untouched. A palette is only changed for a game (map) or a view (other
  screens) that has a new colour, so nothing changes with up to eight empires and in Classic.
- **Colours 8 to 12** take the picture or the text of the green empire and replace its ramp, in memory only: same steps darker and lighter, grey
  stays grey, a shine becomes a paler tone (`EmpireInk`, computed in OKLab). The entry of the palette nearest to each shade is found by
  calculation; one that looks like an old empire's colour is passed over.
- **Exact tones:** each screen has palette entries that no picture, pointer or text of it uses (`EmpireScreen::spare`); they get the five colours and
  some darker shades. A test looks for them in all pictures of the screens again.
- **Ships** have drawings of their own per colour. A new colour uses those of the old one farthest from it (cyan red's, lime purple's, lilac
  yellow's, salmon green's, cream blue's) with a ramp of its own and plain grey metal. A battle has a palette part per side: exact.
- **Picture numbers:** in a field that can also mean a monster, nobody or a black hole (8 to 14) the colours 8 to 12 are 16 to 20
  (`sim::colour_picture`, `sim::picture_colour`): fleet icons, small star maps, ship pictures, battle ships, the dots of the system pickers.
- **Shapes** of `access_signs` for all 13.

| Screen | Exact | Nearest tone (CIEDE2000 from the wanted one) | Smallest distance of a new colour to any other: normal, red weak, green weak, blue-yellow | The old eight among themselves |
|---|---|---|---|---|
| map with its boxes, fleets, leaders | all | | 21 / 12 / 13 / 12 | 14 / 6 / 4 / 9 |
| planets list | all | | 21 / 9 / 14 / 12 | 13 / 5 / 1 / 10 |
| colonies list (stars) | all | | 17 / 5 / 11 / 4 | 18 / 1 / 4 / 7 |
| colony screen, texts of the ground battle | lime, cream | cyan 5, lilac 8, salmon 7 | 12 / 12 / 9 / 7 | 16 / 2 / 4 / 14 |
| races, report (portrait frame) | all | | 19 / **0** / 5 / 9 | 18 / 5 / 7 / 13 |
| information | all | | 19 / 12 / 11 / 12 | 14 / 2 / 3 / 14 |
| audience (first room) | all | | 21 / 12 / 10 / 8 | 13 / 1 / 2 / 14 |
| players at one computer | all | | 21 / 11 / 13 / 12 | 14 / 6 / 1 / 9 |

Two things are weaker: for red-weak eyes lime and the bright yellow of the races and report screens are one colour (the portrait and the name stand in the
frame, and the shapes help), and the colony screen has room for two exact tones only.

What it costs, in games with new colours only: the planets of a star box share 51 instead of 64 colours; on the planets list the old empires' text uses the
third shade of its ramp for the second in rows that cannot be reached.

| Place | State |
|---|---|
| galaxy map: names, shared names, line of a promise, eta, overlays, fleet icons, small banners of finished turns, note between turns, replay | done |
| star box: flags, brackets, ship icons and their texts, gates; monster's demand | done |
| fleet box, fleets, leaders, ship window, ship design, refit, build and colony screen (small ships) | done |
| planets list, colonies list, colony screen's system panel, ground battle | done |
| battle: ships, stacks, colony on the radar, portraits, shapes; origin of the beams | done |
| races, report, audience and its system pickers, information (names, curves, cards) | done |
| next player, hand-over | done; more than ten rows: 4.5 |
| new game: choice of the banner | pictures ready (`kBannerEmpires`), the window for 13: 4.5, its choice: step 11 |
| council, score, news, turn summary, message log | not concerned: no empire colour |

**Checked (2026-12-24):** `tests/ui/empire_look_test.cpp` (old colours unchanged, the spare entries in all pictures, distances on every screen); sheets of every
kind of picture with all 13 colours and as seen with the kinds of colour blindness (hidden test `[empire-sheets]`), and the program with a game
of 13 empires, looked at.

### 4.4 What step 10 built: race relations, council, information (#631)

All of it shows only where the original has no place left, so nothing changes with up to eight empires and in Classic (there no list
gets longer than the original's). Our own words are in English and German, by the language of the player's data.

| Screen | What |
|---|---|
| Race relations | `RacesView::rows` holds every listed empire. From the eighth on: pages of seven, with "page 1 of 2" between two arrow buttons on the empty plate above AUDIENCE and REPORT. The buttons are put together in memory from the place of the REPORT button: narrower, its word wiped, an arrow in the colour of the word, pressed with the orange of the pressed word, grey where no page follows. Click, wheel, Page up / Page down, left / right. A chosen action stays chosen when the page turns, so the empire can be picked on either page |
| Council (S60) | `council_round`: the voters take the six seats in list order, most votes first as in the original; each race has its head for every seat. A line under the total says "round 1 of 2"; the count goes on over both rounds. The candidates, the human and the result follow the last round. The human votes after everybody else, so with more than six voters he sits in the last round (`council_view`). The congratulations of the ceremony go through both rounds too: 12 figures at most, 14 texts |
| Information: curves | from ten empires on the names stand in four or five columns of three, in the small font at 640 columns and in the usual one from 854 on; a name too long for its column gets smaller letters, then it is cut. With more than eight empires a click on a name lights its curve: thick and in its colour, all others in the green of the page, a frame around the name. A second click, or the arrow keys past the last one, shows all alike again. A green frame under the pointer shows that a name can be clicked |
| Information: statistics | MORE goes through all pages (four cards at 640 columns, up to eight in a wide window) and "page 1 of 4" stands beside it; also wheel and Page up / Page down. After the last empire no empty cards follow when all 13 are known |

A right click on the line with the page opens no help: the player's texts have none for it.

**Checked:** `tests/ui/many_empires_screens_test.cpp`, `council_view_test.cpp`; the program with a played game of 13 empires at 640x480, 854x480,
1280x600 and 1280x720 in English and German, with the shapes of #463; the ceremony with 11 voters drawn from a made-up meeting.

### 4.5 What step 10 built: the small screens

Issue #632. The other half of step 10 (race relations, council, information) is #631. Up to eight empires, and so in Classic, every pixel stays.

| Screen | With 9 to 13 | Where |
|---|---|---|
| Number of players | nine = the six upside down; one = the upright of the four; nought = arch and foot of the eight with longer sides; the others as they are. They stand before the landscape of the eight | `make_player_number` in `ui/more_empires_art.*` |
| Banner window | 556x408 pixels, put together from the title, the outer frame and the pipes round one opening of the player's window; a grille of the strip between two openings beside the shorter rows. The banners keep their size. With `access_signs` the name stands in the notch of the banner | `make_many_banners_panel`, `banner_at_place` |
| Box of humans | the numbers in columns of 7 and 6 | `hotseat_screens.cpp` |
| Next player | lines of 36 rows up to ten humans; more: the largest of 33, 30, 27 that fits (whole periods of the stripes). A window with 600 rows shows 13 with 36. Banners and font keep their size | `NextPlayerScreen::pitch` |
| Race report | more than 8 allies and enemies together: a list in the smaller font, 12 lines at 480 rows. Wheel over the left side, arrow keys, or the two arrows, which are there only when lines are out of sight | `ReportArt::relations`, `scroll_relations` |
| Audience | nothing to do: at most 11 empires to name, the page of the original's lists holds 11 | |
| Score | the pictures fill the line. From 854 columns on they stand side by side, at 640 they overlap: date, face and the start of the name stay free | `ScorePlaces::eliminated_x` |
| Star box | the icons of the fleets stand closer when they would run into the gates; each answers where it is not covered. The texts of the gates wrap at the width of their label, 14 lines at most | `fit_ship_strip` |

Banners of finished turns in the map's frame: 12 end 49 pixels before the GAME button, nothing changed. `--empires N` counts from the options window on, so the banner
window and the box of humans can be seen before step 11.

**Checked (2026-12-24):** `tests/ui/more_empires_screens_test.cpp`; its hidden case `[empire-screens]` writes pictures of these screens (English and German; 640, 854 and 1280
columns, 960x600); a headless game of 13 people at one computer from the menu until 12 had ended their turn; the comparison groups of the touched screens.

### 4.6 What step 11 built: the choice in the windows of a new game (#647)

Remake only. `sim::EmpireRoom` keeps the number the player asked for and the number the galaxy holds (`most_empires`). The smaller one counts. The wish stays
while a galaxy is too small and comes back with a larger one, because the size goes round with every click and passes the smallest galaxy.

| Window | What |
|---|---|
| Options (players, size) | a click goes round from 2 to what the size holds with the galaxy settings of the last game, which the Rules window offers again. The mouse wheel goes both ways and stops at the ends. When the number had to go down, or is the last one that fits, one sentence says so at the head of the tooltip and of the help box; when it went down by itself, the tooltip of the size, where the click was, says it too (S95: until 2026-12-24 a dark field between the two buttons did, which the original's window does not have). Right click: a help box of our own in the place of the original's record, which says nothing about room. Tooltip: number and room, and what a click does |
| Galaxy | one more row "Number of empires": two arrows (also left / right, wheel), the number and "room for 13". It follows every step of the settings above at once. The Rules window takes the number along (#1690); BACK in either leaves it as it was. The rows stand 23 instead of 28 pixels apart |
| Rules | presets and the single switches (stars, dense cluster) move the number too; the last line of the explanation says when it went down |

- **Without a change** the first game has the original's 5 and the options window is the original's, pixel for pixel; later the window opens with the choices accepted last.
- **Classic** gets no `EmpireRoom`: 2 to 8 in every galaxy, no sentence, no wheel, the original's help. `start_new_game` refuses more as before.
- **Several people at one computer** go through the same windows; the box of humans gets the final number.
- **Remembered:** the galaxy settings, with the rules (`last_rules_remake`). Size, number of empires and the other options are remembered in both modes (#952, `new_game_*` in the configuration file).
- **`--empires N` stays, for tests only** (needs `--headless`): it goes past the windows, also into a galaxy without room.
- **Campaign files** may have up to 13 empires as well ([`campaign-start.md`](campaign-start.md)); no map gets more than its galaxy holds.

**Long games (2026-12-24, hidden test `[.long-game]`):** 13 computer players, 400 turns each, straight through and with saving and loading after every
25th turn: equal after every turn, no error. The same galaxy with 8 empires for the time. Optimised build with checks, other programs were running
beside it, one seed per row. The plan allowed 3 times the time of 8 empires.

| Galaxy | Battles | Empires left of 13 / of 8 | Mean turn in ms per hundred turns, 13 empires | With 8 empires |
|---|---|---|---|---|
| small, 1.5 times the stars (30) | tactical on | 4 / 3 | 38, 32, 44, 40 | 19, 21, 23, 26 |
| medium (36) | tactical off | 5 / 2 | 22, 29, 29, 36 | 24, 16, 30, 24 |
| huge, twice the stars, wide (142) | tactical on | 9 / 7 | 54, 72, 201, 434 | 83, 84, 202, 285 |

The slowest single turn took 2.0 seconds (huge, 13 empires), 1.1 with 8. The games ran with the repairs of #679, #680, #681, #687 and #688, which
only matter with more than eight empires.

### 4.7 A random number of empires (#705)

Decision S87 (2026-12-24): wanted; a choice in the window, not the default. Remake only.

- **Where:** in the ring of the numbers, between the last one that fits and 2: a click after the last number, or one step below 2 with the wheel or the
  arrow of the Galaxy window, which ends at the last number and does not go round; so the help of both says "before 2" (#2639). The picture is a question mark of the same stone, made from the player's own pictures; the plate below it shows the limits, "2-13 Players" (S95, choice of 2026-12-24).
- **How many:** 2 up to what the galaxy holds (`EmpireRoom::most`, as the Rules window leaves it), each as likely; with several people at one computer at
  least as many as people.
- **When:** `sim::draw_players`, first thing in `start_new_game`, from the game's seed but in a stream of its own. So the game is byte for byte the one of that
  seed with this number chosen by hand (test with the player's data), and a game without the choice draws nothing. The save does not hold that the number was random.
- **Classic** has no `EmpireRoom`, so never the choice; `start_new_game` ignores it there.

**What could tell the number, and what was done:**

| Place | What |
|---|---|
| options, Galaxy and Rules window | say only the limits: on the plate ("2-8 Players"), in tooltip and help, and as a line of the Galaxy window ("From 2 to 8 empires. The number stays secret.") |
| choice of the banner | 13 banners would mean more than eight empires: always the eight that every game has |
| box of the people at one computer, its question before the start | a "?" instead of the numbers of the computer players; the question says "a random number". People: up to eight, because of the banners |
| message that no galaxy has room | names no number |
| races screen, information screen, race report, message log | unchanged: they list whom the player has met or heard of, and who is out of the game. Contact is no secret |
| council | unchanged: all living empires vote in one hall, for everybody to see |
| news of an empire that is gone, the score at the end | unchanged, as in every game |
| save file | name, date and list say nothing about it. Its content must hold the empires; a file of a game for more than eight is larger, and Classic refuses it |
| log | the small log that is always written holds nothing about it. The detailed log, which the player switches on for a bug report, tells every move of every empire, so the number too, under a mark that the player shall not know it; its lines of the usual level say "a secret number" (#1263), in a campaign that can draw the number, too (#2637) |
| colours of some screens | with more than eight empires a few entries of the palette belong to the new banners (4.5); nobody sees a number in that |

## 5. Steps

Each step is merged alone. Steps 1 to 6 change no result: the 420 comparisons with the original stay equal because no game uses layout 2 yet. The choice of more than 8 came with step 11.

| # | Step | Effort | Tests |
|---|---|---|---|
| 1 (built) | `EmpireLayout`, owner predicates and people-code helpers; replace raw 8 to 15 and `& 7`; check script against new raw ones | L | comparisons; the helpers in both layouts |
| 2 (built) | star fields through helpers, `+0x2B` and `+0x67` included | M | comparisons; each empire 0..12 writes only its own bytes |
| 3 (built) | player fields through helpers, one merge per file group (diplomacy; AI; rest) | L | the same; talk and AI cases |
| 4 (built) | people words and growth; check of bit 11 | M | economy comparisons; every kind of people with home empire 12 |
| 5 (built) | AI table strides from the slot count | L | AI comparisons; tables of 8 used slots in 13 equal those in 8; **turn time** |
| 6 (built) | run-time arrays and masks to 13; what a player may see | M | comparisons; empire 12 sees and hides like empire 3 |
| 7 (built) | record layout 2, the Remake save, refusals | M | round trip; 1 -> 2 -> 1; old files byte-equal; an old reader refuses; parser fuzzing |
| 8 (built) | generator, race and banner draw, start state for 9 to 13; limit of tries | M | 1000 seeds per size and number; every race once; seeds with 8 unchanged |
| 9 (built) | five colours, chosen by measurement; optional shapes for them (#463) | M | each picture kind in all 13 colours; Classic pixel-equal |
| 10 (built: 4.4, 4.5) | the screens of 4.2, one merge each | L | pictures with 8 (equal) and 13; English and German; 640 and wide |
| 11 (built: 4.6) | the choice in the new-game window, help text, documents | S | Classic never offers it; 13 computer players for 400 turns with sanitizers; independent test |

**The strongest test (from step 7 on):** play the same game with 8 empires in layout 1 and forced into layout 2 and compare every field after every turn. It proves the new layout against the original without any new reference data.

**What keeps Classic safe:** layout 2 is unreachable in Classic (the start settings refuse more than 8, a loaded file with layout 2 is refused in Classic); a test proves both. The rule set's pinned hash does not change.

**Files shared with other work:**

| Work | Same files | Order |
|---|---|---|
| wide galaxy (#432) | `galaxy_generator.cpp`, `rule_options.cpp`, the new-game and rules windows, `galaxy_map.cpp`, the galaxy block of the save, `large-galaxies.md` | #432 first, then steps 8, 10 and 11 |
| galaxy sizes in steps (#435) | generator dimensions, the option list, rules window, `large_galaxy_test.cpp`, `large-galaxies.md` | #435 before step 8: the allowed number of empires depends on the size |
| more colony and ship slots (`large-galaxies.md` step 3) | `SaveLayout`, AI tables per colony and ship | before step 11; either side of steps 5 and 7, not at the same time |

All steps are built; the order was planned like this: steps 1 to 6 hardly touch those files. They touch most files of `src/sim` in small places, so other simulation work should be merged before each of them.
