# For makers of campaigns: what the player chooses, at the start and in the story

[Deutsch](campaign-start-guide.de.md)

A campaign can fix everything, leave a few things open, or be as free as a normal new game. This page has the forms and examples; the reasons
stand in [`design/campaign-start.md`](design/campaign-start.md), the rest of the format in [`design/campaign.md`](design/campaign.md). A campaign to copy from:
[`three-ways`](design/campaign-format/three-ways/campaign.json); for a story that branches: [`three-endings`](design/campaign-format/three-endings/campaign.json); for goals that count battles, losses and hunger (section 9): [`the-count`](design/campaign-format/the-count/campaign.json); for people who speak in the rooms of the game (section 10): [`the-visitors`](design/campaign-format/the-visitors/campaign.json); for maps into which money, technologies and leaders come along (section 13) and in which research has limits (section 14): [`the-caravan`](design/campaign-format/the-caravan/campaign.json). **Your first campaign?** Begin with [`campaign-first.md`](campaign-first.md).

**Try it:** put the folder of your campaign into `campaigns` beside your saves, or start it with `openmoo2 --campaign FOLDER`. As one file to give away: section 15. A mistake is told with file, line and value, in
the language of the game, English or German; the program goes on only when there is none. `openmoo2-tool campaign check FOLDER` tells the same and changes nothing;
`campaign format` writes your files tidily, too ([`tools/campaign.md`](tools/campaign.md)). Three mistakes only the game itself can tell, with its data: the name of a star that
is too wide, a page of the guide that is too long for its box, and a star that the galaxy does not have. Which number is which race: `openmoo2-tool campaign numbers race`.
In the campaign editor, **Check** (or F7) shows every mistake and gap at once and leads to the place where you change it; what only your files can say stands there with file and line. **F6** shows all texts with two languages side by side, and writes them as a table for somebody who translates for you.
What goals and events cannot say, a script can: [`modding/scripts.md`](modding/scripts.md).

## 1. Fixed, a few, free

Every option is written in one of these ways:

| You write | The player |
|---|---|
| `"size": 1` | cannot change it; it says "Set by the campaign" |
| `"size": [1, 2]` | chooses between these; the first one is where the window begins |
| `"players": { "from": 3, "to": 6, "begins_with": 4 }` | chooses a number, or "?" for one by lot |
| `"players": { "from": 3, "to": 6, "drawn": true }` | cannot choose: the number is drawn, and nobody is told |
| `"size": "ask"` | is as free as in a normal new game |

A window in which nothing is open is left out. With `"screens": "new_game"` in `player` all of them are shown.

**A value of the first map that is not the same for every race** (or every other answer) cannot be shown before the race is chosen. The page of the options then says "Depends on your
other choices" instead of "Set by the campaign".

## 2. Where the options stand

```json
"player": { "race": [2, 4, 9, "own"], "ruler": "ask", "banner": "ask" },
"difficulty": { "levels": ["easy", "normal"] },
"rules": { "preset": "recommended", "open": ["opt.galaxy.no_wormholes"] },
"choices": { "size": [0, 1], "players": { "from": 3, "to": 5 }, "tactical_combat": "ask" }
```

| Field | Values |
|---|---|
| `player.race` | 0 to 12, `"own"` for a race of the player's own |
| `player.ruler` | the key of a text, `"ask"`, or nothing: one of the names of the race |
| `player.banner` | 0 to 7 |
| `difficulty.levels` | which of `easy`, `normal`, `hard` the list offers |
| `difficulty.game_levels` | which of the game's five levels each of them is, or `"ask"`: the player takes one of the five himself |
| `rules.open` | the ids of the rules the player may switch ([`design/rule-options.md`](design/rule-options.md)), or `"ask"` for all. What an own race may cost is never among them: `own_race` says it. One step of a setting of the galaxy opens its other steps, too. Half and three quarters of the stars have to be named (`opt.galaxy.half_stars` or `opt.galaxy.three_quarter_stars`), because fewer empires have room then |
| `choices.size` | 0 small to 3 huge |
| `choices.age` | 0 rich in minerals, 1 average, 2 rich in life |
| `choices.players` | 2 to 13, the player included |
| `choices.tech_level` | 0 before the warp drive, 1 average, 2 advanced |
| `choices.tactical_combat`, `random_events`, `invaders` | `true`, `false` |

**What you leave open must fit together, whatever the player takes:**

- Two rules that exclude each other (fewer and more planets) are a mistake as soon as `open` is there. Take one away with a minus: `"options": ["-opt..."]`.
- The empires of every map must have room with every rule that may be open. If ten empires need `opt.galaxy.half_more_stars`, do not open the number of stars.
- `opt.galaxy.shape_16_9`, `opt.galaxy.shape_21_9` and `opt.galaxy.shape_32_9` belong together: one of them in `open` opens the shape of the galaxy. With `"ask"` it is open too, unless a map has stars of its own.

**A map takes the answer** with `"as_chosen"`. What it does not take stays as you write it there:

```json
"galaxy": { "source": "generated", "seed": "random", "size": "as_chosen", "age": 1 },
"game": { "tactical_combat": "as_chosen" },
"empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer", "race": 9, "instead": 4 }],
"others": "as_chosen"
```

- **`others`** adds empires without a name until there are as many as chosen, or as many as you write: `"others": 5`. No goal can speak of them.
- **`instead`** is what the rival is when the player has taken his race. The reader says where you need it.

## 3. A race of the player's own

```json
"player": {
  "race": ["own", 2],
  "own_race": { "picks": 6, "give_back": 4, "closed": [{ "pick": 17 }, { "pick": 3, "options": [3] }], "pictures": [1, 4, 6] }
}
```

