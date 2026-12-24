# How a campaign starts: what is open, and ways by race (issue #994)

Status 2026-12-24: **a format on paper, to be reviewed; nothing of it is built.** It is step 1b of [`campaign-next.md`](campaign-next.md).

**Decided by the owner (S105, 2026-12-24):** a campaign sets which races can be played; what happens may depend on the race, with several ways through one campaign; it starts through the usual windows
of a new game, and for each option the campaign says: fixed, a small choice, or free as in a normal game. Everything else on this page (names, forms, rules) is a proposal.

In short:

- **One way to write every option:** a value, a list or a lowest and a highest number, `"ask"`, or nothing.
- **One new condition, `chosen`,** asks for any of these options, the race above all. Ways, goals, texts and endings use it.
- **The question is asked once,** at the start. A map says `"as_chosen"` where it wants the answer.
- **A map with fixed stars leaves nothing open that would move them.** Some races move something too (measured); the check wants a seed that fits all of them. `home` says which empire sits at which home star (section 5).
- A file written before this loads and plays as it did, byte for byte.

## 1. The four forms

| Form | Means | In the window |
|---|---|---|
| a value: `"size": 1` | fixed | shown, quiet: a click does nothing, the tooltip says "set by the campaign" |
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
| | `banner` | 0 to 7; to 12 with more than eight empires | colour 0 |
| | `screens` | `"new_game"`: all windows, also when nothing is open (from the tutorial, #532) | only windows in which something is open |
| `difficulty` | `levels` (new) | `easy`, `normal`, `hard` | all three, as today |
| | `game_levels` | as today, one of the game's five levels for each of the three; or `"ask"`: the window offers all five, and the first two count as `easy`, the third as `normal`, the last two as `hard` | as today |
| `rules` | `open` (new) | ids of the options a player may change, or `"ask"` for all of them | none |
| `choices` (new) | `size` | 0 to 3 | each map says it itself, as today |
| | `age` | 0 to 2 | the same |
| | `players` | 2 to 13, all empires with the player | the same |
| | `tech_level` | 0 to 2 | the same |
| | `tactical_combat`, `random_events`, `invaders` | `true`, `false`, `"ask"` | the same |

**`players` drawn by lot:** in a range or with `"ask"` the random number (#705) is one of the things a player can choose, as in the usual window. `{ "from": 3, "to": 6, "drawn": true }` leaves no choice: the window
shows the question mark with its two numbers.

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
  can speak, because they have no id. With `others` the list may hold the player alone. Today a campaign knows eight empires and eight colours; this step lifts both to 13
  ([`more-empires.md`](more-empires.md) section 4.6).
- **`instead`** (new): the race of this empire when the player has taken the first one himself. An own race takes the race of its picture off the map, as in a normal
  game, so `instead` counts then too. `banner` needs no such field: the player's colour wins, and the empire takes the next free one.

**Asked once.** A later map uses `"as_chosen"` or its own value. It cannot open the windows again. *Why:* the story, the limits of what comes along and the save count on one answer; and nobody wants to set the galaxy
again in the middle of a campaign. If authors ask for it, a field at the map can be added later without breaking a file.

## 3. Ways by race

**The condition.** `{ "is": "chosen", "option": "race", "one_of": [2, 5] }` is true when the player plays one of these; `"own"` stands for an own race. An own race is **not** the race of its picture. The same condition asks for
every other option (`size`, `players`, `tech_level` and so on), so there is one word and not eight. It is a fact of the whole run and may stand wherever a condition stands, also inside a map.

`{ "is": "race_pick", "pick": 17 }` or with `"options": [2, 3]` asks what the race can do, for the 13 and for own ones alike. Both ask for what was chosen at the start: a race that changes its picks in the
middle of a map does not change its story.

| Where it is used | How |
|---|---|
| the first station | `start` may be a list like the links of a station: `[ { "when": {...}, "to": "first_b" }, { "to": "first_a" } ]`. The first that fits is taken; the last one has no condition |
| ways, choices | `when` of a link, `needs` of an option, as planned in step 1 |
| texts | `when` of a page of the briefing, a line of a talk, a paragraph of an ending |
| goals, failures, events | `only_if` (new): looked at once, when the map is entered. A goal that does not fit is not there: not shown, not counted, no points |

`only_if` is a word of its own because `when` of a goal is the goal itself. It may ask what is known before a map begins: `chosen`, `race_pick`, `flag`, `counter`, `difficulty`.

**One file or a series?** Both give the player the same thing, one entry and then the page of the peoples.

| | One file with ways by race | A series: one file for each people |
|---|---|---|
| good for | a story whose ways share most maps; one author | long stories, peoples that come later one by one |
| limits | all ways together: 200 stations, 5000 texts, 1 MiB of text in a language | the same for each people alone |
| race | `race` is a list, `start` a list | `race` is one value, `package.series` says the place |

**The page of the peoples** takes the place of the usual race window when the campaign belongs to a series, or when its `start` is a list that asks for the race. It comes **first**, before the other windows. In all other campaigns the usual
race window stands at its usual place, after the options.

## 4. Three examples

The numbers of the races are made up like everything else here.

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

*Why (read in the code):* these three traits make the generator draw once more, or leave out a draw, while it makes the homes, and everything after that gets other numbers. *Hypotheses, not measured:* an own race with a poor home does the same as one with a rich home;
an advanced start depends on the races more strongly, because each empire settles planets by its own taste; other versions of the data behave alike. Size, age, number of players, technology level and the galaxy options of the rules change
everything; the three switches (battles by hand, events, invaders) do not go into it, and the difficulty is settled already (#958).

So for a map with a seed of its own:

1. `size`, `age`, `players`, `tech_level` and `others` must be values. `"as_chosen"` is refused: *"the map first_map has fixed stars (seed 4711), so its size cannot be chosen: write a number, or \"seed\": \"random\""*.
   Rules that change the galaxy cannot be opened while such a map exists.
2. **The seed has to fit every race that can come to the map.** Nothing new is written for it. The tool, and the start for the race that was chosen, make the galaxy and compare it, without the home planets, with the fingerprint in the file; the tool does it for every
   race that can be chosen, for own races once for each mix of the traits that matter (rich or poor home, no food, water). *"with the seed 4711 race 8 gets another galaxy than race 5: 6 stars are different. Take another seed."* The tool that finds maps (step 10
   of [`campaign-next.md`](campaign-next.md)) offers only seeds that fit. New is only a fingerprint that leaves out the home planets.
3. **`"home": "place"`** of an empire (new), also of the player: it sits at this place, which must be one of the home stars of the galaxy. Without it the generator says who sits where, and the player always gets the first home. With it, two files of a
   series, or two maps of one file, show the same stars from different homes. *Hypothesis:* the galaxy stays the same, because the homes are made star by star and not empire by empire; rule 2 finds out if it does not.
4. **The number of empires is the same wherever the same stars are wanted.** It changes the galaxy, so files of a series that share a star map have equally many empires. That is the simple rule; section 9 has a proposal for more.
5. With `"seed": "random"` nothing of this counts, and no goal may name a star, as today.

## 6. The windows

The order of a new game stays: options, rules, race, own race, name, colour. In front stands the page of the peoples where there is one, and it takes the place of the race window.

- A window in which nothing is open is **left out**. With nothing open at all the campaign starts as today. `"screens": "new_game"` shows all of them.
- What is fixed stands there **as it is**, reacts to nothing and says "set by the campaign" in its tooltip and in the box of a right click.
- **Level:** the level alone opens no window, it is chosen in the list as today. When the options window is shown for something else, the level is chosen there, and the list has one button START instead of three. The window shows the game's picture for the level, and goes round the levels the campaign allows.
- **Number of players:** the size of the galaxy may lower it, as in a normal game, but never below `from`.
- **BACK and CANCEL:** each window leads back to the one before it and keeps what was chosen; the first one leads back to the list.
- **What was chosen is remembered** for START AGAIN, not for other campaigns and not for a normal game.

## 7. The checks

All of them before the first start, by the reader, with file, line and value. "Every race" means the ones that can be chosen, and `"own"` as one of its own.

| Checked | Sentence (example) |
|---|---|
| value out of range, twice, a list with one value | *line 9: "size" is 0 to 3, not 7* |
| `"as_chosen"` where nothing was asked | *line 31: the size is "as_chosen", but "choices" has no "size"* |
| an option that no map uses | warning: *line 12: "age" can be chosen, but no map uses it* |
| **every race has a way to an ending** | *race 9 can be chosen (line 6), but from the station first_a (line 40) no link leads on for it* |
| every race has a required goal on every map it can reach | *on the map first_a race 4 has no required goal* |
| an empire has the race the player may take, without `instead`; or `instead` can be taken as well | *line 28: the player may be race 9 himself; write what the rival is then: "instead"* |
| a condition asks for a race nobody can choose | warning: *line 44: race 11 cannot be chosen, this is never true* |
| **every combination gives a galaxy**: the fewest players fit into every size allowed, with the rules that may be open; the empires of the list are not more than the fewest players | *13 players do not fit into a galaxy of size 0, which can be chosen (line 11)* |
| fixed stars, section 5: something open that moves them; a seed that does not fit every race; a `home` that is no home star, or two empires at one | as there; *the place middle is star 12, which is no home star; the home stars of this galaxy are 3 and 9* (seen when the galaxy is made, by the tool and at the start) |
| an own race with nothing left to choose, or without any government | *line 7: with 0 picks and nothing to give back only the race without any pick is left* (a warning); *line 7: all four governments are closed* |

**How the ways are checked.** The chart is walked once for each race. Conditions on race and picks are decided, everything else counts as possible; for an own race a condition on a pick counts as possible too, unless the pick is closed. 14 walks over at most
200 stations. So the check may let a way pass that a story never opens, but never refuses one that can be gone.

**Limits against damaged files:** lists have at most 14 values (`rules.open` 200, as `options`), `start` at most 14 links, conditions four levels, as elsewhere. Numbers are looked at before anything is made of them.

## 8. Save, replay, tests

- **What was chosen is part of the run**, in the section `CAMP`: `chosen <option> <value>`, for an own race `chosen picks` with its 31 numbers, and the name and colour as today. The lines are written only for options the campaign leaves open, so saves of
  older campaigns stay as they are. When loading, each value is held against the campaign again.
- **The same choices and the same seed give the same game**, also in the replay. A number drawn by lot is drawn from the seed of the run.
- **Without windows** for tests and for authors: `--campaign FOLDER --campaign-choices "race=9,size=1,players=4"`. What is missing begins with the first value. What is not allowed is refused with the sentence of the check.
- **Tests:** each option in each form; every wrong value once; each check of section 7 with a file that breaks it; every race of sample B from the start to its ending by a script; saved and loaded behind each window and on each map; the samples of
  today byte for byte as before; a normal new game pixel for pixel as before; windows in English and German; damaged files through the fuzz target. Classic knows none of it.

**Size and order:** (1) format, checks, start with `--campaign-choices`, condition and ways, sample B: M to L. (2) the windows and the page of the peoples: M. Before (1): the repairs of #898 and the guide of #532 on main, and step 1 of [`campaign-next.md`](campaign-next.md) (links and
endings by condition), or both are built together.

**The editor** (#288) shows all of it on its page *who plays*: each option as a line with *fixed*, *a choice*, *free*. The guide leaves everything fixed but the name and the colour.

## 9. For the review

1. **One word `chosen`** for all options, instead of a condition for each: shorter to learn, but its sentence in the goals window has to be built for each option.
2. **Asked once** (section 2). The brief left it open whether a later map may ask again.
3. **An own race is not the race of its picture** (section 3). A story for race 5 therefore does not open for an own race with that picture, unless the author writes `"own"`.
4. **`home`** (section 5) is the only place where this step reaches into the making of a new game. An earlier version of this page had a word that made the stars independent of the races; the measurement showed that a fitting seed does the same without it. If later no seed can be found
   that fits all races and all wishes, the idea is there: draw the galaxy as if no race had any pick, then make each home planet fit.
5. **Another number of empires on the same stars is open.** The simple rule stands in section 5: equally many empires. *Proposal for more, if somebody needs it:* `"empty_homes": 1` in `galaxy`: so many home
   stars more are drawn than there are empires, and stay good planets without a colony. It reaches a little further into the making of a new game, so it belongs to step 10 of [`campaign-next.md`](campaign-next.md) and is not needed for this step.
6. **The name of an own race:** the program does not keep the name typed in that window today (read in the code), so `{player_race}` could only say the name of the picture's race. It has to be kept in the run, or the texts of an author read wrongly.
7. Not on this page, because nothing has asked for it: several people in one campaign; a race that is chosen anew in the middle; the galaxy page of the rules window as an option of its own (it is opened with the rules).
