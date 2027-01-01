# The next steps of the campaign (issues #287, #464, #465)

Status 2026-12-27: **a plan; nothing in this document is built** unless a line says so. **Built: step 1 (#1778), step 1b (#994), step 2 (#2103), step 3 (#1937), step 4 (#2101), step 5 (#2488, #2524, #2525), step 6 (#1814) and step 7 (#2927).** Everything not marked "decided" is a proposal until the
owner has said yes. **Decided 2026-12-24:** the entry in the list, the page of the peoples and the start (S105; step 1b, step 13); all thirteen peoples at once (S108; step 13);
loading from a link with what the system has (S107; section 6.4). It goes on where [`campaign.md`](campaign.md) stops: that document stays the reference of the model, this one says in which
order the rest is built, what the format still lacks, and what can go wrong. Starting point: the code of batch 135 (#620, #621, #807), read together with
its tests; the guide on a map (#532) has been merged since.

Decided and not touched here: S27, S29, S31, S55 to S58, S61, S63, S81 (what they mean: the page of decisions).

In short:

- The next step is small and playable: **a story that branches**, told in the boxes the program already has.
- The largest gap between the format and a long story is **a talk with answers in the middle of a map**: built since step 4, with the date of a
  map. Then come: what comes along, things the map counts, raids and closed roads.
- A campaign of others is **one file that is never unpacked**, with a check number; a link only brings the same file into the same folder. No server
  of ours is needed.
- **Decided (S105):** a story told from several sides is one entry in the list, then a page with its peoples. A campaign sets which races can be played, what happens may depend
  on the race, and it starts through the usual windows of a new game (#994, step 1b).
- **Decided (S108):** the first campaign comes with **all thirteen peoples at once**. Version 1.0 is in no hurry: it comes out in a very good state, without beta tests before. So the project tries every map itself (step 13).
- One format for the editor, mods, network play, the tutorial and the story; section 7 says what each of them gets.

## 1. What is there, checked in the code

| Part | State |
|---|---|
| Strict reader, checks, texts, sentences, the run, list, boxes, sections `CAMP`, `MISN`, `CDEF` | built (#620) |
| Given empires, ships that come, stay or go, colonies, buildings, technologies, treaties, locks | built (#621) |
| Names of places written into the stars | built (#807) |
| Stations `choice` and `sequence` (steps `text`), links and epilogues with a condition | built (step 1, #1778) |
| Rooms: scenes, the steps `game_scene`, `game_video`, `scene`, the effect `scene` | built (step 3, #1937) |
| Answers in a talk, a talk before the briefing, the date of a map, `after`, `asked_for`, playing on | built (step 4, #2101) |
| Money, technologies, leaders, ships and designs come along (`bring`). The player marks ships and leaders together | built (step 5, #2488, #2524, #2525) |
| The steps `picture` and `video` of a sequence, `map_of`, own pictures, own galaxies | in the format, refused with a sentence |
| Conditions on what the map counts (section 3.3) | built (step 6, #1814) |
| Conditions `fleet_strength`, `chance`; effects `hand_over_star`, `spawn_monster`, `allow` and `forbid` for buildings and hulls; orders `move`, `attack_star` | in the format, refused |
| The author reserves leaders for a map and gives them through events or answers | built (#2543, S201) |
| What research may do: endless or not, a highest cost, locked technologies, `knows` and `lacks`, `allow` and `forbid` | built (#2502, S192) |
| The file of a run, going on and beginning again between two maps | built (step 2, #2103) |
| A campaign as one file: read, listed, started, `campaign pack` and `info`, its number in the run | built (first half of step 8, #465) |
| Dropping a campaign on the window, checking for duplicates, replacing a file or keeping both, the hint for .zip | built (#2526) |
| The page after each map and the card at the end: ranks, medals, lines with a condition, the way not seen | built (step 12, #2929) |
| Official campaigns, a new difficulty between maps, a best list | not there |
| A guide on a map, the effect `remove_ships`, the screens of a new game at the start | built (#532) |

**Found while reading, not written down before:**

1. **Every map starts at stardate 3500.0.** The number is fixed in about 30 places of the rules and the program ("so many turns since 3500.0"). A
   story that lasts longer than one map needs dates (step 4).
2. **The check number of a run is made over the text files**, not over a packed file; loading a save compares it. #465 wants the number of the file
   as it lies on the disk. Both are needed under two names (step 8).
3. **A held ship attacks an enemy's star every turn** (section 19 of `campaign.md`). A fleet that only stands there, a blockade or a guard of honour,
   needs an order of its own (step 9).
4. **An unknown field in a file of a newer minor version is only a warning** and is left out; an unknown condition, effect or kind of station is an error.
   So a new field must be harmless when it is missing, and everything else gets a new **name**. As long as no release with campaigns has gone out, the format
   stays 1.0 and may still change.
5. **The galaxy of a seed is the same with every version and language of the player's data** that can start a game (measured, step 0): a campaign with
   places needs no stars of its own for that.

## 2. What the format must be able to carry

The script of the first campaign is finished (#289, not public). It was held against the code; what was found is kept with the task and not here. For the format this is what counts: the chart, the flags and most goals can be
written today, but a story of that kind cannot be played yet. These abilities are missing:

| Ability | Today | Step |
|---|---|---|
| choices, links and endings by condition | built (#1778) | 1 |
| what is open at the start, and another way for each people | built (#994) | 1b |
| rooms of the game in which somebody speaks | built (#1937) | 3 |
| a talk with answers, replies and effects in the middle of a map; an answer that leads back to the question; a talk some turns after another one | built (#2101) | 4 |
| a date of its own for each map; playing on after the last required goal | built (#2101) | 4 |
| money, leaders, technologies come along, with limits and a choice of leaders | built (#2488, #2524) | 5 |
| ships come along and the player chooses | built (#2525) | 5 |
| goals that count: hunger, thefts by spies, battles, ships lost and destroyed, a share of what one had at the start, "at least so many of these" | built (#1814) | 6 |
| raids of a fixed size, a closed road for a fixed time | built (#2928) | 9 |
| fleets that attack a named star or only stand there | nothing | 9 |
| a star with a certain planet, find or guard near another star | seed and names only | 10 |
| a council with a fixed date, candidates and extra votes | the game's own | 11 |
| several files that belong together, shown as one entry | nothing | 13 |
| production, research or prices changed by per cent for some turns | nothing | **not planned**: presents of money, buildings, technologies, people or a better mood do the same without touching the rules of the economy |

**Size.** A long story with a way for each people does not fit into one file: a text file may have 1 MiB, a campaign 5000 texts and 200 stations, a save 4 MiB of it. **So a long story becomes a series: one file per people, made from one
source** (step 13). The reader, the save and the limits stay as they are, a save holds one way, and an author who opens a file sees one way and not all of them. A campaign that fits into the limits needs no series:
one file may hold a way for each race (step 1b). The player sees the same page of the peoples in both cases.

**Names.** A public file names nothing of the game. Rulers and home stars need placeholders (`{ruler_of:rival}`, `{home:5}`); a name that stands
only in print and not in the player's data cannot be a placeholder and gets a name of our own. A placeholder gives one form of the word, so texts
are written around cases and plurals. This is work on the texts (#289), not on the format.

## 3. The format: what is added

Rules for every addition: whole numbers, ids, text keys; one way to write a thing; every condition and effect has a sentence in both languages;
everything that changes the game goes through `apply_campaign_order()`; the state it needs is a line of its own in `CAMP` or `MISN`.

### 3.1 Talks

A list `scenes` at the top of the file, so that maps, sequences and endings share it.

```json
"scenes": [
  {
    "id": "offer",
    "room": { "scene": "audience", "race": 5 },
    "talk": [
      { "by": "rival", "text": "offer.1" },
      { "by": "rival", "text": "offer.2", "when": { "is": "flag", "variable": "met_before" } }
    ],
    "answers": [
      { "id": "yes", "text": "offer.yes", "reply": [{ "by": "rival", "text": "offer.thanks" }],
        "then": [{ "do": "set_treaty", "who": "player", "whom": "rival", "treaty": "trade" }] },
      { "id": "why", "text": "offer.why", "reply": [{ "by": "rival", "text": "offer.because" }], "again": true },
      { "id": "price", "text": "offer.price", "needs": { "is": "treasury", "who": "player", "at_least": 200 }, "to": "offer_price" }
    ]
  }
]
```

- **`room`**: `audience` (with a race), `news`, `invaders`, `council`, `leader` (with a number: his portrait in a box), or left out: a plain box. Same names as
  in the steps of a sequence.
- **`talk`**: up to 40 lines, each with an optional `when`. `by`: an empire of the map, `{ "leader": 12 }`, `{ "name": "text.key" }`, or left out.
- **`answers`**: none (only to be read) or one to six. `again`: after the reply the question comes back without this answer; at least one answer must be without
  `again`. `to`: goes on with another scene, which must stand **later** in the list, so a talk always ends. `needs` and `needs_text` as for a choice.
- **Shown** by the effect `{ "do": "scene", "scene": "offer" }`, by a step `{ "show": "scene", "scene": "offer" }`, or before the briefing.

**Judged and saved.** An answer is a **command of the player**, `campaign_answer scene option`, checked (is this talk waiting, does `needs` hold) and
written into the journal like every order. It is carried out at once, before the player's other orders of that turn. While a talk waits, the turn cannot end.
Several talks wait in the order of their events. An answer cannot be taken back by UNDO. Goals are judged at the next turn end, as always.
When nobody is there to answer (turns run by the program), the first answer that is allowed counts. The line `scene <n> <turn>` in `MISN` is
there since step 3 (a scene that waits); the answers get lines of their own. So saving in front of a question works.

### 3.2 Time

| New | Meaning |
|---|---|
| `"date": 35120` in a map | the stardate x 10 the player sees at its start. **Only shown:** the rules go on counting from 3500.0, so no rule and no save changes; one function adds the difference wherever a date is written (some 20 places). `{date}` in texts. Conditions keep counting turns of the map |
| condition `after`: `event`, `goal` or `scene`, and `turns` | that happened at least so many turns ago. Needs the turn in which a goal was reached: line `reached <goal> <turn>` |
| condition `asked_for`: `who`, `whom` | the player has opened a talk with that empire this turn; it always stands with `turn_reached` in an `any`, or a careless player never sees the scene (the checks warn) |

**Playing on.** When the last required goal is reached and an optional one that was shown is still open, the program asks: *go on with the story* or
*play on*. The result is safe, a later defeat does not take it away; key O offers *go on* from then on. Nothing in the file for it.

### 3.3 What the map counts

The names already in the format stay, the others follow the same pattern. All of them read one small table in the simulation (per empire and other
empire), filled in **one** place at the end of a turn from what the turn reports anyway: battles, spies, hunger, colonies. The same table feeds the
score card. Without a campaign it does not exist.

| Condition | Fields | True when, since the start of the map |
|---|---|---|
| `battle_won`, `battle_lost`, `battle_fought` | `who`, `whom` and `place` optional, `count` | at least so many |
| `ships_lost`, `ships_destroyed` | `who`, `whom` and `hull` optional, `count` | the same |
| `colonies_lost` | `who`, `count` | the same |
| `thefts` | `who`, `whom`, `count` | successful thefts of a technology |
| `spies_lost`, `spies_caught` | `who`, `count` | own spies lost, foreign ones caught |
| `hungry_turns` | `who`, `count` | so many turn ends at which a colony of the empire lacked food |
| `technologies` | `who`, `count`, `"since": "start"` optional | known, or learned on this map |
| `ships` | `who`, `hull` optional, `count` | ships anywhere, now |
| `ships_moving` | `who`, `count` | under way between stars, now |
| `troops_at` | `who`, `place` optional, `count` | units on the ground, now |
| `self_fed` | `who` | every colony makes the food it eats, now |
| `guard_gone` | `place` | no monster guards the star |

`colonies`, `population` and `owns_systems` get **`of_start`** (per cent of the number at the start of the map) instead of `count`; `colonies` and `population`
also an optional `place`; `building` takes a list of numbers ("this one or better"). A new group **`some`** with `count` says "at least so many of these".
"Never" needs nothing new: an event that ends the goal as failed.

### 3.4 What the map does

| New | Meaning |
|---|---|
| `create_ships` with `"who": "invaders"` or `"monsters"` (built, #2928) | a raid of a fixed size: the ships are at the star, `remove_group` lets them leave. The two words are reserved and no ids of an empire |
| orders `move`, `attack_star`, `peaceful` | the group flies there; flies there and attacks; stands there and neither fires nor is attacked by the rules of the turn |
| `game_event`: `"event": "closed_road"`, `turns` (built, #2928) | the game's own event with a fixed length; other events when a campaign needs them |
| `give_leader`, `reserved_leaders` of a map (built, #2543) | the story can reserve, release and give leaders to an empire, also through an answer |
| `change_people`, `give_spies`, `hand_over_star`, `allow`, `forbid` (technologies and leaders built, #2502, #2543) | a few people more or less, spies, a system, things that do not exist on this map |
| `change_planet`, `place_guard` (only `at_start`) | size, climate, minerals and find of a planet; the monster at a star |
| `home` of an empire | who sits at which home star, so several peoples can play on the same star map ([`campaign-start.md`](campaign-start.md) section 5) |
| `council` of a map | turn of the meeting, two candidates, extra votes by condition |
| `"show"` of a counter (a text key), `"bar": true` (built, #2927) | the player sees the counter with its name in the goals window and the tracker |

### 3.5 The head of the file

`package.series`: `{ "id", "title", "place" }`, files of one series are one entry in the list. `needs_mods` becomes a list of objects (`id`, `version`, `sha256`); it is
refused until there are mods (#158), so nothing breaks.

### 3.6 The start, and ways by race (decided in kind, S105; the words of the format: [`campaign-start.md`](campaign-start.md), #994)

Each option of a new game is written in one of four ways, the same for all: **a value** = fixed; **a list, or a lowest and a highest number** = a choice among these; **`"ask"`** = free as
in a normal game; **left out** = what it is today, so a campaign written before loads and plays as it did. That holds for difficulty, size and age of the galaxy, players, technology
level, the switches, race, picks of an own race, ruler and banner. New for the way through the story: the first station may depend on the race, and a condition asks for the race of
the player, in links, choices, goals, texts and endings.

## 4. How the steps are cut

Each step ends with something that can be played, is one hand-in, and has an independent test in the running program. S = up to a day, M = a few days, L = a week
or more of agent work, as in `campaign.md` section 15; its steps are named in brackets.

| # | Step | Size | Needs |
|---|---|---|---|
| 0 | Measure: is the galaxy of a seed equal in every version of the data we have? | S | - |
| 1 (built, #1778) | A story that branches (3) | S to M | - |
| 1b (built, #994) | The start through the windows of a new game, ways by race (#994, **decided**) | L, in two hand-ins | 1; the repairs of #898 on main |
| 2 (built, #2103) | Between two maps: go on, save, start again from a station (3) | S to M | 1 |
| 3 (built, #1937) | Rooms: somebody speaks (4) | M | 1 |
| 4 (built, #2101) | Answers, dates, playing on (new) | M | 3 |
| 5 (built, #2488, #2524, #2525) | What comes along (7) | M | 1 |
| 6 (built, #1814) | The map counts (6) | M | - |
| 7 | Goals window, tracker, recap (2) | M | 4 |
| 8 | One file, and the list that shows it (8, #465) | M | - |
| 9 | The map acts: raids, orders, closed road, leaders (6) | L | 4 |
| 10 | Stars as a story needs them (new) | M | 0 |
| 11 | A council of the campaign's own (new) | M | 9 |
| 12 (built, #2929; list of the best and picture open) | Result and score card, best list (12) | M | 2, 6 |
| 13 | A series, and the first campaign with all peoples at once (14, **decided**) | S for the series; the campaign is the largest work of this plan, in texts and maps | 1b, 2 to 12 |
| 14 | From a link (#464; the way to load is **decided**) | S to M | 8 |
| 15 | The same file for everybody in a network game (#465) | S | 8, the network part (#23) |

**Two lines can run side by side:** the story (1 to 7 with 1b, 9 to 13) and the sharing (8, 14, 15). The editor (#288) can begin after 1 to 4 and 8. Steps 0 and 6 touch no
screen and fill gaps.

## 5. The steps

### Step 0. One galaxy for everybody: done, the galaxy is the same

The seed is only good for others when every player gets the same stars. **Measured 2026-12-27** with the program of batch 151, without a window.

**What was run.** 30 kinds of player data (version, language, with or without the official patch), each with the same ten seeds, medium and huge galaxies, mineral rich
and organic rich, Classic and Remake, five empires: 2400 new games, each saved and compared with the English 1.31 game. And 300 campaign maps (ten
seeds, medium, mineral rich), compared by the fingerprint the program writes into its log.

| Version of the data | Languages | Galaxy | What else differs from English 1.31 |
|---|---|---|---|
| 1.1 with the official patch | English | the same | nothing |
| 1.1 without the patch | | not measurable: no new game can be started | |
| 1.2 | | not measured | |
| 1.30 | English, German, French, Spanish, Italian | the same | names; in English, French, Spanish and Italian also the leader pool (below) |
| 1.30 with the official patch (English, German, both) | as the copy stands | the same | names |
| 1.31 | English, German, French, Spanish, Italian | the same | names |
| 1.31 German, its English texts chosen | English | the same | the leader pool |
| 1.40b23 | English | the same | nothing |
| 1.50 | English | the same | nothing |

- **The same** means: all 2400 saves are byte for byte equal to the English 1.31 game of the same seed, but for names (empires, ships, designs, leaders, the title of the save) and the two
  fields of the leader pool below. So stars, planets, names of the stars, finds, wormholes, nebulae, guards, colonies and races are equal. All 300 campaign maps have the fingerprint of English 1.31.
- **Why:** of the player's data the generator reads the list of star names, the widths of the letters (a star keeps room for its name), the pictures of the nebulae
  and the picks of the 13 races. The first three are the same everywhere; the picks are the same from 1.30 on. Versions before 1.30 keep them elsewhere and in one
  race one pick differs, which does not matter as long as such data cannot start a game. All rule values come from our own tables.
- **The leader pool** is not the same: with the English leader file of 1.30, ten of the 67 leaders are ship officers who are colony leaders in 1.31, some of them with
  another rating. The galaxy is not touched; who is offered for hire later can differ. A campaign that gives a certain leader (step 9) must not rely on their kind.
- **A normal game, one thing changed at a time** (English 1.31, Remake, ten seeds, medium and huge, average age; galaxies of 20 that stayed the same):

| Changed | Unchanged galaxies |
|---|---|
| number of empires (2, 3, 4, 6, 7 or 8 instead of 5) | 0 |
| technology at the start: none instead of average | 20 |
| technology at the start: advanced | 0 |
| battles by hand; random events off; invaders off | 20 |
| difficulty 4 instead of the easiest (a campaign's fixed seed is settled, #958) | 0 |
| rules: start with more technologies | 20 |
| rules: more space monsters | 12 |
| rules: no splinter worlds | 3 |
| rules: no space monsters | 1 |
| rules: more planets, larger planets, richer minerals, friendlier climates, more finds, richer home systems, stronger neighbour planet, closer homes, no wormholes, no nebulae, no black holes, no Orion, dense cluster | 0 |
| rules: one and a half times the stars (medium only) | 0 of 10 |

- **An own race** (campaign, ten seeds, medium and huge; compared without the home planets): with a poor home the galaxy is that of a plain own race in 19 of 20,
  with a rich home in 11 of 20.

**For authors:** a seed and its fingerprint hold for every player, whatever version and language of the game they own. What an author fixes stays as
[`campaign-start.md`](campaign-start.md) section 5 says: size, age, number of empires, technology level, the rules of the galaxy, and a seed that fits every race that can be chosen.
A newer program may still make another galaxy (step 10).

### Step 1. A story that branches (built, #1778)

How it came out stands in [`campaign.md`](campaign.md) section 21.

- **Player:** decides between maps, reaches different endings; a lost map can lead on. **Author:** stations `choice` and `sequence` (steps `text` only), `when` in links and
  epilogues, `then` of a sequence and an option.
- **Format:** as in the schema, nothing new. In the model `links` move from the map to the station. A first new sample with three endings; the large example becomes
  playable up to its scenes.
- **Judged and saved:** pure functions on the run: a condition outside a map may ask only `flag`, `counter` and `difficulty`; anything else is a mistake with
  its line (a goal of an earlier map: let it set a flag). The run notes each choice (`choice <station> <option>`).
- **What can go wrong:** no link fits: the reader demands a last link without a condition, or a mistake. A choice in which no option is allowed: at least one without `needs`. A
  station nobody reaches: a warning. Long texts: the box turns pages, as today.
- **Tests:** every way of the sample by a script, both languages; each new mistake one test; the fuzz target plays accepted campaigns with random choices.

### Step 1b. The start, and ways by race (built, #994)

Decided by the owner (S105, 2026-12-24): a campaign sets which races can be played, its way may depend on the race, and it starts through the usual windows of a new game. Campaigns with
several ways through them must be possible. How it is written and shown stands in [`campaign-start.md`](campaign-start.md) and stays a proposal until that has been reviewed.

- **Player:** after START the windows he knows from a new game: galaxy, race, picks of an own race, ruler, banner. What the campaign has fixed is shown but cannot be clicked, and says so; a
  window in which nothing is open is left out. Without anything open the campaign starts as today. A campaign with a way for each people shows the page of the peoples as its choice of the race.
- **Author:** section 3.6. From a map with one fixed race up to a campaign that leaves as much open as a normal game.
- **Judged and saved:** what was chosen becomes part of the run and is written into the save; the same choices and the same seed give the same game. The race stays for the whole run.
- **What can go wrong:** a race that can be chosen but has no way to an ending; a map with fixed stars that leaves the size of its galaxy open; an own race that a condition does not know; more
  players than the galaxy holds. All of it is found by the checks **before** the first start, with file, line and value, and not by the player.
- **Tests:** every option fixed, limited and free; BACK through all windows; every race that is allowed reaches an ending; old campaigns byte for byte as before; a normal new game unchanged;
  Classic knows none of it.
- **Two hand-ins:** first format, checks and the start without windows (`--campaign` with given choices), then the windows.

### Step 2. Between two maps (built, #2103)

How it came out stands in [`campaign.md`](campaign.md) section 24. Beyond the plan: the next station is noted before the result is shown (#2017); the file keeps the stations of every way; Continue of the main menu knows it, too. A change of the campaign: the run plays on as it was begun.

- **Player:** CONTINUE in the list; closing the window at a choice or in a sequence loses nothing (S56: saving at any time); START AGAIN FROM ... any station reached, as a new
  run beside the old one. **Author:** tests the end without playing the beginning.
- **Format:** none. **Saved:** a small file per run (`.omrun`, a container like that of the save: `META CAMP CDEF SUMS`), written at every station; it keeps the state at the
  entrance of each station. At most 20 runs, the oldest finished one goes first. `"saving": "never"` writes none.
- **What can go wrong:** the run and a save of a map disagree: the save wins, it holds its own run. A damaged file is named and left alone. Two programs at once: the last
  one wins, nothing is torn (write beside, then rename, as for saves).
- **Tests:** stop and go on at every kind of station gives the same lines as without; damaged files; a run whose campaign was changed or deleted plays on.

### Step 3. Rooms (built, #1937)

How it came out stands in [`campaign.md`](campaign.md) section 23, for authors in [`../campaign-start-guide.md`](../campaign-start-guide.md) section 10. Beyond the plan: `council` takes a `race`, whose delegate stands
in the hall (else nobody would be seen speaking there). A scene before the briefing came with step 4.
Letters the fonts do not have are a warning that names them, as for every text since #1745.

- **Player:** sees who speaks, in the rooms the game has (S31): the audience room of a race, the news studio, the hall of the invaders, the council hall, a leader's portrait.
  Any key goes on, Escape leaves the whole sequence. **Author:** steps `game_scene`, `game_video`; effect `scene` with a talk without answers.
- **How:** the screens exist. The news studio takes its texts as they are, the room of the invaders shows any line; the audience room needs a small screen of its own over
  the same pictures, because the present one is tied to a real talk between two empires.
- **What can go wrong:** a room is missing in the player's data: a plain box, never a stop. A text longer than the room holds: pages; letters the game's fonts do not have are a
  mistake that names the letter. Music of the room starts and stops with it.
- **Tests:** each room with a long text in English and German, 640 x 480 and wide; without data the plain box; skipping changes nothing.

### Step 4. Answers, dates, playing on (built, #2101)

How it came out stands in [`campaign.md`](campaign.md) section 25, for authors in [`../campaign-start-guide.md`](../campaign-start-guide.md) section 10. Other than planned: an answer is no `sim::Command`, because it needs the state
of the map and an order knows only the game; and the player may put a question off to look at the map first.

- **Player:** talks with consequences during a map; the right date; may finish optional goals. **Author:** sections 3.1 and 3.2.
- **What can go wrong:** a talk about an empire that is gone: before it is shown its people are looked up; if the one who speaks is eliminated the scene is dropped and logged, and its
  answers do nothing. An effect that no longer fits is refused and logged, as today. Two talks in one turn: one after the other. A player who saves before a question to try
  all answers: allowed.
- **Tests:** a map played twice with the same answers gives the same bytes, also through a save in front of a question and in the replay; every answer once; an ordinary game gives the
  same bytes and draws as before; Classic knows none of it.

### Step 5. What comes along (built, #2488, #2524, #2525)

See [`campaign.md`](campaign.md) section 26 and the [author guide](../campaign-start-guide.md) section 13. The player can choose leaders and ships before the briefing (#2524, #2525). A ship and its officer share one mark. A minimum and a reserve design can replace losses.

- **Player:** a page before the briefing: what comes along, and where the author lets him choose, a list to mark ships and leaders. **Author:** `bring` of the next map as in
  `campaign.md` section 6, plus `"group"` for the ships that come, so goals can ask for them.
- **Judged and saved:** when a map ends, the bag is filled and written as lines into the run (`bag money`, `bag technology`, `bag leader`, `bag ship` with its design as numbers).
  Entering a map turns it into ordinary orders before the first turn. A second attempt starts with the same bag.
- **What can go wrong:** a leader is there twice: he is taken out of the pool of the new map. More ships than command points: the page says what that costs. A map won
  with nothing left: `at_least` fills up with the author's reserve design; the checks warn when a hard map has no lower limit. A ship design of a larger program version: left behind
  with a sentence.
- **Tests:** three maps behind each other with every kind of thing; limits at 0, exact, above; the same through saves; money never below 0.

### Step 6. The map counts (built, #1814)

How it came out stands in [`campaign.md`](campaign.md) section 22, every case for authors in [`../campaign-start-guide.md`](../campaign-start-guide.md) section 9. Beyond the plan: `whom` of `thefts` may be left out, and
the check warns of a "not" that is true from the first turn on.

- **Player:** goals such as "lose no ship" or "nobody goes hungry", with their numbers. **Author:** section 3.3.
- **What can go wrong:** a battle by hand, by the computer and an interrupted one must count the same: they are counted where the turn applies their result. A theft that the turn
  only reports later. "Hunger" must mean what the player sees: the same test as the game's own warning.
- **Tests:** a synthetic turn for each count; a long game with a second, slow count from the state before and after each turn; the table is saved and comes back; nothing without a campaign.

### Step 7. Goals window, tracker, recap

- **Player:** the box, the goals and the way of `campaign.md` section 2 in the look of the game; beside the map (wide windows) a small list of open goals and shown counters, with
  a switch in the settings; after loading, three lines on where we are. **Author:** `show` of a counter. No other field.
- **Tests:** no text leaves its box at 640 x 480 in both languages with 12 goals; the key O and the button do the same; the native look is checked against the game's own boxes.
- **How it came out:** [`campaign.md`](campaign.md) section 29. The three lines are the campaign with its map, the turn with the number of open goals, and the first of them; there is no journal yet.

### Step 8. One file, and the list

- **Player:** puts one file into the folder or drops it on the window; the list shows name, author, version, description, official or not, check number; COPY puts the full
  number on the clipboard. **Author:** `openmoo2-tool campaign check|pack|info` with `--json`; `pack` reads its own result back like a stranger's file.
- Everything about the file: section 6.

### Step 9. The map acts

**The first hand-in, raids and the closed road, is built (#2928):** [`campaign.md`](campaign.md) section 19, "A raid" and "Closed roads". The ships of a raid are the game's own; pirates with a design of the author's are not part of it.

- **Player:** raids, sieges, a road that closes, reinforcements that really fly. **Author:** the first five rows of section 3.4.
- **What can go wrong:** the largest step, because it meets the computer players: a group with an order must be invisible to the fleet planner like a held one, and go back to it when the
  order is done. A target out of range or gone: the group stays and the journal says so. A raid at a star without anybody. Cut into three hand-ins: raids and closed road,
  orders for groups, leaders and presents.
- **Tests:** as for held ships: 100 galaxies, 50 turns, all levels; every order ends in its place or in a battle; replay equal; ordinary games byte for byte equal.

### Step 10. Stars as a story needs them

- **Author:** `openmoo2-tool campaign find-map` looks through seeds for wishes ("two empires, a good planet between them, at least six stars apart") and prints the best with their
  fingerprints; `change_planet` and `place_guard` do the rest. It offers only seeds that give every race that can be chosen the same stars;
  measured, 20 of 60 did so for the 10 to 12 races tried ([`campaign-start.md`](campaign-start.md) section 5).
  **Player:** sees nothing of it.
- **What can go wrong:** a seed that depends on the version of the program (not on the player's data, step 0): the fingerprint says so today. When the generator changes, all fingerprints of official campaigns are
  checked by a test.
- **Tests:** each change once and at its limits; a changed star looks right in all lists; the found seeds are found again.

### Step 11. A council of the campaign's own

- **Player:** a vote whose date he knows and which his deeds decide. **Author:** `council` of a map.
- **What can go wrong:** a candidate is gone before the vote: the next largest empire stands. The game's own meetings are off on such a map. More than six voters: rules of S60.
- **Tests:** won, lost, refused; every extra vote; the same result in the screen and without it.

### Step 12. Result and score card (built but for the list of the best and the picture, #2929)

How it came out stands in [`campaign.md`](campaign.md) section 30, for authors in [`../campaign-start-guide.md`](../campaign-start-guide.md) section 16.

- **Player:** after each map one short page: turns, goals, medal, what goes along; at the end the card: the way with the stations not seen, one line per map, the sums, points, rank; own best list
  for each campaign; the card as a picture. Proposed look: the draft of 2026-12-19. **Author:** `ranks` (five names), medals per map, and lines with a condition, written like an epilogue.
- **Judged and saved:** points as in `campaign.md` section 9, built already. The counts of step 6 are kept per map in the run. The best list is a file of its own; an entry needs the check number of the
  campaign, so two versions do not share a list. Playing time is shown, never judged.
- **What can go wrong:** points from a changed file: the list says "changed" for a campaign from a folder. Overflow: whole numbers with limits. A campaign without medals or
  points: the columns are left out.
- **Tests:** a run by hand on paper against the card; order of the best list; text in both languages; `"saving": "never"` shows and writes nothing.

### Step 13. A series, and the first campaign

- **Player:** one entry in the list, then the page of the peoples (**decided, S105**): who is finished and with which medal, where one is on the way. It is the choice of the race of
  step 1b; here each people brings a file of its own. **Author:** `series`, and one source from which the tool makes the files.
- **What can go wrong:** a stranger's file claims to belong to an official series: files known by their number and others are never mixed in one entry. A series with a gap: only what is there is
  shown.
- **Decided (S108): the first campaign comes with all thirteen peoples at once,** in both languages; none follows later. 1.0 is in no hurry and has no beta test, so the project tries everything itself.
- **Order of the work: galaxy after galaxy, not people after people.** A star map may serve several peoples, and a fault in it would otherwise be repaired several times.
  1. The tool that makes the files from one source, with all checks over all of them at every run.
  2. The galaxies: seed, places, guards, finds, fingerprint; each looked at once in the program.
  3. The maps of the peoples, for each galaxy all that use it.
  4. The shared maps: first what is common to all, then the pieces of each people in them.
  5. The endings and the card, for all.

  A table, kept with the task, says for every map how far it is: set up, tried by script, played, looked at in both languages.
- **Tests, all inside the project:**
  - By machine, for every map, every people and each of the three levels: won and lost by a script that takes given answers; every ending of every way reached; every flag set is read and the other way round; no name of the game in
    the files (`check_game_texts.py`, run by hand). A change in a shared map or a galaxy runs all ways that use it.
  - Is it winnable, and not by itself? The computer plays in the player's place, several times on each map and level; counted is how often and when the goals are reached. A map on which it never or always wins is looked at.
  - Played as a player does: the way of each people from the first map to an ending by a test agent that has not worked on it, with pictures of every scene and box in both languages.
  - 1.0 waits until the ways of all peoples are through. Nobody releases with a list of known gaps.

### Steps 14 and 15: section 6.

## 6. Sharing (#464, #465)

### 6.0 One way for campaigns and mods

Proposed for both plans (#287, #158), so that one layer is built and checked once. The layer knows nothing of maps or rules; it hands a checked file and its
head to whoever reads the rest.

| | Both | Campaign | Mod |
|---|---|---|---|
| File | a zip archive, read and never unpacked (6.1) | `.omcampaign` | `.ommod` |
| Main file, says what it is | JSON, strict, at most 1 MiB, with `format` and `format_version` (major.minor) | `campaign.json` | `mod.json` |
| Head | the object `package` as the reader takes it today: `id`, `version`, `title`, `summary`, `authors`, `licence`, `languages`, `default_language`, `based_on`, `needs_game`, `needs_mods`; new `series` | the same | the same; what it changes, conflicts and order stand beside `package`, not in it |
| `id` | small letters, digits, `-`, at least one dot, at most 80 characters; never changed again. Two files with one id are versions of one thing | | |
| `version` | three numbers, `1.2.0`, compared number by number; no words behind them | | |
| Texts | `text/<language>.json`, flat lists of key and text | | |
| Check number | SHA-256 over the file as it lies on the disk (6.2) | | |
| Official | the number is in a list inside the program | | |
| Name on the disk | made by the program: `<id>-<version>-<first 8 digits of the number>` and the ending (6.3) | folder `campaigns` | folder `mods` |
| Needs another package | `{ "id", "version", "sha256" }`: this id, at least this version of the same first number; with `sha256` exactly this file | | |
| From a link, bad archives, same file in a network game | 6.4, 6.5, 6.6 | | |
| Scripts | one file, `script/main.lua` (#159) | played since 2026-12-27, asked for before the first start; checked for safety by somebody else the same day | refused |

An author works in a folder with the same content; a folder has no check number, is never official and cannot be used in a network game.

### 6.1 The file

`name.omcampaign`, a zip archive. It is **read, never unpacked**: a file is taken out of it into memory when it is needed. So no path inside the archive ever becomes a path on the
disk. The zip reader of the program exists, is our own and is tested with random data; it reads stored and deflated entries, checks sizes and sums, and knows no encryption and no
zip64. New is a layer above it with the rules for strangers' files, shared with mods (#158).

**Limits.** `campaign.md` section 13 allowed 512 MiB, because of films. Own films are put off (S31), so the proposal is much smaller; a limit can grow later, but not shrink.

| | Limit |
|---|---|
| the file; everything in it together | 64 MiB; 256 MiB |
| entries; one entry | 500; 32 MiB, texts and `campaign.json` 1 MiB as today |
| growth | at most 100 times for entries above 64 KiB, checked before and while reading |
| names | only the folders and endings of the format, small letters, digits, `_`, `-`; no two that differ in case only. A name that does not fit is an error, not a skipped file |

### 6.2 The check number

SHA-256 over the file as it lies on the disk (#465): any tool can compute it, and "the same file" means exactly that. In the list the first 16 digits in groups of four,
in the details all 64 with COPY. The number over the texts, which a run and a save use today, stays as the **number of the content**: a save holds the texts and no archive, and must be
able to check itself. The run gets a second line, `file <sha256>`. A folder (an author's work) has no file and is shown as "folder, changes at any time".

**Official** campaigns are known by a list of numbers inside the program, never by a word in the file (#465).

### 6.3 The folder

The list still reads files put into the folder by hand. Drop a file on the Remake window (#2526) and the program checks it,
shows name, author, version, description, languages and check number, then asks. Only after a yes does it copy the checked
bytes into the folder under a name made from id, version and the first eight digits of the number. The sender's name is
never used for the copy. A file ending in `.zip` gets the same hint here and in the list. Classic takes no files.
Loading from a link is still planned (6.4).

| Already there | What happens |
|---|---|
| the same number | "you have it already" |
| the same id and version, another number | both numbers are shown, with a sentence that somebody has changed the file; REPLACE or KEEP BOTH |
| the same id, another version | KEEP BOTH or REPLACE; running games hold their own copy and are not touched |

If there are several matches, the same number comes first, then the same version, then the first in list order.
REPLACE applies only to the file shown. The program checks it again and removes it only after the new copy is safe.

### 6.4 From a link

The player pastes a link; the program shows the address and asks; loads into a file beside the folder; then the way of 6.3. It never starts what it has loaded, never loads by itself, never looks for a newer version,
and registers no kind of link with the system.

**What is needed on a server: nothing of ours.** Any address that gives the file by https does. The official campaigns come with the program; later ones can lie beside the program's releases on
GitHub, where a file may have up to 2 GiB and neither the size of a release nor the traffic is limited ([documentation](https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases), read
2026-12-24). The player gets them by the same link function, so S58 is met without a server that has to be looked after.

**How it is loaded over https: decided, way A** (S107, 2026-12-24, #464). What was compared, looked up on 2026-12-24:

| Way | For it | Against it |
|---|---|---|
| **A. The system's own functions**: WinHTTP on Windows ([documentation](https://learn.microsoft.com/en-us/windows/win32/winhttp/about-winhttp)); on Linux the libcurl the distribution keeps up to date, looked up at run time | nothing foreign in our program; the system repairs holes; WinHTTP shares no cookies and no passwords with the browser and by default follows no redirect from https to http ([options](https://learn.microsoft.com/en-us/windows/win32/winhttp/option-flags)) | two small pieces of code to test; a Linux without libcurl shows a sentence and the folder |
| B. libcurl inside our program on both | one piece of code; licence like MIT ([text](https://raw.githubusercontent.com/curl/curl/master/COPYING)); newest version 8.24.0 of 2026-12-09 ([changes](https://curl.se/changes.html)) | 258 published faults so far, 19 on 2026-12-09 alone, none of those above "medium" ([list](https://curl.se/docs/security.html)): each time a new release of ours is due; it also needs a library for encryption on Linux |
| C. No loading in the game: the browser loads, the player drops the file on the window | nothing to build, nothing to attack | not what S63 says |

Rules for the request, the same on Windows and Linux: only `https`; no name or password in the address; at most five redirects, each looked at like a new address; no address of the own computer or home network,
checked after the name was looked up; no cookies, no log-in, a neutral name of the program and nothing about the player; 64 MiB counted while loading, not believed from the header; ten minutes at most, one minute
without a byte ends it; certificate errors end it, there is no "anyway". (The list follows libcurl's own [security advice](https://curl.se/libcurl/c/libcurl-security.html), read 2026-12-24.)

### 6.5 Think like an attacker

| Attack | Answer |
|---|---|
| an archive that grows without end, or thousands of entries | limits before and while reading; growth |
| names with `..`, drive letters, links, two names that differ in case | nothing is unpacked; the names are compared with a short list of allowed forms |
| two entries at one place, a header that says something else than the list, data behind the end | refused: the entry list and each header must agree, entries may not overlap |
| a picture with false sizes | sizes are read before memory is taken; own pictures come only after their reader was tested with random data |
| JSON that is deep, huge or has numbers without end | the strict reader has limits today |
| a text that looks like a message of the program, or like an official campaign | texts of authors appear only in the author's places, under his name (a message in which nobody speaks has the title of the campaign before it, as one of a script; each further page of a message begins with who speaks, too); "official" is written by the program |
| a link to a router or to a program on the own computer | addresses of the home network are refused after the look-up, also after a redirect |
| a link to a page instead of a file | "this is a web page, not a campaign; use the link of the file itself" |
| a campaign that never ends or makes the game stand still | limits per turn exist; talks go only forward; the chart has no loops |
| a file inside that is none of the format's kinds, for example a save | refused: only the folders and endings of the format are allowed (6.1) |
| pictures or sounds of the original game inside | **not looked for (decided, S111):** one rule for mods and campaigns. The program does not judge where pictures and sounds come from; there is no list of known files and no comparison with the player's own copy. The checks for safety above stay. Our own campaigns, examples and pages hold nothing of the original, and we host nothing of others |
| **scripts** (S61) | they run in a closed room, only after the player has said yes to this very text ([`scripting.md`](scripting.md) section 9). The security check by somebody who did not write the step, which a release with scripts of others needs, was done on 2026-12-27 (`scripting.md`, end of section 9) |
| a file changed on its way | the number; official ones are known by it |

**Tests:** a set of bad archives made by our own tool (each row above one), the same archives as a fuzz seed for reader, package and campaign together; a small https server in the test with redirects, endless
answers, wrong lengths and wrong certificates; no test asks the internet. Before the first release with links: a security check by an agent that has not built it.

### 6.6 The same file in a network game

At the start everybody sends a list: version of the program, rules, and for the campaign (later mods) id, version and check number. The computer that decides (S46) compares and names who has what ("... has version 1.1.0,
number ...; needed is 1.2.0"). It sends no file (#465). Whoever has the wrong one gets the id, the version and the number to copy. One function for campaigns and mods.

## 7. What the sister plans get

| Plan | Needs from the format | What this plan gives, or asks of them |
|---|---|---|
| **Editor** (#288) | stable ids; a place in the chart (`at`); a `note` on everything, not only on events; a page for the start (3.6); one order of keys when writing; unknown keys of a newer version kept; mistakes that name the **element**, not only the line; a sentence for every condition and effect; everything editable without a script | the reader returns a path beside each line ("nodes, 3, goals, 1"), to be added in step 1 while it is cheap; talks as a page of their own; "test from here" uses the run of step 2 |
| **Mods** (#158) | the same archive rules, folder rules, check number, list, link, limits; the same head (`package`) | section 6.0; the layer is built once in step 8, without the word campaign in it |
| **Network** (#23) | effects and answers as commands; conditions that name an empire, never "who sits here"; the computer that decides evaluates, the others get news and talks as texts by key | exactly one human empire per map for now, as the reader demands today; several people in one campaign would be a new field later, nothing has to change for it now; 6.6 |
| **The first campaign** (#289) | the abilities of section 2 | names as placeholders or own names; effects by per cent replaced; every talk with a first answer a machine can take |
| **Tutorial** (#532) | guide, prepared start, no saving | stays as built there; its guide is one more part of a map that every campaign may use. Its steps end by conditions; those of 3.3 are open to it. A map with a guide shows no talk of 3.1 while a step waits: the order is guide first |
| **Scripts** (#159) | acts only through the orders of the campaign, reads through conditions | every new effect of 3.4 gets one function there; nothing here needs a script |

## 8. Risks, the largest first

1. **The first campaign is larger than the system that plays it.** It comes with all peoples at once (S108), so for a long time there is nothing to give away; that is wanted, 1.0 is in no hurry. The danger is another one:
   a gap in the format that shows up only near the end. Answer: each step is tried at once with the maps that ask most of it, whatever people they belong to, and step 13 goes galaxy after galaxy with a table of every map.
2. **Another leader pool with older data** (step 0): the galaxy is safe; a campaign must not rely on whether a leader of the game is officer or colony leader.
3. **Orders for fleets of the computer players** (step 9): the only step that reaches into rules which are proved equal to the original. Answer: only for marked ships, as held ships do it, and the same long tests.
4. **Strangers' files.** One archive layer, one review, no unpacking, no scripts before their check.
5. **The date that is only shown:** a place that is forgotten shows 3500. Answer: one function, and a test that looks through all screens of a map with another date.
6. **The guide on a map** (#532) is built; step 1 builds on it.
7. **A start with much left open has very many forms** (step 1b). Nobody can try them all by hand. Answer: the checks go through every race and the limits of every number, and what is open is few in the first campaigns.

## 9. Questions to the owner, and the answers

1. **Decided 2026-12-24 (S108). The first campaign in 1.0:** all thirteen peoples at once. 1.0 is in no hurry and comes out in a very good state, without beta tests (step 13).
2. **Decided 2026-12-24 (S107). Loading from a link:** with what the system has, WinHTTP on Windows and the libcurl of the system on Linux (6.4).
3. **Decided 2026-12-24 (S105, asked as Q64). The list:** one entry, then the page of the peoples. With an addition of the owner: a campaign sets which races can be played, its way may depend on the race, and it
   starts through the usual windows of a new game (#994, step 1b).
4. **Decided 2026-12-24 (S111). Pictures and sounds in campaigns of others:** the same rule as for mods, the program does not judge where they come from (6.5).

Everything else follows from what is decided or can be changed later without breaking a file.