`picks` is what it may cost, `give_back` what its weak sides may give back (10 each when left out, 50 at most). Both hold for the whole race, also for what the race of the picture brings along. Leave room for a government: when no race fits, the button for an own race stays dark, and a campaign that has nothing else does not begin. `closed` takes picks away:

| `pick` | What it is | `options` |
|---|---|---|
| 0 | the government | 0 to 3, as they stand in the window from the top |
| 1 to 9 | the groups: growth, food, industry, research, money, defence and attack of ships, ground troops, spies | 1 to 3, from the top; without `options` the whole group |
| 10 to 14 | the abilities, from the top | none |
| 15 | the home | 1 rich, -1 poor |
| 16 to 30 | the abilities behind the two homes | none |

## 4. Another way for each race

Two conditions ask for what was chosen. They may stand wherever a condition stands, also inside `all`, `any` and `not`.

```json
{ "is": "chosen", "option": "race", "one_of": [2, 5] }
{ "is": "race_pick", "pick": 4, "options": [2, 3] }
```

The first one also asks for `banner`, `game_level`, `size`, `age`, `players`, `tech_level`, `tactical_combat`, `random_events` and `invaders`. A race of the player's own is `"own"`, not
the race of its picture.

| You want | You write |
|---|---|
| another beginning | `"start": [{ "when": {...}, "to": "shelter" }, { "to": "market" }]`; the last one has no `when` |
| another way after a map | `"links": [{ "on": "won", "when": {...}, "to": "b" }, { "on": "won", "to": "a" }]` |
| a page of the briefing or of the ending | `{ "when": {...}, "text": "home.shelter" }` |
| a goal, a defeat or an event | `"only_if": {...}` beside its `when` |

**Every race needs a way to an ending**, and something that wins every map it comes to: a required goal, an event or a goal with `end_map`, or the usual victory. The reader walks through the
campaign once for each race and names the station where one is stuck, and a required goal that is there for a race but can never come true for it (a `when` that asks for another race). What hangs on
picks, on the difficulty or on another answer it cannot know: then it only warns, and the program looks again when the player has chosen. If a map that is still ahead cannot be won with these
answers, a box says so and the player goes back to the race; `--campaign-choices` ends with the same sentence.

## 5. A story that branches

Between two maps the story can go on without one. Two kinds of stations do that:

```json
{
  "id": "letter", "kind": "sequence", "title": "letter.title",
  "steps": [{ "show": "text", "text": "letter.one" }, { "show": "text", "when": {...}, "text": "letter.two" }],
  "then": [{ "do": "add", "variable": "trust", "value": 1 }],
  "links": [{ "when": { "is": "counter", "variable": "trust", "at_least": 5 }, "to": "harbour" }, { "to": "tower" }]
},
{
  "id": "crossing", "kind": "choice", "title": "crossing.title", "text": "crossing.text",
  "options": [
    { "id": "share", "text": "crossing.share", "then": [{ "do": "add", "variable": "trust", "value": 3 }], "to": "letter" },
    { "id": "build", "text": "crossing.build", "needs": { "is": "flag", "variable": "full_chest" },
      "needs_text": "crossing.build.closed", "to": "storm" }
  ]
}
```

| You want | You write |
|---|---|
| something to remember | `"variables"` at the top: `{ "id": "beaten", "type": "flag" }` is yes or no, `{ "id": "trust", "type": "counter", "min": 0, "max": 10, "start": 1 }` a number |
| to change it on a map | `then` of a goal or an event: `{ "do": "set_flag", "variable": "beaten", "value": true }` or `{ "do": "add", "variable": "trust", "value": -2 }` |
| to change it between two maps | the same in `then` of a sequence or an option. Nothing else is possible there; ships and money come with `at_start` of the next map |
| that the player sees a number | `"show": "count.trust"` in the counter: the text with its name. It stands beside the map (wide window) and in the window of the goals. With `"bar": true` a bar stands beside the number, full at `max`, which must be above 0; below 0 it goes to the left |
| a way that hangs on it | `when` of a link, with `flag`, `counter` or `difficulty`, also `chosen` and `race_pick`. **The first link that fits is taken, and the last one has no `when`** |
| a page that hangs on it | `when` of a page of the briefing or the epilogue, or of a step |
| an option that is not always open | `needs`, and `needs_text` says why it is closed. It stays in sight, dim. One option at least has no `needs` |
| a defeat that leads on | `{ "on": "lost", "to": "retreat" }`; without it the player tries the map again, and the flags and counters that the lost map changed are as before |

- **What happened on a map** (a war, a treasury, a goal) no way can ask for: let a goal or an event there set a flag.
- **A choice has two to six options,** a sequence up to 100 steps. A long text turns its pages by itself; a line `---` begins a new one where you want it.
- **The story can begin before the first map.** Its texts can name `{ruler}` and `{player_race}` then, but no place and no empire: there is no galaxy yet.
- **Nothing goes round:** every way leads on, so every story has an end. A station nobody reaches is a warning.
- **The player may stop at every station** and goes on there later; you need not do anything for it. A sequence he left in the middle is told again from its first step, and its `then` happens
  once, at its end. He may also begin again at every station he has reached, as a new run.
- **To try the end without playing the beginning,** play up to it once. Then choose your campaign in the list, press **Stations** and begin at the station you want. A run keeps the files it was begun with: after a change of your
  campaign the old run still plays the old text, so begin a new one to see the new one.

## 6. Maps with stars of their own

A map with `"seed": 4711` is the galaxy you have seen, and your goals name its stars. So its size, age, technology level and number of empires cannot be open, nor a rule that changes the galaxy.

**The race can be open,** but three of the thirteen, the ones with a rich home, without a need for food or living in water, may move other stars and planets, too. So:

