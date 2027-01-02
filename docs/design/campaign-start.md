# How a campaign starts: what is open, and ways by race (issue #994)

Status 2026-12-26: **built** (issue #994), but for what section 10 names. It is step 1b of [`campaign-next.md`](campaign-next.md). For authors there is a page with the forms and
examples only: [`../campaign-start-guide.md`](../campaign-start-guide.md); the sample is [`three-ways`](campaign-format/three-ways/campaign.json). Section 9 says what the critical reading before the
building changed.

**Decided by the owner (S105, 2026-12-24):** a campaign sets which races can be played; what happens may depend on the race, with several ways through one campaign; it starts through the usual windows
of a new game, and for each option the campaign says: fixed, a small choice, or free as in a normal game. Everything else on this page (names, forms, rules) is a proposal.

In short:

- **One way to write every option:** a value, a list or a lowest and a highest number, `"ask"`, or nothing.
- **One new condition, `chosen`,** asks for any of these options, the race above all. Ways, goals, texts and endings use it.
- **The question is asked once,** at the start. A map says `"as_chosen"` where it wants the answer.
- **A map with fixed stars leaves nothing open that would move them.** Some races move something too (measured); a fingerprint without the home planets notices it at the start (section 5).
- **The answers make a campaign without questions** (`settled()`): behind the start nothing knows that something was open, so goals, boxes, saves and later maps work as before.
- A file written before this loads and plays as it did, byte for byte.

## 1. The four forms

| Form | Means | In the window |
|---|---|---|
| a value: `"size": 1` | fixed | shown, quiet: a click changes nothing, the tooltip and a box say "Set by the campaign" |
| a list: `"size": [1, 2]`, or `{ "from": 2, "to": 6 }` for numbers | a choice among these | a click goes round these values only |
| `"ask"` | free as in a normal game | as always |
| left out | what it is today | quiet |

A list has at least two values, none twice; `from` is smaller than `to`. The first value of a list, and `from`, is the one the window begins with; `"begins_with"` may name another one:
`{ "from": 2, "to": 8, "begins_with": 5 }`. A single value in a list is a mistake with the sentence "write the value without brackets", so that there is one way to say *fixed*.

## 2. The options

Four places in the file; three of them exist.

| Where | Field | Values | Left out |
|---|---|---|---|
| `player` | `race` | 0 to 12, and `"own"` for an own race; `"ask"` = the 13 and an own one | a mistake, as today |
| | `own_race` | only with `"own"` or `"ask"`, see below | 10 picks, as in a normal game |
| | `ruler` | a text key = fixed; `"ask"` | a name of the race, nobody asks |
| | `banner` | 0 to 7; `"ask"` offers 13 when more than eight empires play, and `chosen` may ask for all of them | colour 0 |
| | `screens` | `"new_game"`: all windows, also when nothing is open; the ruler's name and the banner are the player's then, whatever stands beside it (the tutorial, #532) | only windows in which something is open |
| `difficulty` | `levels` (new) | `easy`, `normal`, `hard`: those the list offers | all three, as today |
| | `game_levels` | as today, one of the game's five levels for each of the three; or `"ask"`: the window offers all five, and the first two count as `easy`, the third as `normal`, the last two as `hard`. Not together with `levels` | as today |
| `rules` | `open` (new) | ids of the options a player may change, or `"ask"` for all of them. When a map has fixed stars, `"ask"` leaves out what changes the galaxy, and an id of that kind is a mistake | none |
| `choices` (new) | `size` | 0 to 3 | each map says it itself, as today |
| | `age` | 0 to 2 | the same |
| | `players` | 2 to 13, all empires with the player | the same |
| | `tech_level` | 0 to 2 | the same |
| | `tactical_combat`, `random_events`, `invaders` | `true`, `false`, `"ask"` | the same |

**`players` drawn by lot:** in a range or with `"ask"` the random number (#705) is one of the things a player can choose, as in the usual window. `{ "from": 3, "to": 6, "drawn": true }` leaves no choice: the window
shows the question mark, the plate below it and the tooltip its two numbers, the second no larger than what every first map that can come holds. The number is drawn from the seed of the run when the campaign begins, among those that fit into the galaxy, and nobody is told:
the page never holds it, and the log at its usual level says "a secret number of" (#2636, #2637). With "?" as one of several choices the plate shows the least and the most that can come, and the log names no number,
also when the player chose one by hand, because a game keeps only the number.

**An own race:** `"own_race": { "picks": 10, "give_back": 10, "closed": [ { "pick": 17 }, { "pick": 3, "options": [3] } ], "pictures": [1, 4, 6] }`

- `picks` 0 to 50, `give_back` 0 to 50: what the race may cost, and what its weak sides may give back.
- `closed`: picks that cannot be taken, by the number they have in the race: 0 the government (`options` 0 to 3), 1 to 9 the groups (`options` 1 to 3), 10 to 30 the abilities (no `options`, but pick 15 has 1 for the rich and -1 for the
  poor home). Without `options` the whole pick is closed. They look like picks that cost too much and say why.
- `pictures`: the races whose picture may be used. Left out: all.

**What a map does with it.** Every field that the start may leave open can say `"as_chosen"`:

```json
"galaxy": { "source": "generated", "seed": "random", "size": "as_chosen", "age": "as_chosen", "tech_level": "as_chosen" },
"game": { "tactical_combat": "as_chosen", "random_events": "as_chosen", "invaders": false },
"empires": [ { "id": "player", "control": "human" }, { "id": "rival", "control": "computer", "race": 7, "instead": 2 } ],
"others": "as_chosen"
```

- **`others`** (new) fills the map with nameless computer players up to the chosen number, or up to a number written there. The empires of the list are always on the map, so goals can speak of them; of the others no goal
  can speak, because they have no id. With `others` the list may hold the player alone. A campaign knows up to 13 empires and colours
  ([`more-empires.md`](more-empires.md) section 4.6).
- **`others` on a later, smaller map** takes as many as that galaxy holds.
- **`instead`** (new): the race of this empire when the player has taken the first one himself. It must not be the race of another empire of the map; that the player could take it, too, does no harm, for he has only one. An own race takes the race of its picture off the map, as in a normal
  game, so `instead` counts then too. `banner` needs no such field: the player's colour wins, and the empire takes the next free one.

**Asked once.** A later map uses `"as_chosen"` or its own value. It cannot open the windows again. *Why:* the story, the limits of what comes along and the save count on one answer; and nobody wants to set the galaxy
again in the middle of a campaign. If authors ask for it, a field at the map can be added later without breaking a file.

## 3. Ways by race

**The condition.** `{ "is": "chosen", "option": "race", "one_of": [2, 5] }` is true when the player plays one of these; `"own"` stands for an own race. An own race is **not** the race of its picture. The same condition asks for
every other option (`banner`, `game_level`, `size`, `age`, `players`, `tech_level`, `tactical_combat`, `random_events`, `invaders`), so there is one word and not eight. It is a fact of the whole run and may stand wherever a
condition stands, also inside a map. There it is taken out when the campaign begins: a goal "race 5, and four systems" is "four systems" for race 5, so it needs no sentence of its own in the goals window.

`{ "is": "race_pick", "pick": 17 }` or with `"options": [2, 3]` asks what the race can do, for the 13 and for own ones alike. Both ask for what was chosen at the start: a race that changes its picks in the
middle of a map does not change its story.

| Where it is used | How |
|---|---|
| the first station | `start` may be a list like the links of a station: `[ { "when": {...}, "to": "first_b" }, { "to": "first_a" } ]`. The first that fits is taken; the last one has no condition |
| ways | `when` of a link: the first link that fits the result and the answers |
| texts | `when` of a page of the briefing or of the epilogue |
| goals, failures, events | `only_if` (new). A goal that does not fit is not there: not shown, not counted, no points; an effect on it is left out, and a condition that asks for it is never true |

`only_if` is a word of its own because `when` of a goal is the goal itself. `when` in this table and `only_if` are decided when the campaign begins, so they may ask for `chosen`, `race_pick` and `difficulty`, also with
`all`, `any` and `not`. A flag or a counter may stand in `when` of links and pages since #1778, and waits there for the story ([`campaign.md`](campaign.md) section 21); in `only_if` and in `start` it is refused as "not yet". A condition of the map (treasury, war) is a mistake.

**One file or a series?** Both give the player the same thing, one entry and then the page of the peoples.

| | One file with ways by race | A series: one file for each people |
|---|---|---|
| good for | a story whose ways share most maps; one author | long stories, peoples that come later one by one |
| limits | all ways together: 200 stations, 5000 texts, 1 MiB of text in a language | the same for each people alone |
| race | `race` is a list, `start` a list | `race` is one value, `package.series` says the place |

**The page of the peoples** (S105) comes with the series, step 13 of [`campaign-next.md`](campaign-next.md). Until then the usual race window stands at its usual place, after the options and the rules, in every
campaign: the races that cannot be chosen are dark, and a sentence stands in the place of their portrait.

## 4. Three examples

The numbers of the races are made up like everything else here. B is close to the sample [`three-ways`](campaign-format/three-ways/campaign.json), which can be played. C uses `home` and `series`, which are not built.

**A. As free as a normal game,** with a task. The shortest file that leaves everything open:

```json
{
  "start": "map",
  "player": { "race": "ask", "ruler": "ask", "banner": "ask" },
  "difficulty": { "game_levels": "ask" },
  "rules": { "preset": "recommended", "open": "ask" },
  "choices": {
    "size": "ask", "age": "ask", "tech_level": "ask", "players": "ask",
    "tactical_combat": "ask", "random_events": "ask", "invaders": "ask"
  },
  "nodes": [
    {
      "id": "map", "kind": "map", "title": "map.title",
      "galaxy": { "source": "generated", "seed": "random", "size": "as_chosen", "age": "as_chosen", "tech_level": "as_chosen" },
      "game": { "tactical_combat": "as_chosen", "random_events": "as_chosen", "invaders": "as_chosen" },
      "empires": [{ "id": "player", "control": "human" }],
      "others": "as_chosen",
      "goals": [{ "id": "first", "need": "required", "when": { "is": "owns_systems", "who": "player", "count": 8 } }],
      "links": [{ "on": "won", "to": "end" }]
    },
    { "id": "end", "kind": "ending", "title": "end.title", "result": "victory" }
  ]
}
```

**B. Three peoples and an own one, two beginnings, one end.** One file. The player meets the page of the peoples with four signs, then a window with the level, the size and the number of players, then his name and colour:

```json
{
  "start": [
    { "when": { "is": "chosen", "option": "race", "one_of": [2] }, "to": "first_b" },
    { "to": "first_a" }
  ],
  "player": {
    "race": [2, 4, 9, "own"],
    "own_race": { "picks": 6, "closed": [{ "pick": 17 }] },
    "ruler": "ask", "banner": "ask"
  },
  "choices": { "size": [0, 1], "players": { "from": 3, "to": 5, "begins_with": 4 } },
  "nodes": [
    {
      "id": "first_a", "kind": "map", "title": "first_a.title",
      "galaxy": { "source": "generated", "seed": "random", "size": "as_chosen", "tech_level": 1 },
      "empires": [
        { "id": "player", "control": "human" },
        { "id": "rival", "control": "computer", "race": 9, "instead": 4 }
      ],
      "others": "as_chosen",
      "briefing": { "pages": [
        { "text": "first_a.box" },
        { "when": { "is": "chosen", "option": "race", "one_of": ["own"] }, "text": "first_a.box.own" }
      ] },
      "goals": [
        { "id": "hold", "need": "required", "when": { "is": "owns_systems", "who": "player", "count": 4 }, "hold_turns": 5 },
        { "id": "trade", "need": "optional",
          "only_if": { "is": "chosen", "option": "race", "one_of": [4] },
          "when": { "is": "treaty", "who": "player", "whom": "rival", "treaty": "trade" } },
        { "id": "learn", "need": "optional",
          "only_if": { "is": "race_pick", "pick": 3, "options": [2, 3] },
          "when": { "is": "technology", "who": "player", "number": 40 } }
      ],
      "links": [{ "on": "won", "to": "end" }]
    },
    {
      "id": "first_b", "kind": "map", "title": "first_b.title",
      "galaxy": { "source": "generated", "seed": "random", "size": 0, "tech_level": 0 },
      "empires": [{ "id": "player", "control": "human" }, { "id": "guests", "control": "computer" }],
      "goals": [{ "id": "hold", "need": "required", "when": { "is": "colonies", "who": "player", "count": 3 } }],
      "links": [{ "on": "won", "to": "first_a" }]
    },
    {
      "id": "end", "kind": "ending", "title": "end.title", "result": "victory",
      "epilogue": [
        { "text": "end.all" },
        { "when": { "is": "chosen", "option": "race", "one_of": [2] }, "text": "end.b" }
      ]
    }
  ]
}
```

**C. One people of a long story,** a file of a series. The stars are fixed, because the goals name them. Open are the level, the kind of battles, the name and the colour:

```json
{
  "package": { "id": "example.long-story.fifth", "series": { "id": "example.long-story", "title": "series.title", "place": 5 } },
  "start": "first_map",
  "player": { "race": 5, "ruler": "ask", "banner": "ask" },
  "difficulty": { "game_levels": { "easy": 0, "normal": 2, "hard": 3 } },
  "choices": { "tactical_combat": "ask" },
  "nodes": [
    {
      "id": "first_map", "kind": "map", "title": "first.title",
      "galaxy": { "source": "generated", "seed": 4711, "size": 1, "age": 1, "tech_level": 1 },
      "game": { "tactical_combat": "as_chosen", "random_events": false, "invaders": false },
      "empires": [
        { "id": "player", "control": "human", "home": "west" },
        { "id": "neighbour", "control": "computer", "race": 8, "banner": 3, "home": "east" }
      ],
      "places": [
        { "id": "west", "star": 3, "name": "place.west" },
        { "id": "east", "star": 9, "name": "place.east" },
        { "id": "middle", "star": 12, "name": "place.middle" }
      ],
      "goals": [{ "id": "reach", "need": "required", "when": { "is": "explored", "who": "player", "place": "middle" } }],
      "links": [{ "on": "won", "to": "end" }]
    },
    { "id": "end", "kind": "ending", "title": "end.title", "result": "victory" }
  ]
}
```

The file of the neighbour, another place of the same series, has the same seed and the same places. There the player is race 8 and sits at `east`, and race 5 is the computer's and sits at `west`. Both see the same stars from the other side.

`package` is shortened in C and left out in A and B, as are the fields that do not matter here.

**A long story with a way for each people** is a series of files like C. What may differ by people on a map that all share (words before and after it, a goal, a talk, messages, another map in its place, the last page) can be written with `when`, `only_if` and links, so
such a story fits into one file, too, as long as it stays within the limits ([`campaign-next.md`](campaign-next.md) section 2). The files of a series may also use the same star map, each from a home star of its own (section 5).

## 5. Fixed stars, and who sits where

**Measured 2026-12-24:** what does the race of an empire move in the galaxy of one seed? 728 starts of a small campaign of our own without a window, 60 seeds (36 small galaxies with two empires, 20 medium with three, 4 large with four), in each the player had
10 to 12 of the 13 races one after the other, the computer players the others, average start, level *normal*, data of version 1.31 in English. Compared star by star: place, colour, planets, find, guard, monster ship, wormhole, nebula.

| | Result |
|---|---|
| the same start twice | the same galaxy |
| which stars are homes, the names of all other stars, the nebulae | the same for every race, always |
| ten of the 13 races | change **nothing but their own home planet**, in each of the 10 to 60 galaxies they were tried in |
| the race with a rich home | something else is different in 24 of 60 galaxies |
| the race that needs no food | in 28 of 56 |
| the race that lives in water | in 4 of 50 |
| how much, when it happens | up to 18 stars: planets, finds, guards, wormholes; up to three stars stand somewhere else |
| the race of a computer player | the same effect (36 starts, the same three races) |
| galaxies that are the same for **all** races tried in them, but for the home planets | 20 of 60 |

*Why (read in the code):* these three traits make the generator draw once more, or leave out a draw, while it makes the homes, and everything after that gets other numbers. An own race with a poor home changes far less than one with a rich home (1 and 9 of 20 galaxies, step 0 of [`campaign-next.md`](campaign-next.md)). *Hypothesis, not measured:*
an advanced start depends on the races more strongly, because each empire settles planets by its own taste. Measured there too: other versions and languages of the
data make the same galaxy; size, age, number of players, an advanced technology level and nearly every galaxy option of the rules change it; no technology instead of average and
the three switches (battles by hand, events, invaders) do not; the difficulty is settled already (#958).

So for a map with a seed of its own:

1. `size`, `age`, `players`, `tech_level` and `others` must be values. `"as_chosen"` is refused: *"the map first_map has fixed stars (seed 4711), so its size cannot be chosen: write a number, or \"seed\": \"random\""*.
   Rules that change the galaxy cannot be opened while such a map exists.
2. **The seed has to fit every race that can come to the map.** The start compares the galaxy with the fingerprint in the file, for the race that was chosen. A map on which the race can be chosen needs the fingerprint
   that begins with **`3-`**: it leaves out the home planets. All maps with a seed that the run can still reach are made once before the first one and compared, so nobody hears of it after a victory. Measured: 0.005 seconds a small map, 0.03 the largest one; more than five are made step by step under a box that counts them. The program writes it into its log for every map it starts; the older kinds are a mistake there. When the galaxy is another one the player is told that it may be the race.
   An author tries every race with `--campaign-choices "race=5"`. A tool that does so by itself, and one that finds seeds that fit, belong to step 10 of [`campaign-next.md`](campaign-next.md).
3. *Not built:* **`"home": "place"`** of an empire, also of the player: it sits at this place, which must be one of the home stars of the galaxy. Without it the generator says who sits where, and the player always gets the first home. With it, two files of a
   series, or two maps of one file, show the same stars from different homes. *Hypothesis:* the galaxy stays the same, because the homes are made star by star and not empire by empire; rule 2 finds out if it does not.
4. **The number of empires is the same wherever the same stars are wanted.** It changes the galaxy, so files of a series that share a star map have equally many empires. That is the simple rule; section 9 has a proposal for more.
5. With `"seed": "random"` nothing of this counts, and no goal may name a star, as today.

## 6. The windows

The order of a new game stays: options, rules, race, own race, name, colour (`app/campaign_start.cpp`).

- A window in which nothing is open is **left out**. With nothing open at all the campaign starts as before. `"screens": "new_game"` shows all of them, with a guide or without: since what is set reacts to
  nothing, the guide that #1086 asked for is no longer needed. Where a guide that lets only the marked place react leads through windows with nothing open (the tutorial), they look as in every new game.
- What is fixed stands there **as it is**. The tooltip says "Set by the campaign", and so does a box after a click, left or right, for the tooltips can be switched off. A value that another race or
  answer would change (another first map) says "Depends on your other choices" instead (`set_by_the_way`).
- **Level:** always chosen in the list, which shows only the levels the campaign has. In the window it stands as a fixed thing. With `"game_levels": "ask"` it is the other way round: the list says that the next window asks for it.
- **Number of players:** the size of the galaxy may lower it, as in a normal game, but never below `from`; the number the player wished comes back with a larger galaxy or with rules that give more stars. The page begins with a number that fits, too. A race that leads to another, smaller first map takes as many
  as that one holds. Rules that leave too little room are not taken over: a box names both numbers. That counts for every first map that can come behind a story or a choice; the box says when it is another one than the page shows.
- **Rules:** a preset changes only what is open. When most rules are fixed, the open ones carry the words "your choice", and the list begins at the first of them.
- **An own race** has only the pictures it may have; with a single one the picture window is left out. What the campaign closes looks as if it cost too much, and a click says why. The button of the race used last is not offered, for it may not fit.
- **BACK and Escape:** each window leads back to the one before it and keeps what was chosen, the typed name too as long as the race and the picture stay the same (with one allowed picture another race makes it forgotten, too, #2638); behind the rules stands the page of the options, as in a new game. The first one leads to the main menu, as the question for the name does since #1213.
- **What was chosen is remembered** for START AGAIN (it is a part of the run), not for other campaigns and not for a normal game: neither its rules nor its options nor its last own race change.

## 7. The checks

All of them before the first start, by the reader, with file, line and value, in English and German (`campaign/src/start_reader.cpp`, `start_checks.cpp`). "Every race" means the ones that can be chosen, and `"own"` as one of its own.

| Checked | Sentence (example) |
|---|---|
| value out of range, twice, a list with one value | *line 9: "size" is 0 to 3, not 7* |
| `"as_chosen"` where nothing was asked | *line 31: the size is "as_chosen", but "choices" has no "size"* |
| an option that no map uses | warning: *line 12: "age" can be chosen, but no map uses it* |
| **every race has a way to an ending** | *race 9 can be chosen (line 6), but from the station first_a (line 40) no link leads on for it* |
| every race can win every map it can reach: a required goal that is there, an order that ends the map, or the usual victory | *the race 4 has no required goal here* |
| a required goal that is there but can never come true for a race, also by way of another goal, an event or a talk (#3047) | *the race 3 can never reach the goal hold*; a warning when something else wins the map |
| what wins a map hangs on picks, the difficulty or another answer | warning: *whether the race 3 can win here hangs on its picks or on another choice*. When everything is answered `lost_map` looks at every map the run can still come to; a box leads back to the race |
| the campaign's own rules exclude each other, and `open` is there | *the player may change the rules ("open"), so they must fit together: ...* |
| an empire has the race the player may take, without `instead`; or `instead` is the race of another empire of the map | *line 28: the player may be race 9 himself; write what the rival is then: "instead"* |
| a condition asks for a race nobody can choose | warning: *line 44: race 11 cannot be chosen, this is never true* |
| **every combination gives a galaxy**: the fewest players fit into every size allowed, with the rules that may be open; the empires of the list are not more than the fewest players | *13 players do not fit into a galaxy of size 0, which can be chosen (line 11)* |
| fixed stars, section 5: something open that moves them; a race to choose without the fingerprint `3-` | as there |
| an own race with nothing left to choose, or without any government | *line 7: with 0 picks and nothing to give back only the race without any pick is left* (a warning); *line 7: all four governments are closed* |

**How the ways are checked.** The chart is walked once for each race. Conditions on the race are decided; a condition on picks is open for all of them (those of the game's races stand in the player's data, which the reader does not have), but for a pick that is closed for own races.
From every station that can be reached one link must be sure to fit the victory, and every other result a link names; so the last link of a result has no condition, or its conditions leave no race out. 14 walks over at most 200 stations.

**Limits against damaged files:** lists have at most 14 values (`rules.open` 200, as `options`), `start` at most 14 links, conditions four levels, as elsewhere. Numbers are looked at before anything is made of them.

## 8. Save, replay, tests

- **What was chosen is part of the run**, in the section `CAMP`: `chosen <option> <value>`, for an own race `chosen picture` and `chosen picks` with its 31 numbers, `chosen rule +id` or `-id` for each rule the player changed; name and colour stand in the game as before. The lines are
  written only for options the campaign leaves open, so saves of older campaigns stay byte for byte as they are, and they load and go on. When loading, each value is held against the campaign again. The same check (`check_run`) stands before the first map, with more behind it (`check_new_run`): the lines are written and read
  once, and what no window offers is refused. So no run begins whose save would be refused. A rule that a later program retires is left out of the answers, as in every save. A program from before this step refuses a save with such a line, as it refuses the campaign.
- **The same choices and the same seed give the same game**, also in the replay. A number drawn by lot is drawn from the seed of the run.
- **Without windows** for tests and for authors: `--campaign FOLDER --campaign-choices "race=9,size=1,players=4"`, also `players=lot`, `race=own,picture=4,picks=2/0/1/...` and `rule=+id`. What is missing begins as the windows do. What is not allowed is refused with a sentence.
- **Tests:** `tests/campaign/start_test.cpp` (forms, mistakes in both languages, the walk, the answers, the run), `tests/app/campaign_start_data_test.cpp` (the windows of the sample there and back, an own race, saved and loaded, every race of the sample to its first station; needs
  the player's data), `tests/ui/campaign_start_screens_test.cpp` (what is set does not react). The fuzz target plays accepted campaigns with the first answers and with others. Classic knows none of it: it refuses campaigns, and without one no window changes.

**The editor** (#288) shows all of it on its page *who plays*: each option as a line with *fixed*, *a choice*, *free*. The guide leaves everything fixed but the name and the colour.

## 9. What the critical reading changed (2026-12-26)

The design was held against the code, the decisions, the tutorial and the saves before it was built.

| Point | What was wrong or open | Now |
|---|---|---|
| S57 ("the author sets the rules, the player chooses the difficulty") | `open` rules and a fixed level seemed to break it | S105 is the later word: the author decides for each option. Left out, both are as S57 says |
| `chosen` as a condition of the simulation | it would need a sentence for each option, a state in the save of every map, and a look at every place that reads the campaign | decided once: `settled()` makes a campaign without questions. The simulation knows no new condition |
| goals that are not there | an event may show or end such a goal, a condition may ask for it, and its effects may make a ship group others name | the effect is left out, the condition is never true, the group keeps its name and is never made |
| flags in `only_if` | they are known when a map is entered, not at the start | refused for now; a goal that hangs on a flag can ask for it in its `when` |
| `instead` "can be taken as well" | the example B of this page broke the rule itself | the player has one race only, so the rule is: not the race of another empire of the map |
| level in the list or in the window | two places for one question | always the list, but with `"ask"` always the window |
| the tutorial | its file says `banner: 2` and lets the player choose; with quiet windows its guide would point at places that do not react | `screens` keeps its meaning, the file and the pictures of the tutorial are untouched |
| fingerprints | those of today have the home planets in them, so every other race would be refused | the kind `3-` |
| the name of an own race | "the program does not keep it" is no longer so | the game keeps it, `{player_race}` says it, and it goes on to the next map |
| the check of every race against a seed | needs the player's data, which the reader does not have | at the start, for the race that was chosen; by hand with `--campaign-choices` |

## 10. Not built

1. **The page of the peoples and `series`:** step 13 of [`campaign-next.md`](campaign-next.md); `series` is an unknown field until then.
2. **`home`** (section 5, not in the schema either): refused with "is part of the format, but this version of the game cannot play it yet". It reaches into the making of a new game and nothing at the start needs it. An earlier version of this page had a word that made the stars independent of the
   races; the measurement showed that a fitting seed does the same. If later no seed can be found that fits all races and all wishes, the idea is there: draw the galaxy as if no race had any pick, then make each home planet fit.
3. **Another number of empires on the same stars.** The simple rule stands in section 5: equally many empires. *Proposal for more, if somebody needs it:* `"empty_homes": 1` in `galaxy`: so many home stars more are drawn than there are empires, and stay good planets without a colony.
4. **Tools:** one that tries every race on a map with fixed stars, one that finds seeds that fit (step 10).
5. Not on this page, because nothing has asked for it: several people in one campaign; a race that is chosen anew in the middle; the galaxy page of the rules window as an option of its own (it is opened with the rules).