1. Start the map once with each race, and let the program write a detailed log: `openmoo2 --campaign FOLDER --campaign-choices "race=5" --log-file campaign.log`.
2. This log has a line `campaign map ...: fingerprint 2-..., without the home planets 3-...`. The part from `3-` on must be the same for all of them. If not, take another seed.
   These lines are there for **every** map with a seed that the race can reach, also for the later ones: the program makes them all once when the campaign begins.
3. Write that one into the map: `"fingerprint": "3-..."`. The program then notices it when somebody's galaxy is another one, and says so before the first map, not after a victory.

## 7. Without the windows

`--campaign-choices` answers what the windows would ask, for trying things out: `"race=9,size=1,players=4,tactical_combat=false"`. Also `players=lot`, `game_level=3`, `rule=+opt.galaxy.no_wormholes`,
and for an own race `race=own,picture=4,picks=...` with the 31 numbers a save of such a campaign shows. What you leave out is as the windows begin. The answers count for this one start. What the windows would not let you choose is refused with a sentence: a level or a value
the campaign does not have, more empires than the first galaxy holds, an own race that costs or gives back too much, two rules that exclude each other. A step of a galaxy setting takes the place of the one before.

## 8. Limits

| | At most |
|---|---|
| values of a list, ways of `start` | 14 |
| ids in `rules.open` | 200 |
| empires on a map | 13; the smallest galaxy holds 8, with fewer stars by its rules only 6 or 3, with more stars more |
| options of a choice, steps of a sequence | 6, 100 |
| scenes, lines of one, answers of one, lines of a reply | 200, 40, 6, 40 |
| effects of all answers that one map can show, together | 2000 |
| the same of all maps and sequences together; a scene counts for each of them that shows it | 50000 |
| conditions (`needs`) in the answers of all maps and sequences together, counted the same way | 100000 |
| conditions inside conditions | 4 levels |

A flag or a counter cannot be asked for in `start` and `only_if` yet: these are decided when the campaign begins. A goal can ask for one in its `when`.

## 9. What a map counts

A goal, a failure or an event can ask for what has happened **since the start of this map**, or for what is there now. The sample [`the-count`](design/campaign-format/the-count/campaign.json) uses most of it.

| Condition | Fields (in brackets: may be left out) | True when |
|---|---|---|
| `battle_won`, `battle_lost`, `battle_fought` | `who`, (`whom`, `place`, `count`) | so many battles, against `whom`, at `place` |
| `ships_lost`, `ships_destroyed` | `who`, (`whom`, `hull`, `count`) | so many ships; with `hull` only warships of this class or larger |
| `colonies_lost` | `who`, (`count`) | so many colonies |
| `thefts` | `who`, (`whom`, `count`) | `who` has stolen so many technologies, from `whom` |
| `spies_lost`, `spies_caught` | `who`, (`count`) | so many own spies lost, foreign ones caught |
| `hungry_turns` | `who`, (`count`) | in so many turns a colony lacked food |
| `technologies` | `who`, `count`, (`"since": "start"`) | so many known; with `since` only those that came on this map |
| `ships`, `ships_moving` | `who`, (`count`; `ships` also `hull`) | so many ships, anywhere or under way between stars, now |
| `troops_at` | `who`, (`place`, `count`) | so many units on the ground, now |
| `self_fed` | `who` | every colony makes the food it eats, now. Often true in the first turn already |
| `guard_gone` | `place` | no monster and no guardian is at the star, now. Where there never was one it is true at once |

`count` left out means 1. It may be one number for each level, as everywhere.

- **Against the start:** `colonies`, `population` and `owns_systems` take `"of_start": 150` instead of their number: per cent of what it was at the start, after `at_start`. `colonies` and `population` also take a `place`.
  50 more per cent are 150; with 100 or less it is true at once, and the check warns. Where nothing was there at the start, one is wanted.
- **This building or a better one:** `"number": [7, 8]`.
- **So many of these:** `{ "some": [ ..., ..., ... ], "count": 2 }`.
- **"Lose no ship":** `"when": { "not": { "is": "ships_lost", "who": "you" } }` with `"hold_turns": 40`: for the first 40 turns. Without `hold_turns` it is reached after the first turn, for nothing has been
  lost by then; the check warns. A count never goes back, so such a goal cannot be reached any more once a ship is lost. The player reads "in the first 40 turns", and after the loss
  "no longer possible". If it is a **required** one, let the map be lost then: the same condition without `not` in `failures`; the check warns when nothing ends the map.
- **The player sees the numbers:** "Destroy 5 ships (now 2 of 5)" in the goals, and how near a failure is. Of another empire only the sentence is shown.

**What counts, and what does not:**

| | |
|---|---|
| battle | the same whether it is fought by hand, by the computer or broken off: its result counts, once. For whoever attacked and whoever was attacked. When both sides are gone or part, nobody has won: only `battle_fought` |
| no battle | an attack on a colony without ships and without a base, fighters, missiles or beams. Unarmed ships that are lost there are counted all the same |
| lost ship | shot down, captured, left behind unarmed, without a place to flee to, taken by an event on its way. Colony ships, outpost ships and transports, too |
| not lost | scrapped, sold for want of money, in the dock for a refit, used up by a settlement or a landing, fled and alive, taken away by your own effects, gone with an empire that ends |
| destroyed ship | what a battle has taken from the other side: also a captured ship, and one that finds no way home after it. Monsters and invaders count, too, as long as there is no `whom` |
| lost colony | invaded, taken by mind control or a rising, bombed out, destroyed. Also when its star explodes. Not: given away in a treaty, a system a computer empire surrenders in a battle, left by its own people. An outpost is none |
| theft | the true thief, also when another empire is blamed. A sabotage is none. So a goal about thefts of a rival may tell the player more than the reports do |
| spies | caught by guards or by a leader; also guards that foreign spies have killed. Not: spies that come home |
| hungry turn | the turn's report says that a colony starves for want of food. Two hungry colonies are one turn. Where so little is missing that the people still grow, the game reports nothing, and nothing is counted |

A map on which nothing asks for these counts does not count.

Several people at one computer: every empire has its own counts, `who` names it.

## 10. Somebody speaks

In the rooms the game has: on a map with an event, between two maps with a step. The sample [`the-visitors`](design/campaign-format/the-visitors/campaign.json) uses each room.

**A scene** is a talk. The player listens, and he can answer when it has `answers` (below). It stands in the list `scenes` at the top of the file, so maps and sequences share it:

```json
"scenes": [
  {
    "id": "offer",
    "room": { "scene": "audience", "race": 5 },
    "talk": [
      { "by": "rival", "text": "offer.one" },
      { "by": { "leader": 12 }, "when": { "is": "flag", "variable": "met_before" }, "text": "offer.two" },
      { "by": { "name": "clerk.name" }, "text": "offer.three" }
    ]
  }
]
```

| Field | Values |
|---|---|
| `room` | `{ "scene": "audience", "race": 5 }`, `{ "scene": "news" }`, `{ "scene": "invaders" }`, `{ "scene": "council", "race": 9 }` (without `race` the empty hall), `{ "scene": "leader", "leader": 12 }`; left out: the usual box |
| `talk` | 1 to 40 lines |
| `by` | the `id` of an empire of the map (the name of its people is shown), `{ "leader": 0 to 66 }`, `{ "name": "a.text" }` for somebody of your own, who has no portrait; left out: only the words |
| `when` | the line is said only then; it asks for `flag`, `counter`, `difficulty`, `chosen`, `race_pick` |

| You want | You write |
|---|---|
| a talk in the middle of a map | `{ "do": "scene", "scene": "offer" }` in `then` of an event or a goal, or in `at_start` |
| one before the briefing of a map | `"briefing": { "scene": "offer", "pages": [...] }`; `pages` may then be left out. They can hang on what was answered; what the map changes later does not change them |
| one between two maps | a step `{ "show": "scene", "scene": "offer" }` of a sequence |
| one line in a room between two maps | a step `{ "show": "game_scene", "scene": "news", "by": { "name": "speaker.name" }, "text": "evening.news" }`, with `race` or `leader` as in `room`. Steps behind each other in the same room are one talk |
| a clip of the game | a step `{ "show": "game_video", "clip": "defeat", "text": "after.it" }`; `text` comes in a box behind it and may be left out |

**The clips:** `intro`, `victory`, `council_victory`, `invaders_beaten`, `defeat` fill the window; `invaders_attack`, `invaders_home`, `colony_devoured`, `planet_destroyed`, `guardian_beaten` stand in a small frame over the map (before the first map there is none, so they fill the window, too).

- **When it comes on a map:** at the end of the turn, behind the news and all messages of the turn and before the choice of research, in the order of the events. At the start of a map: behind the briefing and the goals.
  Flags and counters in `when` are those at the end of the turn, also when a later event of the same turn has changed them.
- **A talk that waits is in the save.** Whoever saves in the middle of it hears it once more from its first line; whoever has heard or left it does not. While a scene still waits it is not shown a second time.
- **Any key and a click go on,** Escape leaves the talk, and between two maps the whole sequence. Its `then` happens all the same. When a question still comes, Escape leads to the question.
- **Between two maps no empire can speak,** for there is none: use a name or a leader. The checks say so, and also when an empire of `by` is not on the map that shows the scene.
- **An empire that is gone can still speak:** its last words, for example. A talk with a question goes away when every empire that speaks in it is gone.
- **Long texts** turn their pages by themselves; a room has room for four rows with the name. A line `---` begins a new page. Short sentences look best.
- **Pictures, clips, music** come from the player's own data. If a room is missing or damaged, its words come in the usual box, and the player reads once why. A missing clip is left out, and its text stays. The story goes on in any case.
- **A name** in `by` should fit on one row, about 35 letters. A longer one stands before the words instead of above them; the detailed log ([`logging.md`](logging.md)) says which.

### The player answers

```json
"answers": [
  { "id": "why", "text": "offer.why", "reply": [{ "by": "rival", "text": "offer.because" }], "again": true },
  { "id": "yes", "text": "offer.yes", "reply": [{ "by": "rival", "text": "offer.thanks" }],
    "then": [{ "do": "set_treaty", "who": "you", "whom": "rival", "treaty": "trade" }] },
  { "id": "price", "text": "offer.price", "needs": { "is": "treasury", "who": "you", "at_least": 200 }, "needs_text": "offer.poor", "to": "offer_price" }
]
```

| Field of an answer | What it does |
|---|---|
| `id`, `text` | its name, and what the player says; 1 to 6 answers |
| `needs` | a condition; while it is not true the answer is shown dimmed and cannot be given. `needs_text` says why |
| `reply` | lines as in `talk`, told behind the answer |
| `then` | effects, as in an event. They happen at once, not at the end of the turn; what they tell comes behind the talk |
| `"again": true` | behind the reply the question comes back without this answer |
| `to` | the talk goes on with this scene. It must stand **later** in the list `scenes`, and so must a scene that `then` shows: every talk ends |

- **One answer must have neither `needs` nor `again`,** so that the player always finds an end. The check says when there is none.
- **The last line of the talk is the question:** it stands above the answers.
- **On a map** `needs` may ask for everything that a goal can ask for. **Between two maps** only for `flag`, `counter`, `difficulty`, `chosen`, `race_pick`, and `then` has only `set_flag` and `add`; what is told behind it may hang on them.
- **The turn does not end before the player has answered.** With Escape or CLOSE he can look at the map first; TURN asks again. Before the briefing, and when the map is over, he has to answer; between two maps Escape asks whether he wants to leave the campaign.
- **A goal that an answer makes true** counts at the end of the turn, as always. `end_map` ends the map behind the talk. On a map that is won already it does nothing; set a flag and let the links ask for it.
- **Without a player** (`--turns`), the first answer counts that can be given and has no `again`.

### Later, and when he asks himself

| Condition | Fields | True when |
|---|---|---|
| `after` | `turns`, and one of `event`, `goal`, `scene` | the event happened, the goal was reached, the scene was shown at least so many turns ago. Never is never true |
| `asked_for` | `who` (the player's empire), `whom` | the player has opened a talk with that empire in the turn that ends |

Let `asked_for` never stand alone: who does not talk to anybody would never see the event. `{ "any": [ { "is": "asked_for", ... }, { "is": "turn_reached", "turn": 20 } ] }` brings it in any case; the check warns.

### The date of a map

`"date": 41200` in a map lets it begin with stardate 4120.0 instead of 3500.0 (10000 to 90000). **Only what the player sees changes:** `turn_reached` and `until_turn` go on counting the turns of the map. `{date}` in a text is the date of that moment;
behind a map it is the date of its end, and before the first map there is none.

### Playing on

Nothing has to be written to allow it. When the last required goal is reached and an optional one that the player sees is still open, he is asked whether he goes on with the story or plays on. The victory is safe then: no defeat takes it away, silver and the points for a quick
victory count from the turn of the victory. He goes on with the key O, or when nothing is left to reach. A map whose guide goes to the end does not ask.

**You decide whether he may.** `"play_on": false` at the top of the file (beside `start`) takes the question away on every map: after the victory the story goes on at once. The same line in a map counts for this map alone, whatever stands at the
top, so `"play_on": true` allows it on a single one. Without the line it is allowed. In the campaign editor it is the lamp **May stay after the victory**, on the page of the campaign and on that of each map.

## 11. Fields of the other conditions and effects

`who` and `whom` are the ids of empires of the map, `place` one of its places. A number may be one for each level (`{"easy": 1, "normal": 2, "hard": 3}`). In brackets: may be left out.

| Condition | Fields | True when |
|---|---|---|
| `turn_reached` | `turn` | it is this turn or later |
| `owns_star` | `who`, `place` | the star is under its control |
| `explored` | `who`, `place` | it has seen the star |
| `owns_systems` | `who`, `count` | so many stars are under its control |
| `colonies` | `who`, `count`, (`place`) | so many colonies |
| `population` | `who`, `at_least`, (`place`) | so many people |
| `building` | `who`, `number`, (`place`, `count`) | the building stands in so many colonies |
| `treasury`, `income` | `who`, `at_least` | so many BC in store, BC per turn |
| `technology`, `leader` | `who`, `number` | the technology is known, the leader serves it |
| `ships_at` | `who`, `place`, (`count`, `hull`) | so many ships in orbit; `hull` is 0 to 5, this class or larger |
| `contact`, `war` | `who`, `whom` | the two know each other, are at war |
| `treaty` | `who`, `whom`, `treaty` | they have `non_aggression`, `alliance`, `trade` or `research` |
| `eliminated`, `won_council`, `beat_guardian`, `beat_invaders` | `who` | what the name says |
| `flag` | `variable` | the flag is set |
| `counter` | `variable`, `at_least` | the counter has so much |
| `goal` | `goal`, (`state`) | the goal is `open`, `reached` or `failed`; `reached` when left out |
| `difficulty` | `level` | the level is `easy`, `normal` or `hard` |
| `group_alive` | `group`, (`count`) | so many ships of the group are left |
| `group_lost` | `group` | the group was there and no ship of it is left |
| `group_at` | `group`, `place`, (`count`) | so many of them are in orbit there |

The conditions of section 9, `after` and `asked_for` (section 10) and `chosen`, `race_pick` (section 4) have their fields there. `all`, `any` and `not` hold conditions.

| Effect (`"do"`) | Fields | What happens |
|---|---|---|
| `message` | `text`, (`from`) | the text is shown, with the name of the empire before it; without `from` with the title of your campaign |
| `show_goal` | `goal` | a hidden goal is shown |
| `end_goal` | `goal`, `state` | the goal ends as `reached` or `failed` |
| `set_flag` | `variable`, `value` | the flag is `true` or `false` |
| `add` | `variable`, `value` | the counter grows by it, or shrinks |
| `end_map` | `outcome` | the map ends: `won`, `lost` or a result that a link names with `"on"` |
| `give_money` | `who`, `amount` | BC, or takes them |
| `reveal_star` | `who`, `place` | it has seen the star |
| `change_planet` | `place`, `orbit`, `climate` (0 to 9), `minerals` (0 to 4), `size` (0 to 4, may be missing) | a planet where nobody lives gets another climate, other minerals and another size |
| `scene` | `scene` | the talk is shown (section 10) |
| `game_event` | `event` (`closed_road`), `turns` (1 to 100) | no ship leaves for another star for so many turns (below) |

### A raid

Invaders or monsters come in the strength you choose, and leave again. Design their ship in `designs` of the map, then let it come with `create_ships`:

```json
"designs": [{ "id": "stranger", "kind": "invader", "hull": 1 }, { "id": "beast", "kind": "monster", "monster": 2 }]
```

```json
{ "do": "create_ships", "who": "invaders", "place": "gate", "design": "stranger", "count": { "easy": 1, "normal": 2, "hard": 4 } }
```

- **`who`** is `"invaders"` or `"monsters"`, no id of an empire, and no empire may be called so. `"kind": "invader"` belongs to the first, `"monster"` to the second.
- **The ships are those of the game:** you choose the kind and the number. `hull` of an invader is 0 to 4, from small to very large; its devices grow with the game's level. `monster` is 0 (lays waste the world it bombs), 1 (takes over ships), 2 (the strongest), 3 (never attacks, but is in the way) or 4 (many guns of one kind). `name` may give them a name of your own.
- **Come and go:** the ships are at the star at once, so the player has one turn to prepare. In the next turn they attack what is there, a colony before a fleet. Without `hold` they leave after that, whether anybody was there or not.
- **The player sees them** at a star he has explored, or within reach of his scanners. Otherwise only your text tells of them; `reveal_star` helps.
- **Come and stay:** with `"hold": true` and a `group` they stay and attack every turn, until `remove_group` takes them away at once, or the order `free` lets them leave after one more attack.
- **Did the player beat them?** `group_lost` is true as well when they have left. Ask for `battle_won` with the `place`, or whether the group is lost before you let it go.
- **The game's own invaders and monsters do not notice:** nothing is counted, no news tell of it, and the monster that asks for money asks for none. So say it yourself with a `message` or a `scene`.
- Computer players see the ships and defend themselves against them. Until the raid is over nobody settles at the star, and it is blockaded.

### Closed roads

`{ "do": "game_event", "event": "closed_road", "turns": 5 }` is the game's own event, with a length you choose: in the next 5 turns of the player no ship leaves its star for another one, also none that has its order already. Ships on their way fly on, a fleet may still set out for the home of the invaders, and whoever loses a battle away from home loses the ships that would flee. Races that do not mind the event do not mind it here either. The map says so in its corner, the news tell when it is over; that it begins you tell yourself. It also works with `"random_events": false`. A second one while the first runs begins to count anew.

Ships, colonies, buildings, technologies and treaties: [`design/campaign.md`](design/campaign.md), section 19.

## 12. Numbers that the file takes

| Number | Values |
|---|---|
| `banner` | 0 red, 1 yellow, 2 green, 3 white, 4 blue, 5 brown, 6 purple, 7 orange |
| `difficulty.game_levels` | 0 to 4, the five levels of the game from the easiest to the hardest |
| `personality` of a computer player | 0 and 1, 2, 3, 4, 5: from hostile to friendly. 0 takes offence quickly, 4 does not forgive a broken treaty |
| `race_pick`, `closed` | the table of section 3 |

Races, technologies, buildings, leaders and parts of ships: `openmoo2-tool campaign numbers` lists the kinds, `openmoo2-tool campaign numbers race` the numbers of one kind with their names.

## 13. What comes along into the next map

Nothing, as long as you say nothing: every map begins like a new game. `bring` in a map says what comes along **into** it. The sample [`the-caravan`](design/campaign-format/the-caravan/campaign.json) has three maps in a row.

```json
"bring": {
  "money": { "percent": 50, "max": { "easy": 400, "normal": 300, "hard": 200 }, "at_least": 50 },
  "technologies": { "max_cost": 400 },
  "leaders": { "choose": 2 }
}
```

| What | Fields, all may be left out | What comes |
|---|---|---|
| `money` | `percent` (0 to 100, else 100), `max`, `at_least` | so much of the money, but not more than `max` and not less than `at_least`, even when nothing is left. It comes on top of what every new game gives |
| `technologies` | `max_cost`, `progress` | those whose research costs at most so many points; without `max_cost` all. With them the progress of the research, unless you write `"progress": "reset"` |
| `leaders` | `choose` (0 to 67) | the player may choose up to this many, with their experience and level. Omit `choose` to take everyone who fits |

An empty `{}` behind a name means: all of it. A name that is not there: nothing of it.

- **The bag** holds money, known technologies and serving leaders when a map ends. What the next map leaves behind waits for a later one, including money above the treasury limit. In the Caravan on Hard, 200 of 500 BC cross the pass. The other 300 BC return at the coast.
- **A second try** at a map begins with the same bag.
- **Choosing leaders.** In the editor, turn on *He keeps what he has*. To set a limit, edit `bring` in the receiving map as above. You can also give `choose` a number for each difficulty, like `max`. Zero leaves everyone behind.
  When not everybody may come, because of your limit or because there are only four places of each kind, the page before the briefing lists kind, level, skills and upkeep. The most experienced start marked, up to four ship officers and four colony leaders. The player can unmark any of them, even all. The rest wait in the bag. A retry asks again with the same bag. A first-turn save keeps the choice.
- **Leaders** keep their experience. Arrivals leave the offers and finds of the new map. If the Guardian's officer came along, the prize ship comes without him. A waiting leader you hire again keeps the higher experience. Death in your service or dismissal removes that leader. Refusing an offer or losing the leader in a rival's service leaves the waiting record intact.
- **Technologies** that nobody can research, because they only come from finds or from others, have no cost and come only without `max_cost`. What the settings of the new map leave out of the game waits in the bag for a later one: the way to the invaders on a map without them, what only battles by hand need on a map without those.
- **Research goes on where it stood:** a field that was finished on the map before is finished on this one, too, as far as `max_cost` allows, and so are the endless levels behind the last field of a branch, each with its own price. Points for a field that is not finished do not come along.
  With either price for *Every technology of a field*, a field stays open for technologies that become available on the new map, including those still hidden until a random draw.
  With `"progress": "reset"` only the technologies come, and the fields begin as in every new game: a race that chooses one technology of a field can then still research the others. A field of which every technology has come is finished all the same.
- **It is there before `at_start`,** so your effects, events and shares of the start (`of_start`) find it.
- **The page before the briefing** lists what the player receives, including a first-map minimum and new technologies from leaders. Loading a first-turn save repeats the opening messages without running the starting effects again.
- **A map that needs money to be won** should have an `at_least`, or one bad map before it spoils the whole story.

The check warns when there is no earlier map to supply the bag. A reserve can also start the first map. This version still leaves out `race_picks` and `relations`.

### Bringing ships and designs

On the destination map, the **Ships** and **Designs** lamps in the chart work independently. Set limits in the file. Here the map defines an escort, takes up to three ships and gives the group at least two.

```json
"designs": [{ "id": "escort", "hull": 1 }],
"bring": {
  "ships": { "choose": 3, "max_hull": 2, "at_least": 2, "reserve": "escort", "group": "veterans" },
  "leaders": {},
  "designs": true
}
```

- `"ships": {}` takes all that fit, 500 at most. Hull classes run from 0 to 5. Both counts run from 0 to 500 and can vary by difficulty. The ships your `at_start` creates always keep their room. At most 1000 ships wait for a later map. Of more, ships with an officer stay first, then warships, then larger hulls, then crews with more experience; the others are given up, and the page before the briefing says how many. A positive `at_least` needs a `reserve` design on this map within the hull limit. The minimum cannot exceed `choose`. The check warns if Hard allows ships without a minimum.
- Arrivals and replacements start at the human empire's home star. Goals and events can use `veterans` immediately. Orders and unfinished construction stay behind. Ships in flight or refit, transports, colony ships and outpost ships can come. Damage is repaired. Names, equipment and crew experience stay.
- An unfinished refit brings the ship as it was before the order. Captured ships stay captured. If a branch has no more maps taking ships, officers can come on their own. The report counts each outcome. **D** or right-click shows individual ships. **Escape** continues to the briefing.
- Plans wait on maps with tactical combat off. Automatic hull slots stay local. On tactical maps, `knows` and `lacks` apply before the plans are checked.
- Allow leaders for ships with officers. One mark selects both and uses a place of each kind. If either cannot come, both wait, including when the story reserves the officer. Ship numbers distinguish identical ships. A retry starts with the same bag.
- Unknown equipment on a ship gives no research. A locked part keeps the ship behind. `"designs": true` brings buildable plans into the player's five design slots. BUILD uses the new empire's drive, armour and fuel. If plans compete for a slot, the newest buildable one goes first; the designs every new game begins with come last. Other plans wait. `remove_ships` in `at_start` takes every ship of the empire without a group that is there at that moment: the fleet every new game gives, and also ships an earlier line of your `at_start` has created. So write it before `create_ships`, or give the new ships a group. The ships that came along and the reserve are spared. In a later event it takes every ship without a group. The report lists arrivals, reasons for waiting, missing reserves and the cost per turn of exceeding command points.

### Save a leader for the story

To introduce leader 12 on the second map, put `"reserved_leaders": [12]` on **both** maps. Use numbers from 0 to 66, each once. In the editor, select a map, find the leader with the arrows and switch on **Reserve**.
No empire can get that leader through an offer, a find or the Guardian's reward. A reserved leader in the bag waits, even when the map takes everyone.
The game only asks the player to choose if eligible leaders compete for places. Leaders of a kind with no free place also wait.

On the second map, put this effect in an event or in the `then` list of an answer in a talk.

```json
{ "do": "give_leader", "who": "player", "number": 12 }
```

Use the empire's id for `who`. The leader joins for free and brings the usual gifts. The empire needs a place of the right kind. A failed gift leaves the reservation in place.
If the gift leaves no room for a pending offer, the offer expires. Officer 65 cannot return with the Guardian's ship after a story gift, even after dismissal or death. The fortress of the invaders goes without officer 66 while you reserve that officer or an empire employs them.
To let chance decide instead, use `{ "do": "allow", "kind": "leader", "number": 12 }`. Use `forbid` to reserve a free leader again. Both apply to all empires, take one number or a list of up to 16 and leave serving leaders in place.
The editor lists all three effects under goals and events. Hints about earlier hires or a conflict with `bring` let you check the route without blocking play.

## 14. What research may do

You decide how far research goes in your story. `research` at the top of the file (beside `start`) holds for every map; the same block in a map goes before it, each word alone. What you leave out is as in every game. It holds for every empire of the map, so nobody runs away from the player.

```json
"research": { "endless": false, "max_cost": { "easy": 4500, "normal": 2750, "hard": 1500 }, "locked": [170] }
```

| Word | Values | What it does |
|---|---|---|
| `endless` | `true`, `false` | `false`: the levels behind the last field of a branch are not there, research ends with that field |
| `max_cost` | research points | everything that costs more is locked, the endless levels, too, when the first one costs more. Later levels cost more and more and stay open: write `"endless": false` to end them |
| `locked` | numbers of technologies | nobody can get these: not by research, trade, theft, finds or gifts, and they do not come along from the map before. Whoever knows one keeps it |

**An empire that is different at the start** says so in `empires`:

```json
{ "id": "stranger", "control": "computer", "knows": [170], "lacks": [168] }
```

- **`knows`:** it has these from the start of the map on, also when they are locked: so one empire can have what nobody else ever gets.
- **`lacks`** applies after `knows`, including technologies learned indirectly. The empire starts without these technologies regardless of its starting level or earlier maps. It can research them unless locked. Government technologies and the three technologies every race starts with cannot be removed.
- For the start of the campaign write it into its first map.

**The story can lock and free,** in `then` of an event, a goal or an answer, and in `at_start`:

```json
{ "do": "allow", "kind": "technology", "number": 170 }
{ "do": "forbid", "kind": "technology", "number": [40, 41], "who": "stranger" }
```

- `number` is one technology or a list of up to 16; without `who` it holds for everybody.
- **`allow` frees what was locked,** also when the field of the technology was finished long ago: it opens again for this one. What the player passed over there stays passed over. For a technology that was never locked `allow` does nothing; to bring back one that was passed over, write `forbid` and then `allow`.
  A race that draws by lot keeps its current offer. Newly freed technologies can come up in later draws.
- **`forbid` takes nothing away.** A running project for a technology that is locked now ends, its points wait for the next one.
- Tell the player with a `message` beside it, the game says nothing by itself. In the tree of technologies a star (`*`) stands before what is locked, and before the "..." of a branch that ends there because of a lock.
- **A field in which everything is locked** is passed over, and the branch goes on behind it. What was finished behind it is finished on the next map as well, also when that one locks nothing: the passed-over field is open there. When nothing at all is left, nobody asks what to research, and the computer players put their people to other work.

The numbers: `openmoo2-tool campaign numbers technology`. The check warns when a required goal waits for a technology that is locked and that nothing frees or gives. The sample [`the-caravan`](design/campaign-format/the-caravan/campaign.json) locks one and frees it on its last map. Buildings and classes of ships (`"kind": "building"`, `"hull"`) belong to the format, but this version of the game cannot lock them yet and says so.

## 15. Give it to others

```
openmoo2-tool campaign pack my-campaign my-campaign.omcampaign
```

makes **one file** of the folder. Drop it on the Remake window. The program checks it and shows the name, author,
version, description, languages and check number. If you agree, it puts a copy in `campaigns` beside the saves and says so.
You can also put it there by hand. If the file still ends in `.zip`, change that ending to `.omcampaign` without unpacking it.

The same check number means you already have the file. For another file with the same id, choose **Replace** or
**Keep both**. If the version is the same but someone has changed the file, compare the two numbers before you decide.
Games already begun keep their own copy.

- **Raise the version** (`"version"` in `package`) with every file you give away, and never change the `id`: two files with one `id` are versions of one campaign.
- **A `readme.txt` and a `licence.txt`** beside `campaign.json` go into the file for whoever looks into it. The game does not read them. Everything else in the folder stays out, and the tool names it.
- **The check number** in the list is that of the file. Two players with the same number have the same campaign. `openmoo2-tool campaign info my-campaign.omcampaign` shows it, too.
- **Your folder stays your work.** A folder has another number than the file, and it may change at any time. Who has begun your campaign plays it to its end as it was, also when you give away a newer one.
- **With a script** ([`modding/scripts.md`](modding/scripts.md)) the player is asked before it runs for the first time.
- **At most** 64 MiB, and all texts together 4 MiB. `openmoo2-tool campaign check my-campaign.omcampaign` says whether a file you got can be played, and why not.

## 16. The page after a map and the card at the end

After every map the player reads **one page**: victory or defeat, the goals and what became of them, turns, medal, points, battles, what can come along. At the end of the campaign, behind the
epilogue, comes **the card**: his rank and his points, the way he took with a `?` for each way he has not seen, a line for each map, the sums. Both are there by themselves. You decide what is judged, and you can add words of
your own. The sample [`the-caravan`](design/campaign-format/the-caravan/campaign.json) has all of it.

```json
"ranks": [{ "points": 0, "name": "rank.porter" }, { "points": 300, "name": "rank.leader" }],

"medals": { "gold_turns": 40, "silver_turns": { "easy": 80, "normal": 60, "hard": 50 } },
"result_lines": [
  { "text": "well.behind" },
  { "on": "lost", "text": "well.lost" },
  { "when": { "is": "flag", "variable": "friends" }, "text": "well.friends" }
],

"card_lines": [{ "when": { "is": "difficulty", "level": "hard" }, "text": "sea.hard" }, { "text": "sea.card" }]
```

| Field | Where | What it does |
|---|---|---|
| `points` | a goal, an ending | so many points when the goal is reached or the ending comes |
| `medals` | a map | bronze for a victory, silver within `silver_turns`, gold within `gold_turns` with every goal the player saw. Each turn saved before `silver_turns` gives 2 points, 100 at most |
| `ranks` | the top of the file | 1 to 5 names, each with the points it begins with, rising. They are compared with the points of the whole campaign after the per cent of the difficulty: 80 on easy, 100 on normal, 130 on hard. With fewer points than the first one asks for there is no rank |
| `result_lines` | a map | up to 10 lines on its page. `on` = only for this result, as in a link: `won`, `lost`, or a name of `end_map`. Without `on` the line stands after every result but a defeat. `when` asks for the story as it is when the map has ended |
| `card_lines` | an ending | up to 10 lines on the card, with `when` |

- **No medals, no column.** A campaign in which no map has `medals` shows none, and one in which nothing gives points has no points, no sum and no rank.
- **Without `ranks`** the game has five names of its own: Cadet, Lieutenant, Captain, Commodore, Admiral. They begin at 0, 25, 50, 75 and 100 per cent of the points that the goals of the maps on this way and its ending have together.
- **A defeat** gives no medal. Its page says why the map is lost. When an event of yours ends it, only you know what has happened: write a line with `"on": "lost"`, else the page says just that an event of the story has ended the map, and the check reminds you. When the story does not go on, the page has two buttons, try again and leave.
- **Trying again costs nothing,** but the card tells the attempts and the turns they took.
- **Playing time** is shown and never judged.
- **The ways not seen** are only counted, their titles are not told. What the answers at the start have closed does not count.
- With `"saving": "never"` there are no points, no medals and no card.
- **Your own test in the editor** shows the medals, the points and the card as a player will see them, and keeps nothing.
- **In the editor:** on the chart a map has Silver and Gold with their turns, an ending its points and the ranks of your own, which hold for the whole campaign. Each puts its texts into the table of texts. Lines with a condition are written in the file.
