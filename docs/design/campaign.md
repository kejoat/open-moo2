# Single-player campaigns (issue #287)

Status 2026-12-31: **steps 1, 5, most of 6, step 3 but for its chart, and step 7 are built, and of step 8 the file itself** (#620, #621, #1778, #1814, #2103, #2488, #2524, #2502, #465; sections 18 to 29 say what works and
what was changed in this design); everything else is design. Decision proposal: ADR [0014](../decisions/0014-campaigns.md).
The editor has a page of its own: [`campaign-editor.md`](campaign-editor.md) (#288). The story of the first campaign is
#289. Format files: [`campaign-format/campaign.schema.json`](campaign-format/campaign.schema.json) and a complete small
[example](campaign-format/example/campaign.json).

In short:

- A campaign is a **flow chart of stations**: maps, sequences, choices and endings, joined by links with conditions.
- One small **vocabulary of conditions** serves goals, failures, events and links; one **vocabulary of effects** serves
  starts, events and rewards. Both are data. The simulation evaluates them at the end of every turn.
- Every change an author causes goes through the **command layer**, so a campaign game is as deterministic, testable and
  replayable as any other.
- A campaign is a **zip file with JSON, texts, pictures, sound and video**. It names things of the game by number;
  names, portraits and scenes come from the player's own data at run time.
- Remake mode only. Classic stays the original.

## 1. What other games teach us

"Read" = the page was read on 2026-12-19, "snippet" = only a search result's text, "known" = general knowledge, not
looked up again.

| Idea | Known from | Why it helps here | Decision |
|---|---|---|---|
| Choice of one of three bonuses before a map | Heroes of Might and Magic III ([editor page](https://heroes.thelazy.net/index.php/Campaign_Editor), read) | cheap to make, gives every replay a reason | take (a choice station, or `bring` with "choose") |
| Heroes keep experience, skills and items; the **receiving** map says what it accepts | the same editor (read) | the map that has to stay balanced sets the limits; branches can join without special cases | take, as the core rule of section 6 |
| A scenario opens when others are finished, the player picks the order | the same editor, "world map" campaigns (read) | open chapters | later: a hub station |
| Video, music and text before and after each scenario | the same editor (read) | this is what the owner asked for | take, more general: a list of steps |
| A percentage of the gold is taken along; a bonus for finishing early | Battle for Wesnoth ([reference](https://wiki.wesnoth.org/DirectActionsWML), read) | one number balances money; early finishers are not punished for the turns they did not farm | take: percentage, cap **and** lower bound; early turns count in the score |
| The whole fleet travels from mission to mission | Homeworld (reviews and player posts, snippets) | the strongest feeling of "my ships" in a space game; the known weakness is that a poor fleet makes the next mission hopeless | take, always with the lower bound `at_least` |
| Variables that live through the whole campaign | Age of Empires II DE ([release notes](https://www.ageofempires.com/news/), snippet) | added there years later because authors needed it | take from the start |
| Next mission chosen by conditions; optional side missions; text files | FreeSpace 2 / FRED ([format](https://wiki.hard-light.net/index.php/.fc2), snippet) | proves the model for a community of twenty-five years; the prefix-notation conditions are what frightens newcomers away | take the model, not the notation |
| Events as readable sentences with fields to click | Warcraft III World Editor (known) | non-programmers made thousands of maps with it | take, the heart of the editor |
| Staged steps from the object list to the goal | OpenRCT2 scenario editor (known, also noted in the a4 project) | a newcomer always knows what comes next | take as the "guide" of the simple view |
| Finished missions can be played again, with what was available then | StarCraft II (snippet) | medals without starting over | take |
| Bonus goals that give something for later maps | StarCraft II (snippet) | optional goals matter only when they change something | take: effects of a goal may set flags and give things |
| Losing a mission leads to another mission | Wing Commander (known) | a defeat becomes part of the story | take: the link `lost` |
| The epilogue is put together from the player's decisions | Fallout (known) | many endings for the price of a few paragraphs | take |
| Short, focused maps | players and reviewers of 4X campaigns say that every map repeats the slow opening and that large maps drag ([review](https://www.gameskinny.com/reviews/age-of-wonders-4-review-fantastic-fantasy/), snippet) | the biggest risk of a campaign in this genre | take: maps may start advanced; a map ends when its required goals are met; the templates are small galaxies with 60 to 120 turns |
| Hard turn limits | XCOM 2 divided its players with them (snippets) | pressure is good, a surprise is not | take with care: limits are shown from the start, have a value per difficulty, and the templates prefer "bonus when early" |
| The game adapts its strength to the player's fleet | Homeworld (known) | punishes good play, hard to understand | no: three difficulty levels instead |
| A shop with upgrades between missions | StarCraft II, Homeworld 3 (known) | needs a new economy of its own | no; a choice station covers the simple case |
| Upload and rating inside the game | many (known) | needs a service | not now, see #158 |

## 2. How a player experiences it

1. **Menu.** The main menu of the Remake has a button CAMPAIGN below NEW GAME (owner, 2026-12-24, S81 and S85; [`menus.md`](menus.md)); `--campaigns`
   opens the list at the start. The campaign screen
   lists what is installed: cover, title, author, length, languages, medals so far.
   Buttons: start, continue, restart from a station, details. Files are added by putting them into the `campaigns`
   folder or dropping them on the window.
2. **Start.** Difficulty (easy, normal, hard, each in one sentence); then, if the author leaves it open, race, ruler
   name and banner with the original's screens. A campaign that fixes the race shows who the player is.
   *Decided 2026-12-24 (S105), built (#994):* a campaign sets which races can be played, its way may depend on the race, and
   it starts through the usual windows of a new game, each option fixed, a small choice or free (#994). A story told from
   several sides is one entry in the list and then a page with its peoples ([`campaign-next.md`](campaign-next.md), steps 1b and 13).
3. **Sequence.** Picture, scene or video, always with text. A click or key shows the next step, Escape leaves the whole
   sequence (a hint says so for two seconds at the first one). Nothing is lost by skipping: the journal keeps every text
   and can show every sequence again.
4. **Briefing box** over the new map: picture, situation, goals with "must" and "may", what ends in defeat, what came
   along. Buttons BACK, NEXT, START. If the map lets the player choose what to bring, that page comes first.
5. **Playing.** The turn is the normal one. The key O on the map (or the button GOALS of the tracker) opens the goals window: the
   briefing again, goals with progress ("2 of 3 systems, held 4 of 5 turns"), the journal. A goal about
   another empire has no progress: how much a stranger has is not the player's to know. In a widescreen window a
   small tracker lists the open goals beside the map; it can be switched off. Progress is announced once, after the
   other reports of the turn.
6. **End of a map.** When the last required goal is met: *Continue* or *Play on* (for optional goals; the result is
   safe, a later defeat does not take it away). A short result: turns, goals, medal, what goes along. On a defeat with a
   link `lost` the story goes on and says so; otherwise: try again (same start), load, or go back to an earlier station.
7. **Choice.** Two to six options with text and picture. An option whose condition is not met is shown dimmed with the
   reason, unless the author hides it.
8. **Ending.** Sequence, epilogue, then the **score card** (section 9) and the local best list of this campaign.
9. **Afterwards.** The way through the chart is shown with unseen stations as question marks: the invitation to play
   again.

A **recap** appears when a saved campaign game is loaded: where we are and the open goals (section 29). It can be switched off; the last
entries of the journal join it when there is one.

## 3. The model

```
Campaign ── package (id, version, authors, licence, languages)
   │        rules (preset + options), difficulty, player, variables
   └── stations ("nodes"), each with a title and a position in the chart
        ├── sequence   steps                                   ─ links ─>
        ├── map        galaxy, empires, places, what to bring,
        │              briefing, goals, failures, events       ─ links by result ─>
        ├── choice     options with conditions and effects     ─ one link per option ─>
        └── ending     victory or defeat, epilogue, score card
```

- **Links** are an ordered list. The first link whose result (`on`) and condition (`when`) fit is taken; a link without
  either fits every result but `lost`: a defeat leads on only when the author says so. Several links may lead to one station, that is how branches **join**.
- **Results of a map:** `won`, `lost` and any name the author gives in the effect `end_map` ("peace", "fled"). Without a
  link for `lost` the player tries again.
- **No loops.** The chart has a direction, every run ends. Trying again and replaying are functions of the game, not
  links. This also keeps the checks of the editor simple and complete.
- **The same map twice.** Two stations may name the same map (`map_of`: the id of the other station), each with its own
  goals, texts, links and limits for what comes along. So a story can return to a place, for example after a lost battle
  and a map in between, and the chart still has no loop.
- **Variables:** flags (yes / no) and counters (whole numbers with limits). They live through the whole run; maps,
  choices and sequences read and change them.
- **The run** is a small record: station, way so far, variables, results and statistics per map, the bag (section 6),
  difficulty. Moving on is a pure function of the run, the campaign and what happened; it draws no random numbers.

## 4. Goals, failures, conditions

A **goal** is a condition with extras: `need` (required or optional), `hold_turns` (true at that many turn ends in a
row), `until_turn` (last chance; afterwards the goal has failed, and a failed required goal loses the map), `hidden`
(shown only when reached or revealed), `points`, effects when it is reached. A **failure** is a condition (with
`hold_turns`) that loses the map. The elimination of the player always does.

Every number may be one value or one per difficulty: `{"easy": 120, "normal": 100, "hard": 80}`.

If `text` is left out, the game writes the sentence itself in the player's language ("Hold 3 systems for 5 turns, until
turn 100"). So a goal is never without words, and translations of simple goals are free.

The fields that each condition and effect takes: [`../campaign-start-guide.md`](../campaign-start-guide.md), sections 9 and 11.

Conditions are combined with `all`, `any`, `not` and `some` with `count` ("at least so many of these"; four levels at most). `who` is the id of an empire of this map.

**What the simulation can answer today.** "Today" = the value is in the state at the end of a turn and existing code
reads it. "New" = something has to be recorded or built first.

| Condition | Meaning | State |
|---|---|---|
| `turn_reached` | turn number | today (stardate) |
| `owns_star`, `owns_systems` | a place / at least N systems are under the empire's control: it has colonies or outposts there and more than any other empire | today (counted from the colonies; the owner marks of the stars show only what the player at the screen knows) |
| `colonies`, `population` | at least N (an outpost is no colony) | today |
| `building` | building N stands, in at least `count` colonies or at a place | today |
| `treasury`, `income` | BC in store / per turn | today |
| `technology` | technology N is known | today |
| `ships_at` | at least N ships (of a hull class or larger) in orbit of a place | today |
| `fleet_strength` | sum of the ship strengths the computer players use | new: the strengths are worked out in the middle of a turn and stand in no save, so before the first turn and after loading there is none |
| `leader` | leader N serves the empire | today |
| `contact`, `treaty`, `war` | between two empires | today |
| `eliminated` | an empire is out of the game | today |
| `explored` | the empire has seen the place | today |
| `won_council`, `beat_guardian`, `beat_invaders` | the marks of the final score | today |
| `flag`, `counter`, `goal`, `difficulty` | state of the campaign itself | built |
| `battle_won`, `battle_lost`, `battle_fought`, `ships_lost`, `ships_destroyed`, `colonies_lost`, `thefts`, `spies_lost`, `spies_caught`, `hungry_turns` | counted from the start of the map | built (#1814, section 22) |
| `technologies`, `ships`, `ships_moving`, `troops_at`, `self_fed`, `guard_gone` | what there is now | built (#1814) |
| `group_alive`, `group_at` | at least N ships of a named group are left / in orbit of a place (convoys, the flagship) | built (#621) |
| `group_lost` | the group was there and no ship of it is left. Before the group is made it is false, so "destroy the guard" is not won too early | built (#621) |
| `chance` | N percent | new: an own generator (section 10) |

Not planned as conditions: anything inside a tactical battle, and what other empires think (it could not be shown to the
player).

Common goals as sentences: hold N systems; settle a place; defend a place until turn T; destroy an empire; make an
alliance; research something first; build something; bring the convoy home; survive until turn T; collect an amount; win
the council.

## 5. Events and effects

An **event** (`triggers` in the file) is a condition with effects. It happens once, or at most every N turns with
`repeat_every`. `at_start` is the list of effects applied before turn 1.

| Effect | What it does | State |
|---|---|---|
| `message`, `scene` | a text from the author or an empire; somebody speaks in a room of the game in the middle of a map | built (#620; #1937, section 23) |
| `show_goal`, `end_goal`, `set_flag`, `add` | goals and variables | built (#620) |
| `end_map` | ends the map with a result | built (#620) |
| `order` | gives an order **for a group of ships of a computer empire**: `stay` holds it in its place until `free`; later also `move`, `attack_star` | `stay`, `free` built (#621, section 19) |
| `set_treaty`, `declare_war`, `change_relation` | relations between two empires | built (#621) |
| `lock_treaty` | a treaty or war that nobody can end for N turns | built (#621) |
| `give_money`, `give_technology`, `give_building` | presents (money also negative) | built |
| `give_leader` | a leader joins an empire | built (#2543, section 26) |
| `hand_over_star` | a system | later |
| `create_ships`, `create_colony`, `remove_group`, `remove_ships` | reinforcements, a colony that is there from the start, ships that leave | built (#621, #532) |
| `reveal_star` | marks a place as explored | built (#620) |
| `game_event` | the game's own event of the closed roads, with a fixed length | built (#2928, section 19) |
| `spawn_monster` | a monster of the game's own that roams on | later; a raid (section 19) is there |
| `allow`, `forbid` | availability on this map | leaders (#2543, section 26) and technologies (#2502, section 27) built, buildings and hull classes later |

**Rules for evaluating** (one place, one order, so that two programs always agree):

1. Once before turn 1 (`at_start`, then the events of step 4) and once after each whole turn, in place of the game's own
   end. Goals and failures are first judged at the end of turn 1: `hold_turns` counts turn ends, and no map is over
   before it began. So an event whose effects end the map (also by a goal it reaches) waits for the end of turn 1,
   and the checks warn of `at_start` with such an effect (#1215).
2. Never after a single order: a goal reached by a click counts at the end of the turn. The goals window may show it as
   "reached at the end of this turn".
3. Update the map's counts from the game (section 22).
4. Events in file order, one pass. Effects are visible to the events after it. An event happens at most once per
   evaluation.
5. Goals in file order, then failures, each with its "held N turns" count. If both a win and a defeat are due, **the
   win counts**.
6. The original's own victories (last empire, council, the invaders' home) do not end a campaign map; with
   `usual_victory: wins_map` they win it, and the goals window says so (#1210). Council and invaders can be switched off per map.

**Orders.** An effect becomes an order of the campaign, not of an empire. All of them run through
`sim::apply_campaign_order`, are validated (a present to an eliminated empire is refused and logged, never a crash), change
nothing when refused and appear in the journal. A replay does not know the campaign: a turn in which it changed the game is
recorded as it was.

## 6. What is taken along

Every map that ends fills the **bag** with everything that can travel; the **next map says what it takes** (`bring`). So
a map is balanced in one place, whatever the way to it was.

| Thing | Limits an author can set |
|---|---|
| Money | percentage, cap, lower bound |
| Technologies | all up to a research cost (a map with a fixed list gives it with `at_start`) |
| Leaders | how many; the player chooses. Level and experience stay |
| Ships | how many, largest hull class; the player chooses. Name, design, crew experience stay, damage is repaired. `at_least`: the author's reserve design fills up to this number |
| Ship designs | yes / no |
| Race picks | yes / no (for campaigns in which the race develops) |
| Relations to empires of the same race | yes / no |
| Flags and counters | always |

Nothing is said = nothing comes along (a fresh start). The lower bounds prevent the known trap that one bad map ruins
the run. **Money, technologies, leaders, ships and designs are built (#2488, #2524, #2525, section 26).** Race picks and relations are still planned. What was left behind stays in the bag for a later map.

## 7. Sequences

A sequence is a list of steps; each has text, and may have voice, music, a duration and a condition.

| Step | Source | State |
|---|---|---|
| `picture` | an own PNG or a picture of the game by number; slow zoom or pan; text below | new, small |
| `text` | text alone on the star field, for dates and epilogues | built (#620) |
| `game_scene`, `scene` | the audience room of race N with its ambassador speaking the author's text; the invaders' room; the news; the council; a leader's portrait | built (#1937, section 23) |
| `game_video` | a clip of the player's data by our own name; skipped with a note in the log when the data lacks it | built (#1937, section 23) |
| `video` | a file of the campaign | section 8 |

- **Subtitles** are a text of the language file with time marks, `[0:04.0] First line.`; the editor reads `.srt` files.
  On by default, they can be switched off in the settings.
- **Voice** is optional. The station names `media/opening-1.wav`; a file `media/opening-1.de.wav` is taken instead when
  the language is German. With neither the text stands alone.
- Scenes of the game are drawn at 640 x 480 and scaled like its screens; own pictures may be up to 1920 x 1080.
- Skipping never changes the game: variables are set by the station (`then`), not by a step.

## 8. Video: format and decoder

What authors have is an MP4 from a phone, an editing program or a tool. Whatever we choose, one conversion is needed;
the question is how easy it is and what we carry for it.

| Format | How an author makes it | Decoder | Licence | Weight and risk | Verdict |
|---|---|---|---|---|---|
| **No video**: pictures with slow movement, voice, music, text | any picture program | none | - | none | **first**, covers most stories |
| **Smacker 2** (what the game's clips use) | a free Windows tool of the format's owner; FFmpeg can only read it ([codec table](https://ffmpeg.org/general.html), read) | ours, exists and is fuzzed | own code | nothing new; 256 colours, large files | **take now**, as a by-product |
| **WebM with AV1 and Opus** | FFmpeg, HandBrake (lists both encoders, snippet), most editing programs through one export or conversion | dav1d (BSD-2, snippet) + libopus (BSD-3, known) + an own small reader for the container | permissive, fits AGPL and the commercial licence; AV1 patents: the alliance's royalty-free licence | two libraries, roughly 2 to 3 MB per platform (estimate), assembler in the build; a decoder written for hostile web content but not without faults ([CVE-2024-1580](https://security-tracker.debian.org/tracker/CVE-2024-1580), very large frames, fixed in 1.4.0), so updates must be followed | **recommended** for real video |
| WebM with VP9 | the same tools | libvpx (BSD, known) | permissive | large library, faults that were attacked in the wild ([CVE-2023-5217](https://nvd.nist.gov/vuln/detail/CVE-2023-5217), in its encoder, which we would not build) | no advantage over AV1 |
| **MPEG-1 with MP2** | one FFmpeg command, hardly any other modern tool | own decoder (estimate 1500 to 2500 lines), or pl_mpeg (MIT, about 3000 lines; its page says it ignores invalid data silently and has "bugs, probably", read) | own or MIT; the patents have expired | smallest surface, frozen format; files three to five times larger for the same quality | **fallback**, if the owner wants no library |
| Theora with Vorbis | FFmpeg | libtheora, libvorbis (BSD, snippet) | permissive | three old C libraries, few changes | no |
| MP4 with H.264 and AAC | everybody has it | system decoders differ per platform, others need patent licences | licence pools | a different path on Windows and Linux | no |
| FFmpeg as a library | everything | - | LGPL duties | rejected before for size and risk ([`videos.md`](videos.md) section 3) | no |

**Decided (owner, 2026-12-19):** own video files are deferred (#290); for now sequences use only the scenes and clips
the game already has, with the author's texts. The comparison above and the proposal below stay for later.

**Proposal for later:** start without a new format (pictures, scenes, Smacker). Then add WebM with
exactly one profile: AV1, 8 bit, 4:2:0, at most 1920 x 1080 and 30 pictures per second; Opus, stereo, 48 kHz. Everything
else is refused with a sentence that names the conversion. `openmoo2-tool campaign video-help` prints ready commands for
FFmpeg and the settings for HandBrake; the editor shows the same text when somebody drops an MP4. The size is checked in
the container and again in the decoder's frame-size limit **before** anything is allocated. Both libraries need the
usual security check and the owner's approval.

Own video is shown in true colours in a window-sized picture, not through the 256-colour canvas; the presentation path
needs a layer for that (as for own PNG pictures).

## 9. Statistics and the score card

Per map and as a sum: turns used (and turns including failed attempts), attempts, goals required / optional, systems won
and lost, ships built, lost and destroyed, battles won and lost, colonies founded, people at the end, technologies,
leaders, playing time. Turns, systems, people and technologies are known today; ships and battles need the counters of
section 4; playing time is measured by the program, outside the simulation, and is never compared or scored.

**Points** = points of the reached goals + for a map that was won 2 for every turn below its silver mark (at most 100) + the points
of the ending; then easy x 80 %, normal x 100 %, hard x 130 % of the **lowest** difficulty used, whole numbers. Attempts
cost nothing: trying again is not a fault, but the card shows them.

**Medals** per map, only for the result `won`: bronze = won, silver = within `silver_turns`, gold = within `gold_turns` **and** all
optional goals that were shown. A result of the author's own ("peace", "fled") gives neither a medal nor points for speed, else fleeing early would pay (#1576);
an end that is to count as a victory is `won`, and a flag or a goal tells which one it was. **The card**: title and ending; the way through the chart; a table with one row per map; the sums; the
rank (one of five names the author may change); fleet and leaders that made the whole way; the unseen stations as a
number. Buttons: save as a picture, best list, again.

The campaign's points have their own local list per campaign. The original's hall of fame stays what it is: a game of a
campaign starts with gifts and would spoil it.

## 10. Saves, determinism, difficulty, replay

**Saves.** A save in the middle of a campaign is a normal Remake save ([`remake-save.md`](remake-save.md)) with three
more sections. They are critical (upper-case tag): a program that does not know campaigns must refuse the file instead
of playing on without the goals.

| Section | Content |
|---|---|
| `CAMP` (text) | id, version and SHA-256 of the campaign; station, way, variables, difficulty, results and statistics, seed of the run |
| `MISN` (text) | this map: state and held turns of every goal, which events happened, places, marks of ship groups, counters, locks, forbidden things, state of the mission generator |
| `CDEF` (binary) | `campaign.json`, the galaxy files and the texts the run started with (at most 4 MiB) |

**Checks and saved games (for everybody who adds a check, #1410).** The files in `CDEF` go through the same checks as a campaign that is started
(`campaign::open_package`), but the player who loads a game cannot repair them. So a new check asks first: can the game play on with it?

- **Yes** (an order that refuses itself, a name that is cut, a screen that is long over): it is a mistake for the author and a warning for a save. Pass `saved_`
  as the `warning` of `problem()` (in `texts.cpp`: `from == FilesFrom::save`), or make it a warning for everybody. Say in a comment what the game does with it.
- **No** (a name that leads nowhere, a number outside its table): it stays a mistake for both.
- Each check of the first kind gets its line in the test "campaign: a check that came later does not close a saved game".

A part that cannot be read, in a save of a program with a higher version number, is called "saved by a newer version", not damaged (#1411).

With `CDEF` a run never breaks when the campaign is updated or removed: it is played to the end as it was started; only
pictures, sound and video come from the installed package and are left out when missing. After an update the campaign
screen offers to start again from any reached station with the new version.

Between two maps there is no game to save: what stands in the save is the finished map (section 21), and from the start
of the next one that map. Where the story stands is in a small file of the run, `.omrun` (section 24). Auto-saves and quick saves work as always.

**A won map is not lost (#2002).** From the second map on, and at every new try after a defeat (also on the first map),
the start of a map is written to the slot of the automatic save at once, with its briefing; before the first try at the
first map that slot stays the game of before until the first turn. When the next
map cannot be entered, the finished one is written before the box that says why. The state from before the victory is
kept in both cases ([`kept-games.md`](kept-games.md)), so the map can still be played better. A campaign that forbids
saving writes nothing, and with the automatic save switched off the start of a map is not written. While the result or the story between two maps is shown, the file of the run holds
the place (section 24, #2017). Games of a campaign are marked in the load list with title and map.

**Determinism.** Conditions read the simulation state only: no clock, no language, no window size. Numbers are whole.
Random choices (`chance`) use a generator of their own (seeded from the run's seed and the station id, its state in
`MISN`), so an event never moves the game's own random stream, and the parity tests do not see the campaign code:
without a campaign the turn loop makes one test and calls nothing. Same start + same commands = same result, also in
hotseat or over a network later.

**Difficulty.** Three levels; each names one of the game's five levels and picks the values "per difficulty". It may
change between maps (`change`, default `between_maps`; not built yet: a run keeps the level it was started with). Rule options are fixed by the author for the whole campaign, because goals are balanced
for them; the start screen shows them.

**Replay.** From the chart of a finished or running campaign every reached map can be played (a) **as an exercise**:
with the bag of that time, only a better medal is kept, or (b) **as a new way**: a second run that branches off there.
The first run is never changed.

## 11. Texts and languages

- `campaign.json` holds **keys**; the words are in `text/en.json`, `text/de.json` and so on: flat lists of key and text
  (UTF-8, at most 4000 characters each).
- Order of search: the player's language, the default language of the campaign, the key itself. Missing texts are shown
  by the editor.
- Placeholders are filled at run time from the player's data and the game: `{race:5}`,
  `{race_dat:5}` (the German dative plural of a name the option `natural_names` changed, #1051; else the same as
  `{race:5}`), `{leader:12}`, `{technology:40}`,
  `{building:7}`, `{star:12}` (a name of the game's own star list), `{place:gate}`, `{empire:rival}`, `{ruler}`,
  `{player_race}`, `{counter:trust}`. An unknown one is shown as it is and reported by the checks. A place of another
  map is written `{place:first/gate}` and known only after that map was started.
- Conditions on words (plural, gender) are left out on purpose in the first version; the advice for authors is to write
  around them.
- Line breaks are free, a line `---` starts a new page. There is no other markup, so nothing has to be escaped or
  trusted.
- Own texts are drawn with the game's fonts where they fit its screens, composed umlauts included; accented letters
  (é, ñ) are shown without their accent unless the game data's own fonts have them, others (Cyrillic) are a question mark, and the checks warn of them (#1745), until a font for long texts is there (step E4 of
  [`campaign-editor-steps.md`](campaign-editor-steps.md)). Dashes, quotation marks and an ellipsis are drawn in their simple form. The signs `] [ { } $ # |`
  look like umlauts with German game data; that is a warning, too.

## 12. The file format

Text based, versioned, easy to compare and to keep in Git. JSON because the mod format of ADR 0009 uses it, its strict
parser exists in a4 and every tool knows it.

```
two-maps.omcampaign            (a zip file; a plain folder works the same for authors)
├── campaign.json              everything except words and media
├── text/en.json, text/de.json
├── script/main.lua            only when conditions and effects are not enough
├── galaxies/first.json        only for hand-made galaxies
└── media/gate.png, opening-1.en.wav, intro.webm
```

The [schema](campaign-format/campaign.schema.json) describes the structure; the
[example](campaign-format/example/campaign.json) has six stations: an opening, a map with a required, an optional and a
losing condition, a choice, a second map that takes ships and leaders along, and two endings. A goal from it:

```json
{
  "id": "hold", "need": "required", "points": 100,
  "when": { "is": "owns_systems", "who": "player", "count": 3 },
  "hold_turns": 5,
  "until_turn": { "easy": 120, "normal": 100, "hard": 80 }
}
```

- **Version:** `format_version` major.minor. A newer minor version is read with a warning, unknown keys are kept by the
  editor; a newer major version is refused with a sentence. Old versions are converted step by step, as for saves.
- **Strict:** an unknown key or id, a duplicate key, a link to nowhere or a missing required field is an error with
  file, line and station.
- Order in the file is the order of evaluation; the editor keeps the order of the author and has one layout, so a change is a small
  difference (#1498; by hand: [`openmoo2-tool campaign format`](../tools/campaign.md)).

**How a map is defined**

| Source | Content | Remark |
|---|---|---|
| `generated` | size, age, technology level, options of #169, seed; changes through `at_start` | small and quick. With `seed: random` every run differs, then no goal may name a star. With a fixed seed the editor also stores a **fingerprint** (hash of star positions, classes, wormholes, nebulae and planets); if a later program makes another galaxy from the seed, the game says so instead of placing a goal at a wrong star, and the editor offers to freeze the map |
| `hand_made` | a file with stars, planets, lanes, nebulae, owners, colonies, ships, leaders, technologies, all as numbers | also the result of **freeze** in the editor: the generated galaxy written down. Star names are numbers of the game's list or own texts |
| a saved game | is **converted** into a hand-made galaxy with a start state, never packed | a save contains names and texts of the player's copy. The converter replaces what it recognises by numbers and drops what it does not; a `.omsave` inside a package is refused |

The start state (who owns what, knows what, is at war with whom) is the list of effects `at_start` for generated maps
and the file for hand-made ones.

**Names and pictures of the game are never contained, only named:** race 0 to 12, leader record, technology, building,
hull class, star name number, ship picture, room, clip. A missing number (other edition, mod) gives a neutral picture
and the number as text, never a stop.

## 13. Packages, limits, strangers' files

A campaign is the first kind of package of the mod system (#158): same archive rules, same reader, same folder rules, a
manifest with the same fields (`package` in `campaign.json`). `needs_mods` names data mods with version; they are
switched on for the run and recorded in the save as usual. **Scripts:** a campaign may carry Lua as one more
block (decided 2026-12-23, S61), in the closed room of #159 ([`scripting.md`](scripting.md); for authors: [`docs/modding/scripts.md`](../modding/scripts.md)). It is the file `script/main.lua`, named by
`"script"` in `campaign.json`, built 2026-12-27; the player is asked before the first start. Conditions and effects must be
enough for an ordinary campaign: what many authors would script becomes a new condition or effect instead.

| Limit | Value |
|---|---|
| Package | 64 MiB, 500 files, compression ratio at most 100 for files over 64 KiB; all texts and the script together 4 MiB, 30 languages (built, #465, section 28) |
| Paths | fixed folders and endings, lower case, no `..`, no absolute paths, no links (also not `campaign.json` or the folder `text` of an unpacked campaign: it is refused, #2357), no names that differ only in case |
| `campaign.json`, each text file, each galaxy | 1 MiB |
| The script | 64 KiB, one file |
| Stations, variables, links per station | 200, 256, 16 |
| Goals, failures, events, places per map | 12, 12, 200, 64 |
| Conditions | 4 levels, 16 per group, 1000 per map; of all answers 100000 for all maps and sequences together, where a scene counts for each of them that shows it (#2553) |
| Effects | 64 per event, 256 per evaluation, then the rest is dropped and logged; of all answers 2000 for one map and 50000 for all maps and sequences together, where a scene counts for each of them that shows it (#2356, #2553) |
| PNG | 1920 x 1080, 8 bit, checked at the header |
| Sound | WAV 16 bit, at most 48 kHz stereo, 10 minutes |
| Video | 1920 x 1080, 30 pictures per second, 15 minutes |

**What each kind of station costs.** What stands in the file once costs once, and the size of the file limits it. Scenes are shared: a small file can show the same ones at 200 stations, and the checks look through them for each. So every kind of
station has a line here; a new kind gets one, and `scenes_of()` names all kinds without a default, so gcc and clang refuse to build until it stands there.

| Kind | Scenes it can show | Effects of their answers | Conditions of their answers | Names in their texts | Only its own |
|---|---|---|---|---|---|
| map | that before its briefing, those its start, its goals and its events show, and all a talk goes on with | 2000 for the map, and they count for the 50000 | count for the 100000 | as many as a map can know, 79 for a scene | goals, failures, events, briefing, guide |
| sequence | those of its steps, and all a talk goes on with | count for the 50000 | count for the 100000 | the same 79 | steps, `then` |
| choice | none | none | none | none | 2 to 6 options with `needs` and `then` |
| ending | none | none | none | none | up to 30 pages |

Not counted: the lines of a talk, 56000 at most by the limits above (280 for a scene). Each is only asked who speaks, a few times for each station. The texts of a script belong to no station: their names are asked once against what any station knows (#2552).

- **Nothing is unpacked** to the disk; files are read from the archive in memory, each up to its limit. (The zip reader
  in `formats` exists; its limits are those of the official patches and become parameters.)
- **Nothing in a package is run**, no address is opened, no path outside the package is read. Web links in the author's
  texts are plain text.
- Parsers (JSON, texts, galaxy, package, container of the video) are fuzzed with and without valid structure, as the
  save and the zip reader. The whole evaluation is fuzzed too: random valid campaigns on a synthetic game for 50 turns
  must never crash or leave the allowed ranges.
- **Files of the original** in a package: the program does not judge where pictures and sounds come from, as for mods (S103, S111;
  [`campaign-next.md`](campaign-next.md) section 6.5). Archives and saves of the original do not get in all the same: only the format's
  own kinds of files are allowed.
- Errors are sentences with file, station and value, in English and German; those that the editor can cause stand in one table for the game, the tool and the
  editor (`campaign/fault_words`, #1744), those of a slip in the writing of a file in `core/json_words`. A campaign with an error cannot be started; one with a warning can.

## 14. What has to be built, by layer

| Layer | New |
|---|---|
| `core` / `mods` | strict JSON reader (copy of a4's), package reader with limits |
| `sim` | `mission.hpp`: conditions, effects, evaluation, mission state; commands of the issuer *campaign*; battle and loss counters; ship group marks; treaty locks; allowed and forbidden things; given opponents instead of drawn ones; a galaxy from a file |
| `campaign` (new, beside `content` and `save`) | the campaign model, checks, the run (a pure state machine), the bag, points. No SDL, no pictures: fully testable |
| `save` | sections `CAMP`, `MISN`, `CDEF`, the `.omrun` file |
| `ui` | campaign list, briefing box, goals window and tracker, choice, picture and text steps, result, score card, chart of the run; entry points for scenes with foreign texts |
| `app` | the flow from station to station, the place in `end_turn` (after `sim::run_turn`, before `check_game_end`), map end |
| `cli` | `openmoo2-tool campaign format` (built, #1498), `check`, `numbers` and `stars` (built, #1748, #1750), `pack` and `info` (built, #465), `video-help`, with `--json`; `check` is the same code as in the editor |
| `editor`, `editor_ui` (new) | [`campaign-editor.md`](campaign-editor.md) |

**What the simulation lacked when this was written:** built since then are the state of a map and its evaluation, the end of a map
without the original's end check, opponents chosen by the author, gifts and reinforcements, marks for ship groups, locks for treaties
and held ships (sections 18, 19), and the counts of a map (section 22). Still missing: orders to move and attack; lists of
forbidden technologies and buildings; a galaxy that does not come from the generator; a map with the human alone (the generator makes
2 to 13 empires).

## 15. Plan of work

Each step gives something that can be played or shown. S = up to a day, M = a few days, L = a week or more of agent
work. **The steps that are left are cut smaller and ordered anew in [`campaign-next.md`](campaign-next.md)** (2026-12-24; a proposal, but for what its section 9 names as decided), with
what a long story needs from the format; the numbers below stay as names.

| # | Step | What can be played afterwards | Size | Needs |
|---|---|---|---|---|
| 1 (built, #620) | **Two maps from start to score card**: JSON reader, reduced format (map, ending), generated maps with a seed, conditions marked "today", goals and elimination, plain briefing and result boxes, `CAMP` / `MISN` / `CDEF` in the save, simple card | [one map](campaign-format/one-map/campaign.json), or several behind each other; save and load in the middle | L | - |
| 2 | **Briefing, goals window, tracker, recap** in the look of the game | the same, as it should feel | M | 1 |
| 3 (the branches built, #1778, section 21; `.omrun` and restart, #2103, section 24; chart open) | **Branches**: choices, flags, counters, link `lost`, epilogue by condition, chart of the run, `.omrun`, restart from a station | a story with three endings | M | 1 |
| 4 | **Sequences**: picture, text, audience and other scenes, clips of the game, Smacker files, skipping, journal | the owner's "race appears, speaks, OK, map starts" | M | 1 |
| 5 (built, #621) | **Given opponents and `at_start`**: races, banners, relations, money, technologies, explored places | maps that begin in the middle of a story | M | 1 |
| 6 (ships, groups, holds, presents and locks built, #621; the rest open) | **Events**: the rest of the effects, reinforcements, battle and loss counters, ship groups, locks, forbidden things | convoys, betrayals, defence until relief arrives | L | 5 |
| 7 (built, #2488, #2524, #2525) | **The bag**: money, technologies, leaders, ships, choice by the player, lower bounds | a fleet that makes the whole way | M | 5 |
| 8 (file, tool and fuzzer #465, drops and conflicts #2526) | **Packages**: `.omcampaign`, campaign list, limits, checks as a tool, fuzzing | campaigns of other people | M | 1, shares code with #158 |
| 9 | **Editor, first part**: chart, texts, checks, undo, backups, play from here, guided start, pack | anybody can build a story from generated maps; goals as a list | L | 3, 8, the owner's choice of the look |
| 10 | **Editor, second part**: goals and events as sentences | the same without reading a manual | M | 6, 9 |
| 11 | **Editor, third part**: sequence page with preview, languages side by side, own pictures and sound | finished looking campaigns | M | 4, 9 |
| 12 | **Score card, medals, replay, best list**, picture of the card | the end of the run as a reward | M | 3, 6 |
| 13 | **Editor, fourth part**: map page with empires and places on the generated galaxy, freeze, from a saved game | goals at stars picked on the map | L | 5, 9 |
| 14 | **The first campaign** (#289), with all thirteen peoples at once (decided 2026-12-24, S108); what is missing on the way is added | the story | L | 2 to 12, its script |
| 15 | **Hand-made galaxies** drawn star by star | free maps | L | 13 |
| 16 | **Video** (WebM) | own films | M | 4, the owner's decision |

1 to 4 are the core; 5, 6, 7 and 8 can run side by side after it. The story agent can write its first two maps as files
after step 4.

## 16. Tests

- Unit tests of every condition and effect on a synthetic game, each with its refusal; the evaluation order; all links
  of the model.
- The example campaign runs headless in CI without game data as far as the model goes, and completely on the owner's PC
  with an input script, from the list to the card, with save and load after each station; the same commands twice give
  the same file.
- Without a campaign the turn loop gives the same bytes as before (the existing parity tests).
- `check_game_texts.py`, run by hand, goes over the first campaign's files: ids and placeholders only.
- An independent test agent plays every step in the running program (project rule 12).

## 17. Open decisions

Collected with recommendations in ADR [0014](../decisions/0014-campaigns.md).

## 18. What is built (step 1, #620)

**Playable:** a campaign in a folder (`campaign.json`, `text/<language>.json`) with one map or several behind each other and
its endings. `--campaigns` opens the list over the main menu, `--campaign FOLDER --campaign-level easy|normal|hard` starts
one at once (with `--campaign-choices "race=9,size=1"` also without the windows at its start), `--campaign-dir DIR` names the folder of the list (default: `campaigns` beside the folder of the saves). Those made with the editor lie in its folder `work` (#1638).

| Part | Where |
|---|---|
| Strict JSON reader (whole numbers only, line of every value); the writer | `core/json`, `core/json_write` |
| Conditions, orders, evaluation, state of a map | `sim/mission`; `apply_campaign_order()` is the only place through which a campaign changes a game, scripts (#159) use it too |
| Model, reader, checks, texts, sentences, files, run | `src/campaign` |
| Sections `CAMP`, `MISN`, `CDEF` | `save/remake_save`, [`remake-save.md`](remake-save.md) |
| List of the campaigns; boxes with a title; the box of a choice | `ui/campaign_list_screen`, `ui/titled_box`, `ui/choice_box` |
| Start, end of a turn, end of a map, save and load | `app/campaign_game`, the words in `app/campaign_boxes` |

A campaign with a mistake stands in the list under the title of its files (`campaign::title_of`) with a plain "not finished yet"; the
sentences for who writes the files stand behind DETAILS (#2035).

**What the reader accepts today.** Stations `map` (`generated`), `ending`, `sequence` with steps `text`, `game_scene`, `game_video` and `scene`, and `choice` (sections 21, 23 and 24); every condition marked "today" in section 4;
the effects `message`, `scene`, `show_goal`, `end_goal`, `set_flag`, `add`, `end_map`, `give_money`, `reveal_star`; links by result.
Section 19 adds more of both. Everything else of the format is refused with "is part of the format, but this version of the game
cannot play it yet", with file, line and station: the steps `picture` and `video` of a sequence, `map_of`, the race picks and relations of `bring` (section 26), hand-made galaxies,
pictures, flags and counters in `only_if` and `start`, the other effects. What the player chooses at the start, and what
depends on his race, is built since #994: [`campaign-start.md`](campaign-start.md), for authors [`../campaign-start-guide.md`](../campaign-start-guide.md). The large
[example](campaign-format/example/campaign.json) therefore cannot be played yet; [`one-map`](campaign-format/one-map/campaign.json)
can.

**Changed or added while building, and why:**

- **`"saving": "never"`** at the top of the file (else `any_time`): no save, no auto-save, no points and medals, back to the
  main menu at the end. The tutorial needs it (S78).
- **`game`** of a map: `tactical_combat`, `random_events`, `invaders` (all on when left out). These switches of a new game
  decide how a map plays, and the format had no place for them.
- **What loses a map is written as a fact** ("The empire X is destroyed", "You hold fewer than 3 star systems"), a goal as a
  task (#1205); `not` turns the fact round. A defeat without a rule of the author (own empire gone, another one elected, a
  hidden goal missed) has its reason in the result window (#1212).
- **Escape before the first map** goes back: from the first window to the main menu, else by one window (#1213).
- **Another galaxy because of own rule tables** (`--rules`) is said with that reason (#1214).
- **Goals are not judged before the first turn** (section 5), else a map could be over before the player sees it.
- **A link without `on` does not catch a defeat** (section 3), else the promise "without a link for `lost` the player tries
  again" would not hold.
- **`fleet_strength`** waits (section 4); **`owns_star`** has a rule of its own that does not depend on who looks.
- **The game's own victories** are asked and taken back every turn. An accepted ruling of the council is forgotten then,
  or it would end every later turn again; the empires talk to each other as after a meeting that elected nobody (#963).
- **A goal ended by an event** (`end_goal` with `reached`) has its effects like any other, right after the event's own order.
- **A long description:** the list of campaigns shows about seven lines of the description (or of the reason a campaign cannot be played). One that does not fit ends in "..." above the line "Click here or press R to read all of it", which opens it in boxes of the game. `campaign check` warns at a description of more than 380 letters (#1843).
- **What the checks tell:** at most 50 mistakes and 50 warnings, each counted for itself. One slip is one sentence (#1747): of a file of texts with a mistake, and of a
  language without a file, no single text is told as missing. A file whose name is nearly right (`text/en.json.txt`) is a warning; so is a link behind one that always fits first. A file in `text/` whose language is not in
  `languages` is not used (warning). A placeholder that names a place or an empire its own map does not have, or no variable, is a warning,
  also `{place:first/gate}`, which the game cannot fill yet; an ending knows the places and empires that every map leading to it has. A number behind
  the end of its list (`{race:13}`) is a warning too and stays as it is. So are two rule options that exclude each other.
- **A map with a fixed seed is the same on every level** (#958): the game draws stronger races and more monsters on its two highest
  levels, which makes another galaxy from the same seed. So races and galaxy are drawn for the level `normal` stands for, and the
  chosen level decides the rest (production, money and temper of the computer players). A map with `"seed": "random"` keeps the
  original's draws. The fingerprint is therefore one for all levels, taken on any of them.
- **`"rules": { "preset": "none" }`** means the rules of the original, not its slips in the windows: what the Remake always did
  is on all the same ([`rule-options.md`](rule-options.md) "Running games", #1030).
- **`options`** adds switches to the preset, and with a minus takes one away: `"-fix.ui.queue_moves"`.
- **"recommended" grows with the program, a map with a fixed seed does not** (#1029). Its galaxy is made with the seven repairs of the
  generator that format 1.0 names (`generator_repairs`, `src/campaign/src/checks.cpp`: `fix.galaxy.generator_quirks`,
  `home_planet_minimum`, `lone_wormhole`, `nebula_kind_repeat`, `nebula_mark`, `neighbour_promise` and
  `fix.newgame.advanced_start_lists`). A repair of the generator that comes later is not among them; an author who wants it names it
  in `options`. `tests/campaign/options_test.cpp` turns red when a new one comes, so that somebody decides. All other repairs
  (colonies, battles, screens) are those of today's "recommended", also in such a map. A map with `"seed": "random"` takes today's.
- **"Stronger neighbour planet"** in a map with a fixed seed may improve a planet that cannot be reached at first, as it did before 2026-12-27; a map
  with `"seed": "random"` improves one that can be settled (#1485, [`rule-options.md`](rule-options.md) "The planet near each home").
- **The shape of the galaxy** is named by the author (`opt.galaxy.shape_16_9`, `_21_9`, `_32_9`). The names of before (`opt.galaxy.wide`,
  `_21_9`, `_32_9`) stay valid and give the map of before, with the original's number of stars (#1430). In a map with a fixed seed the shapes of today
  are as high as the original's and only wider, as they were first made; with `"seed": "random"` they have the form of the window (#1683, [`large-galaxies.md`](large-galaxies.md)). Such a map is made anew when the
  player tries it again, so in a run that began with a version from before that a second try of a wide map gives another galaxy than the first.
- **Loss of money** stops at 0; an empire in debt loses nothing more. **An event's `end_map`** counts before goals and
  failures of the same turn.
- **No hall of fame** for a campaign; the campaign's own best list is step 12. "Play on" after a victory and the change of the
  difficulty between two maps are not built: the level stays.
- **Replay (#300):** a turn in which the campaign changed the game is recorded as it was, since the replay does not know the
  campaign. So is an order given while the campaign holds ships or treaties.
- The program writes the **fingerprint** of every map it starts to its log (`campaign map ...: fingerprint 2-...`), for the
  author to copy, and behind it the one with `3-`, which leaves out the home planets, for a map whose race can be chosen (#994). One with `2-` before the 64 digits also covers the wormhole and the nebula of every star (since 2026-12-25). One
  without it is of the first kind and stays valid: it is compared as before, without them. A program of the first kind refuses `2-`. The generator reads the letter widths and nebulae of the player's data; measured 2026-12-24 with version 1.31
  in English, German, French, Spanish and Italian: the same four maps (seeds 5 and 1207 at size 0, 77 at size 1, 4242 at size 3) were equal in
  all of them (1207 in English and German only). Other editions are not measured, so a campaign with places should carry the
  fingerprint.

**Classic** has no campaigns: the options are refused, and a save of a campaign cannot be loaded there. Without a campaign no
draw, no byte of a save and no pixel changes (`tests/app/campaign_game_test.cpp`, `campaign_play_data_test.cpp`,
`tests/save/remake_save_campaign_test.cpp`); the key O on the map stays free.

## 19. A given start, ships that come and ships that stay (steps 5 and 6, #621)

The sample [`the-watch`](campaign-format/the-watch/campaign.json) uses most of this section; [`the-ledger`](campaign-format/the-ledger/campaign.json) has a script (#159).

**Who takes part.** An empire with `"control": "computer"` may have `race`, `banner`, `personality` (0 to 5) and `ruler` (a text
key). What is left out is drawn from the seed, around what is given. Two empires with one race or one banner are an error. The
player's own race, banner and ruler stand in `player`.

**What they have.** `at_start` takes the same effects as every event; it runs once, before the first turn and before the briefing.
The first-turn save keeps the opening messages in order, even when there are none. Loading never repeats the starting orders or tests the events again.
For older saves the game reads messages from the starting orders, events marked as fired and their reached goals, then the saved script texts. Older saves can lack the original position of a script warning.

| Effect | Fields | What happens |
|---|---|---|
| `create_ships` | `who`, `place`, `design`, `count` (1 to 20), `group`, `hold` | the ships are in orbit at once; the star is known to the empire |
| `create_ships` of a raid | `who`: `invaders` or `monsters`, `place`, `design`, `count`, `group`, `hold` | see "A raid" below (#2928) |
| `game_event` | `event`: `closed_road`, `turns` (1 to 100) | see "Closed roads" below (#2928) |
| `remove_group` | `group` | the ships that are left leave the game; officers stay employed. A ship in refit leaves the build list of its yard, too, and the next item gets the production; a player's list that is empty then makes trade goods (#2264) |
| `remove_ships` | `who` | the same for all ships of an empire that belong to no group: the ones a new game gives (#532) |
| `order` | `group`, `order`: `stay` or `free` | see below |
| `create_colony` | `who`, `place`, `orbit`, `count` | a colony with so many people, at most as many as the planet takes. Without `orbit` the free planet with the most room. It works with every `tech_level` and as often as the game has room for colonies; an own outpost there becomes the colony |
| `change_planet` | `place`, `orbit`, `climate` (0 to 9, from hostile to a paradise), `minerals` (0 to 4), `size` (0 to 4, may be missing) | a planet without a colony or an outpost is another one from then on: food, room for people and production follow. Its gravity and special stay, and its size without `size`. The fingerprint of the galaxy is that of the galaxy before it (#1809) |
| `give_building` | `who`, `place`, `orbit`, `number` | a building that stays (not 11, 17, 37, 44, 48, which are used up); without `orbit` in the largest colony there. Number 45 slows foreign ships near the star: fleets on their way there show the new number of turns at once (#2262) |
| `give_leader` | `who`, `number` | a free leader (0 to 66) starts serving the empire |
| `give_technology` | `who`, `number` | with everything that hangs on it: designs, range, marks |
| `set_treaty` | `who`, `whom`, `treaty`: `none`, `non_aggression`, `alliance`, `trade`, `research` | the two know each other from then on; a war between them ends. `trade` and `research` stand beside a pact; `none` ends the pact, trade and research, and nobody is blamed for it. After a war computer players keep the peace for 30 turns, as after every peace of the game |
| `declare_war` | `who`, `whom` | `who` is the one who declares it |
| `lock_treaty` | `who`, `whom`, `turns` | the treaty, the war or "nothing" stays for so many turns. Nobody signs, breaks, declares or makes peace; the player is told so. Trade and research are not locked. An offer that was on its way when the lock came is void: whoever agrees to it pays nothing and is told so, and a declaration of war that nobody has heard yet is taken back (#1536). A truce that would run out in that time holds until the lock ends (#1721), and the total war after the player refused the election of another empire waits for the end of the lock (#2308). When the player refuses their own election, the other candidate declares war once the lock expires (#2326); trade, research and tribute between the two last until then and end with it, and the summary of that turn tells the player why. Only a refusal records this in `MISN` as `council_war`. Old saves without that line continue as before. A campaign effect that replaces the treaty ends the lock and cancels that pending declaration |
| `change_relation` | `who`, `whom`, `amount` (-200 to 200) | both think so much better or worse of each other (the scale ends at -100 and 100) |

`orbit` is the orbit of the planet at the star, 0 to 4 from the inside; empty ones count, too.

**Designs** (`designs` of a map): `hull` 0 to 5, `picture` 0 to 7, `drive` 0 to 6 (0 = none), `armour` 1 to 6, `shield` and `computer`
0 to 5, up to eight `weapons` (`number`, `count`, `arc`, `mods`, `ammo`) and eight `specials`. A part that is left out is the best one the
empire knows. `arc` (beams): `front` (the default), `front_wide`, `back_wide`, `back`, `all`. `ammo` (missiles): 2, 5, 10,
15 or 20 shots, 5 when left out or any other number. `mods` is a number made of bits: 2 heavy mount or 4 point defence (not
both: then the checks warn, and it is a heavy mount); the other bits have no table here yet. Nothing asks whether the empire knows a part or whether the hull has room for it: the ship is a present. The kinds
`colony_ship`, `outpost_ship` and `transport` are designed by the game itself. `name` is a text key, at most 15 letters (a ruler's
name at most 14); a longer one is cut, and the checks say so.

New drives come to every ship in orbit by themselves, as in every game. A ship **of a group** keeps what its author gave it when that
is no drive at all or a better one than its empire has; a ship without a group gets the drive of its empire at the end of the turn.
A ship that came along from an earlier map keeps a better one with and without a group (#2885); a weaker one is improved as in every game.
On a map with `"tactical_combat": false` the game gives every warship the parts of its class each turn, as the original does without
battles by hand: of an author's design only the hull, the picture and the name stay.

### A held ship

`"hold": true` or the order `stay`; only for ships of a computer player. It stays in its place until the order `free`:

| Rule that would move or remove it | What happens now |
|---|---|
| the fleet planner (attack, defence, escort, invasion, guarding, gathering, scouting) | does not see it. It counts as strength at its star for everybody, as any ship |
| colony ships settle, transports land or fill a garrison | not this one |
| retreat in a battle by hand (hopeless, no ammunition) | never; it plays on as in any other fight |
| the losing or weaker side withdraws after a battle, also in a hyperspace flux | it stays |
| recall of ships without supply | not this one |
| scrapping without money, refits | not this one; ordinary ships and buildings go first. It costs command points as any ship |
| the event in which a ship is lost | takes another one |
| peace, a pact, a council, an empire that joins another computer player | it stays, under its new owner in the last case |

**What still ends it:** it is destroyed or captured in a battle; its empire is eliminated (then all its ships go); its empire joins the
human, who may then order it as his own. An unarmed ship counts as beaten when the armed ones beside it are beaten, as always.

A held ship still attacks: at a star of an enemy it does so every turn. Two things an author should know: the player sees a battle
only when there is a war or he attacks, and monsters and other empires may come by. So a guard should be strong enough for its
place, or come only in the turn in which it is needed (an event with `turn_reached`), as the tutorial wants it.

**Names of places** (#807): the `name` of a place is written into its star when the map starts, in the player's language, so briefing,
messages and map say the same. It is a part of the game from then on: saved with it, and when the player gives the star another name,
the texts of the campaign follow. A place without a `name` keeps the star's own. What fits: 14 characters, and before the last one
at most 112 pixels in the font of the game's own name prompt ([`new-game.md`](../re/new-game.md)); letters, digits, simple signs and the
German umlauts, not `[ ] { } $ # |`, under which the German fonts keep their umlauts. A name that does not fit, and two places at one
star, are mistakes with file, line and station: nothing is cut. (In a saved game they are warnings: a name is cut to 14 characters,
and of two places at one star the last name stays, #1410.) The width is measured with the fonts of the player's data, in all
languages of the campaign, before it starts.

**Treaty locks in battle and on the map.** A computer empire gives up a star in return for peace. While the campaign
locks the war, the attack continues without that offer. A pending surrender in a save is dropped during a locked war.
Locking the peace after the deal still lets the attacker take the star (#2590). A secret plan against an empire can still be made,
but sends no fleet while the treaty between the two empires is locked (#2591). A truce on its own still allows the trip.

**How it works.** The marks are no part of the records of the game: `sim/campaign_marks.hpp` keeps the group and the hold of every
ship and the locks beside the ship and the player table (`RecordTable::mark`), so they go with the tables through every part of a turn.
The mark goes when the ship goes. Without a campaign there are no marks, and every question ends at once with "no". The orders are in
`sim/campaign_orders.cpp`; none of them draws from the game's random stream, and every one that changed something stands in the journal
(`<stardate> campaign create_ships who=1 star=4 ...`). A turn with marks is recorded for the replay as it was.

**Measured** (`tests/save/campaign_ships_test.cpp`, made-up names, the program's own rules, 2026-12-24):

- 100 small galaxies on all five levels, 50 turns each, four ships held in each (two warships, one of them without a drive, a colony
  ship and a transport): out of supply, at the empire's home, near it, or at the human's home in a war. All were in their place at
  every turn end, through peace after 25 turns, two bankruptcies and 31 battles at their stars. The warships were strong on purpose, so
  that no battle ended them. The same warship beside them, not held, was gone in all 100.
- The end of the tutorial: a tiny ship without weapons and one with a single weak beam against one good ship of the player, played by
  AUTO in 100 galaxies. Held: both destroyed in the first turn in all 100, the player's ship never lost. Not held: they fled in 88.
- The computed battle (hand-fought battles off) asks other numbers of a ship: there the same good ship was lost in 26 of 100. For a
  map without hand-fought battles give the player more than one ship.

**Not built:** the orders `move` and `attack_star`, `turns` of an order (use an event with `free`),
`hand_over_star`, `spawn_monster`, `allow` and `forbid` for buildings and hull classes.

### A raid (#2928)

Step 9 of [`campaign-next.md`](campaign-next.md), first hand-in. For authors: [`../campaign-start-guide.md`](../campaign-start-guide.md) section 11.

`create_ships` with `"who": "invaders"` or `"monsters"` and a design of the kind `invader` (`hull` 0 to 4) or `monster` (`monster` 0 to 4). The ships are the game's own; an author chooses kind and number.
They belong to the side the game gives its invaders and monsters, so battles, blockades, the defence of the computer players and the names on the map are those of every game.

A mark on each ship (`kShipRaidBit` in `sim/campaign_marks.hpp`, a line `raid <slot>` in `MISN`) keeps the game's own rules for these sides away from it:

| Rule of the game | For a raid |
|---|---|
| a monster in orbit flies to the next colony before the battles; one kind breeds | not this one, and it does not count among those that breed |
| invaders leave after the battles or after a bombed colony; monsters leave by a draw | without `hold` it leaves after the battles of its first turn, all kinds alike and without a draw; held it stays |
| the counters of the invaders (built, on their way) | neither its loss nor its leaving is counted: the next wave of the game's own is as large as without it |
| the events of the monsters, and the news that tell of them | untouched, also when it bombs a colony or is beaten, alone or beside a monster that guards the star; a monster's kind can come by itself meanwhile |
| one monster asks a person for money | not when only a raid is at the star |
| a monster that can fly is seen within the range of the scanners only | a raid also by whoever has explored the star: the story speaks of it |
| the guardian and another side of this kind at one star | the guardian destroys a raid as it would every other |

A captured ship is no raider any more and has no group. `guard_gone` takes monsters of a raid for a guard, for they bar the star as one. No order draws from the game's random stream.

### Closed roads (#2928)

`game_event` with `closed_road` sets the game's own event to "running" and a mark with the number of turns (`kRoadTurns`, line `roads <turns>` in `MISN`). While the mark is there, the event counts it down at each
turn end and draws nothing; at 0 it ends as always, with its news. Everything that asks for the event (orders, the planner of the computer players, lost battles, the corner of the map) needs no change. An event of
the game's own that runs already takes the new length.

Ships that have an order but are still at their star when the roads close stay there, as if the event had refused them (`stop_departures`). What the game's own event allows is allowed here: ships under way fly on, races that
do not mind it fly, and so does a fleet to the home of the invaders.

**Measured** (`tests/save/campaign_raids_test.cpp`, 2027-01-01): 100 galaxies on all five levels, 50 turns each, with a raid in empty space, one at a home and a third that comes and goes, and the roads closed three times.
Every held raid was in its place at every turn end or had been beaten there: the 100 in empty space all stood to the end, 50 of the 100 at a home were beaten. Raids, monsters and invaders attacked 550 times. Each
game also had a wave of the game's own invaders, and their counters were exactly the ships of the game's own at every turn end.

## 20. A guide on a map (#532, #529)

A map may have a `guide`: steps that say what to do next. The tutorial ([`tutorial.md`](tutorial.md)) is a campaign made of it, in
`data/campaigns/tutorial`; every other campaign can use it for its first turns.

```json
"guide": {
  "only_marked": true,
  "steps": [
    { "id": "scout",
      "pages": [{ "text": "step.scout.1" }],
      "way": [
        { "on": "galaxy-map", "mark": "fleet", "group": "scout" },
        { "on": "fleet-panel", "mark": "ships", "group": "scout", "text": "note.one_ship" },
        { "on": "fleet-panel", "mark": "star", "place": "colony", "text": "note.send_scout" }
      ],
      "until": { "is": "sent", "group": "scout", "place": "colony" } }
  ]
}
```

- **A step** has `pages` (the box shows them one after the other, NEXT turns them), a `way` and an end, `until`. Without `until` the step only wants
  to be read.
  A text must fit into the largest box (six lines); a campaign with a longer one cannot be started, and the list of the campaigns names the text (#1088).
- **A second text for the light** (#2501): with the player's switch `tutorial_light` the marks are light instead of white corners ([`tutorial.md`](tutorial.md)). A text of a page or of the way that speaks of the
  corners may have a second one with the same name and `.light` at its end (`"step.scout.1.light"`); it is shown with that switch, and nothing refers to it. Without one the text itself is shown.
  A language that has the text but not the second one shows its own text. Older versions of the program pass it over.
- **The way** says for every screen (`on`: its name in the program) what is marked there, and with `text` what the box says there instead of the last
  page. Of several entries for one screen the first that is not done yet counts, so a step may ask for three clicks on one screen.
- **`look_at`** (a place of the map, may be missing): before the box of the step appears, the star map shows where that place is (#1010, S110). The map comes
  closer until the star stands large in the middle, the star gets a little smaller and larger again three times (to 80 % of its size, #2614), and the map goes back to exactly where it was, about three seconds in
  all; the eye follows the star to its place. `ui::MapVisit` has the clock and the way; the views and sizes are those of the seamless zoom, also when that
  setting is off. A click or a key ends it at once and does nothing else. With "Calm pictures" nothing moves or blinks: the step marks
  the star at once with its still brackets, and a steady ring of light round them says where it is (#2463). A star outside the window: it ends with the whole galaxy. Never in Classic (it has no campaigns, and its map refuses it).
- **SKIP STEP does the step** (S80): the program clicks the marked places one after the other, slowly enough to follow, until the step is done. So
  every step that can be skipped can also be done, and a test plays the whole guide that way (`--guide-play`, `--guide-choice`).
- **A map without the screens before it** (a second attempt after a defeat, a loaded game): the steps that speak only of the screens of a new game, or of the question for the
  star's name, count as done (#1085).
- **END GUIDE:** in a campaign with `"saving": "never"` one question, then the main menu (S78); else only the guide ends and the game goes on.
- While the guide speaks the map shows no box with goals at its start, and none with its result when the last step ends together with the map: the guide has said both. When it
  ends before the map does (it spoke of the first turns only, or END GUIDE), the goals come over the map at that moment, and at the end the result as on every map. A defeat always has its box (#1087).

| `mark` | With | What it is |
|---|---|---|
| `none` | - | the box only speaks |
| `button` | `button`: one name, or a list of up to four of which the player takes one | `research`, `colonies`, `planets`, `races`, `turn`, `back`, `accept`, `change`, `send_colony`, `audience`, `declare_war`, `leave`, `yes`, `done`, `wait`, `auto`, `invade`, `bombard` |
| `star` | `place` | on the map, also under the fleet box |
| `fleet` | `group` | its icon on the map |
| `ships` | `group` | in the fleet box exactly these ships are to be chosen: the next one whose choice is wrong is marked |
| `line` | `number` or `place` | a technology, a race, something to build (codes of the build list), or a colony; on the banners all colours |
| `planet` | `place`, `orbit` | in the list of the planets, or in the box that asks whom to attack |
| `empire` | `who` | its portrait; on another page of the races the button that leads there |
| `colonist`, `job` | `job`: `farmer`, `worker`, `scientist` | the last one with this work; the row to put him down |
| `ship`, `near_ship` | `group` | in a battle: a ship; the free cell the current ship reaches that is nearest to it |
| `current` | - | the ship whose turn it is |
| `radar` | `group` | in a battle: its dot on the radar, until the ship itself is in sight. While a missile warning stands in the place of the radar nothing is marked, locked or clicked: the player answers it |
| `anywhere` | - | the screen goes on with a click |

On `landing` the button `accept` is that of the question for the star's name, which stands on the scene after the click (#1097).

| `until` | With | Done when |
|---|---|---|
| `read` | - | NEXT was pressed (also without `until`) |
| `screen` | `screen` | it shows |
| `left` | `screen`, `instead` (may be missing) | it was open during the step and is closed again; `instead` names the window a setting of the player opens in its place (a click on a star may open the colony) |
| `chosen` | - | one of the marked buttons was clicked |
| `sent` | `group`, `place` | all ships that are left have this course, or are there |
| `researching` | `number` | it is the project |
| `building_first` | `place`, `number` | it is the first thing in the colony's list |
| `works` | `place`, `job`, `count` | at least so many work there |
| `war_declared` | `who` | the player has declared war on it: it begins when the turn ends |
| `beaten` | `group` | no ship of it is left, already during the battle |
| `moved` | - | in a battle: the ship whose turn it was has moved, or it is another ship's turn |
| any condition of section 4 | as there | it is true in the game as it is now, also between two turns |

**What reacts** (`"only_marked": true`, the default): the marked place, the buttons of the box (also with the arrows, Tab and Enter, [`play-without-mouse.md`](play-without-mouse.md)), right clicks that explain, the pointer. A right click
that would leave the screen in place of explaining something does nothing (`Screen::left_by_right_click`: the build screen, and the rules beside their options, #1405). Always allowed:
the menu of the game (GAME, Escape on the map and in a battle), help and settings (F1 and F10, or the key the player has given to help), Alt+F4 and the window's X, and Escape or RETURN from a screen the player
opened. Everything else does nothing; the mark and the box light up once. **Nobody gets stuck:** a window the step says nothing about (a report, a
question of the game) reacts as always and has no box; a question belongs to the step only when a screen of its way asks it, and never when it is one of the
program (leave, load, another copy of the game: `ConfirmBoxScreen::set_beside_game`, #1069); a screen that is not on the way marks its own way back; and when the marked thing is not in
sight, nothing is locked. **The second half of a double click** on the box, or on something in whose place the box stands by now, counts for nothing for half a
second (`TutorialLayer::second_click`, #1406): SKIP STEP comes to the place of NEXT. When the ships a step wants to send are gone (scrapped, lost), the guide says so and ends; where nothing is saved it asks whether to go back
to the main menu (#1079). `"only_marked": false` only shows and locks nothing; its box is then used with the mouse only.

**The box** never lies over the marked place, over the parts of the screen it speaks of, or over a ship in a battle; when there is no room only the mark
shows. The marks are those of [`tutorial.md`](tutorial.md) ("Marks").

**Other new parts:** the effect `remove_ships` (`who`) takes all ships of an empire that belong to no group, so an author can replace the ships of
the start. `"screens": "new_game"` in `player` begins the campaign with all windows of a new game; they are set as the file says, the player confirms
them and chooses a name and a banner. Since #994 it needs no guide: what the campaign has set does not react there and says so (#1086).

**How it works.** `campaign/guide.hpp` is the model. Every screen answers `guide_place()` itself: where is this part, what has to be clicked, is it
done (`ui/guide_places.*`). `app/campaign_guide.*` asks the screen on top, draws the box of `ui/tutorial_layer.*`, lets events through or not, and
clicks. It gives no order of its own and changes no rule; the step it is at is saved with the map (line `guide N` of the section `MISN`) when the campaign can be
saved. Without a campaign, and in Classic, it never draws and never takes an event.

## 21. A story that branches (#1778, step 1 of [`campaign-next.md`](campaign-next.md))

The sample [`three-endings`](campaign-format/three-endings/campaign.json) uses all of this; for authors: [`../campaign-start-guide.md`](../campaign-start-guide.md) section 5.

**Where it is.** `Station::links` holds the ways on from a map or a sequence; those of a choice are its options, and `ways_of()` gives both alike, for the checks, the first
maps and the texts. In the code a choice is a `Fork`, because `Choices` are the answers at the start. `campaign/run` has the pure functions: `holds()`, `pages_now()`, `after_sequence()`,
`after_fork()`, `after_map()`. `app/campaign_game` goes from station to station, `app/campaign_boxes` makes the words.

**What is asked when.** `when` of a link, of a step, of a page of the briefing or the epilogue, and `needs` of an option may ask for `flag`, `counter`, `difficulty`, `chosen` and
`race_pick`, also with `all`, `any`, `not`. What the start can answer is decided there (`settled()`); flags and counters wait until the story comes to the place. The order:

| Station | Order |
|---|---|
| map | the map ends; its links are asked with the variables as it left them. A defeat whose links do not fit means: try again, with the variables of before |
| sequence | the steps are shown, `then` changes the story, the links are asked with what it has changed |
| choice | `needs` of all options, the player takes one, its `then`, its `to` |
| ending | the epilogue, then the sum |

`then` between two maps knows only `set_flag` and `add`: there is no galaxy to change. A counter stays within its limits as on a map.

**The box of a choice** (`ui/choice_box`) is the box with a title that the campaign uses everywhere. Options have numbers; one whose `needs` is not true stays, dim, with "-" for its number
and `needs_text` under it, also when the race decides it. Long texts and options go on further pages with "Back" and "Next"; an option is only parted when it is longer than a page.
Mouse alone: click, the wheel for the pages, CLOSE to leave. Keyboard alone: arrows and Enter, the numbers 1 to 6, Page Up and Page Down. For a quarter of a second after a page has come nothing
is taken, so a quick click through the text decides nothing. Escape and CLOSE ask whether the campaign is to be left; the finished map is
saved before, as when the window is closed, and the second half of a double click on NO is no answer. "Larger boxes" makes it larger, too.

**A story before the first map** is told over the main menu, after the windows of the start. Nobody has a game then, so its texts can name the ruler and his people, but no place and no
empire (the checks warn). The windows show what the first map behind it takes; of several the first one, and the number of empires is one that all of them hold.

**The save.** Between two maps there is still no game to save: a save made there is that of the finished map, and after a load its result comes again and the story from there. The file of the run (section 24) holds the place in the story. A line `choice <station> <option>` of `CAMP` notes each choice; a run without one is written as before. A choice the campaign does not have, or the same station twice, is refused as damaged.

**Checks of its own:** when every link of a result asks for the story, a last one without `when` must stand behind them; one option at least has no `needs`; an option with `needs` and
without `needs_text` is a warning (the player reads "Not possible now"); `on` in a sequence, and a condition or an effect that needs a map, are mistakes that say what to do instead.

## 22. What the map counts (#1814, step 6 of [`campaign-next.md`](campaign-next.md))

For authors, with every case that counts or does not: [`../campaign-start-guide.md`](../campaign-start-guide.md) section 9. Sample: [`the-count`](campaign-format/the-count/campaign.json).

**The table** (`sim/map_counts`): rows of kind, who, whom, detail (a star or a hull class) and number, each combination once, in a fixed order. A battle and a lost ship are one row each; the conditions of the
other side read it the other way round, so "won" and "lost" cannot disagree. Rows are bounded (16,000); a full table still counts every battle, only no longer for its star.

**One place fills it:** `count_turn()`, called by `evaluate_mission()` before events and goals, from `TurnState::effects`. Thefts, spies and hunger come from the reports every turn makes. Battles, ships and colonies
are reported for it only when `TurnState::counts_for_campaign` is set, which the program does on a map that asks for counts: a game without one reports, counts and saves nothing new. The switch changes no table and no
random number (a test plays the same games with and without it).

**Where a battle is counted:** in the battle step, around the call that fights it (`BattleTally` in `sim/turn.cpp`), by comparing the ships before it with those after its result is in the tables. So the tactical
battle on the screen, the one with AUTO, the one resolved at once and one that was broken off and then resolved go the same way. Ships that go afterwards for the same reason (unarmed ones, a hyperspace flux, no way
home) are counted for the side they fought against last. When the guardian attacks and is still at its star after the last round, the campaign and empire records count a draw (#2589). This leaves the battle result and prize rules unchanged. The report of the battle and the line in the message log say "nobody won", too, for a battle by hand as for a computed one (`told_summary()`, #3045); Classic keeps the original's words.

**The start:** `of_start` and `since` need the numbers of the start. `make_mission()` lists what is asked for (`Mission::bases`), `begin_mission()` takes the numbers after `at_start`.

**The save:** lines `start <n>` and `count <kind> <who> <whom> <detail> <n>` in `MISN`, only when there are any. A map counts only when one of its conditions asks for it (`Mission::counts`), so a campaign without such conditions is written as before, and the program
version before this one still reads its saves; older saves are read as before; a campaign that was saved before
this counts from the load on, but none of those asks for it. A line out of its order, twice, of an unknown kind, or with a number no table can have is refused as damaged, also a star the galaxy does not have.

## 23. Somebody speaks (#1937, step 3 of [`campaign-next.md`](campaign-next.md))

For authors: [`../campaign-start-guide.md`](../campaign-start-guide.md) section 10. Sample: [`the-visitors`](campaign-format/the-visitors/campaign.json).

**Where it is.** `Campaign::scenes` holds the talks, `Step` the steps of a sequence. `ui/room_screen` has the two windows: `RoomScreen` (audience, news, invaders, council) and `PortraitBoxScreen` (a leader). They are not the
real screens: those are tied to a talk, a vote or the stories of a turn. They draw the same pictures at the same pace, with the words where the real ones have them, and their names give them the same music.
**The music of a room ends with the room:** the windows behind it have the music they would have without it. Help or a question over a room changes nothing.
`app/campaign_story` shows a list of things one after the other, boxes, rooms and clips, and `app/campaign_boxes` makes the words.

**In the middle of a map.** The order `show_scene` puts the scene into `MissionState::scenes`, with the turn, each once: that is the fixed moment, at the end of the turn together with the other effects. It changes no table of the
game and draws no random number. The program shows what waits behind the news and the reports (`turn_prompt`), behind the briefing at the start of a map, and before the result when the map has ended. A scene is taken away when
it is over or left, not when it opens, so a save made in it holds it (`scene <n> <turn>` in `MISN`), and one made behind it does not. A run of turns stops for it as for a message, but only when a line will be said: a scene whose lines all wait for something else goes away silently. Only the viewer whose campaign it is hears it.

A scene that only tells something is shown also when the empire that speaks is gone. What the player answers: section 25.

**When something is missing** in the player's data, `campaign_story` puts the same lines into the usual box; the log names each missing thing once, and the player reads one sentence once while the program runs. A clip that cannot
be played is left out, its text stays. Without the picture of the box itself the words stand in a plain dark one of our own (`plain_notice_box_art`). A name of who speaks that needs more than one row stands before the words; the log tells the author. Without animations a room stands still with the one who speaks in it. "Larger boxes" gives the rooms letters of double size, on more pages, and makes the box with the portrait larger.

**Escape** leaves everything a sequence still has to tell, since this step also its plain boxes; `then` of the station happens. The boxes of a briefing, a result and an epilogue go on with Escape as with every key.

**Not built:** the player's own pictures of these rooms ([`own-pictures.md`](own-pictures.md)) are not used here; voices, own pictures and own films wait.

## 24. Between two maps (#2103, #2017, step 2 of [`campaign-next.md`](campaign-next.md))

For players: "Leave, go on, begin again" on the page about campaigns. The rule: **a victory is never lost, nothing is told or asked twice, nothing goes without a word.**

**The file.** `RUN-<16 digits>.omrun` beside the saves, one for each run. The name is made from the campaign, its check number, the seed and the number of the run, so every save finds its file without a list. Layout in
`campaign/run_file.hpp`: magic, version, then `META` (who plays, where he stands, whether the result before it was read, whether a turn was played there, whether the ending was read), `CAMP` (every station he has reached, each with the lines a save has in its `CAMP`, and the names
of the map before it, for the story may name them), `CDEF` (the author's files) and `SUMS`. It is written beside and renamed; another program that has written there since loses nothing, for the stations of both are joined.

**The letters of its names** (#2149): one line `letters <language>,<language>,...` in `META` says in which data's signs the ruler and the own race are, then the names behind each station
([`data-language.md`](data-language.md) "Names in a game"). Whoever reads the file (`stored_runs`, `change_way`) turns them into the signs of the open data, so a run goes on with the right letters with other data, also
at another player's. A file from before this line, one that such a version has written again, and a name whose language is `unknown` stay as they are, and the next map then says `names unknown`, too. The form of the file is the
same: older versions pass over the line.

A file of more than 16 MB, which the reader refuses, is not written; the one before stays.

**All stations stay.** The file is no line but a set: an older save that goes another way adds its stations and takes none. `current` says where he stands. Two states are the same visit when they came there with the same results,
choices and variables (`same_visit`); a later attempt takes the place of an earlier one.

| Moment | What is noted |
|---|---|
| the first turn of a map ends | the map; before that a look into a campaign leaves no file |
| a map has ended, and behind its end something is still asked: a question, a reply he has not read, the offer to stay | nothing here; the whole game is saved in slot 10, for only that brings the question back (`keep_end_of_map`), and again after every answer. The run stands at this map until everything is answered. When the save cannot be written, the next line holds: the victory is worth more than the question |
| the player stays on the map he has won | the game is saved at once, then this map. Without a save the run stays at the next station until a turn has ended |
| a map has ended and nothing is asked (any more), before the news of its last turn | the next station, with "result not read" (`note_ended_map`). A defeat that means "try again" notes nothing: the start of the new attempt is saved |
| a sequence, a choice, an ending or a map is entered | this station; before the first map only when a choice is behind him |
| the ending was read, by somebody who really stands there | "finished" |
| the first turn after a game was loaded, and going on from the main menu | the same again, for the time of the file says which run was played last |

A mere look at an old save (`nothing_played`) adds its stations but moves nothing until he plays or decides something; an answer in a sequence is a decision. `"saving": "never"`, a test of the editor and Classic write nothing. The setting for the automatic save does not count here: it is about the slots.

**Going on** (`go_on_with`): a save of the station where the run stands goes before the file, for it holds everything the run knows and more; the newest one is taken, also of an earlier try that was played on. One that lies on the way to a further one is left out, whatever the times say, for the clock may have been wrong by hours only; when several stay after a wrong clock, each is offered with its name and date, the furthest first (`saves_of_run`). When turns were played on the map and no save of it can be read (held, damaged, gone), the player is asked before it begins anew. Else the result is shown when it was not read, and the station is entered, over the
main menu. The names of the map before come from the file, and its last date from the turns of its result (`Session::story_names`, `date_behind`). Every station behind a map has its names there: one that is noted while no map is open gets them from
the station before it on the same way (`names_behind`, #2361), so a file from before this is told right, too.

**Continue** of the main menu takes the run instead of a save when it was surely written after everything the usual rule names ([`save-games.md`](save-games.md)), or when that save is the ended map the run went on from. After a wrong clock it asks, by the same rule as for saves ([`kept-games.md`](kept-games.md) "Which one is newer"): each run once, a NO counts once he has played on, a YES at once, with every NO before it and also against the other runs (`no_to_run`, `yes_to_run`). A run he plays is settled in the same way against runs whose file has the time of a wrong clock, so the list has the one played last first. Such an answer beats the time: a wrong one does not look wrong any more once it has passed. The answers stand with those about the saves (`game_declined_states`). At the same time the run that has more maps behind it counts. A run whose campaign this program cannot open, and a map that would begin anew beside another save, are passed over and hide no older run. A run that was played on from a save of the player's own goes on with it when slot 10 holds another game. A file that cannot be read and was surely written last is named first (`unread_run_after`): a held one ends Continue, after a damaged one or one of a newer program the player may go on with the last save. When he has
said YES to the state of an ended map whose story went on, he comes to the story, too.

**A campaign that is over** (#2445): the run is finished, so Continue has none to go on with and comes to the save in slot 10, which stands before the end. It would ask and tell once more what the player has answered and read, so he is asked first
whether he wants that save all the same (`finished_run_question`). NO leads back to the menu. Once he has ended a turn there the run is not over any more. LOAD and "Stations" ask nothing.

**Begin again** (`begin_again`): a new file with the stations on the way to the chosen one, and a number of its own, one that no file and no save has yet (`again <n>`, in a save in a part of its own, `AGIN`, and only when it is not the first run). The seed stays, so the maps have the same stars. For the kept games it is
another game than the first run, so neither takes a place of the other. A program from before this says of such a save that a newer one wrote it.

**The list** has two buttons for the chosen campaign, "Go on" and "Stations" (`ui/campaign_stations_screen`), with keys W and S. A run whose campaign is not in the folder gets a line of its own; so does a file that is damaged, held or of a newer program,
with the reason. When the runs of a campaign belong to different rulers, the name of the ruler stands before the station, in the list and in the window (`ruler_before`, #2367). "Go on" takes the run played last that this program can open (`run_to_go_on`), and the line of a campaign that is not in the folder says what can still be done with its runs (#2429). **Twenty** runs (`kMostRuns`): a finished one goes first, then one without a map or a choice behind it, then the one not played for the longest time. The one that makes room goes only when the new file stands. A file that cannot be read is never removed.

**A run of somebody else.** `check_run` refuses a run, also the one in a save, that stands at a station no way from the start leads to (#2354): only along those ways the reader has made sure that there is no circle, so only
from there the story surely ends. Stations and scenes that show nothing are passed one after the other (`enter_station`, `show_scenes`), never one inside the other, for 200 of them would need too much of the stack.

**Not built:** beginning again with the new version of a campaign that was changed; the chart of the run with its unseen stations.

**Tests:** `tests/app/campaign_crash_data_test.cpp` ends the program after every single write of two runs played in turn, with a right clock, one far ahead and one far behind, also when it changes in between, with three saves of one map, and looks where Continue and "Go on" lead. A second table does the same behind the end of a map with a question open, just answered, and after the player has stayed or gone on.

## 25. The player answers; dates; playing on (#2101, step 4 of [`campaign-next.md`](campaign-next.md))

For authors: [`../campaign-start-guide.md`](../campaign-start-guide.md) section 10. Sample: [`the-visitors`](campaign-format/the-visitors/campaign.json).

**Where it is.** `Scene::answers` is the model. For the rules of a map each scene becomes a `sim::MissionTalk` (`Mission::talks`), and only the scenes that this map can show, by its briefing, its effects or an answer in one of them (`scenes_on`). `sim::answer_scene()` checks an answer and carries it out;
`app/campaign_talk` has the talks of the program, on a map and in a sequence; `ui/room_screen` lets the question lie over the room, `ui/choice_box` is the box, the same as for a choice between maps.

**A talk always ends.** `to`, and a scene that an answer shows, must stand later in the list; `again` uses its answer up; one answer has neither `needs` nor `again`. The reader demands all three, also of the files in a save, and `answer_scene()` takes no way back by itself. The fuzz target answers whatever is
asked and stops when a talk goes on for too long.

**An answer is an order of the player,** but no `sim::Command`: it needs the state of the map, and an order knows only the game. `answer_campaign()` checks it, carries it out at once on a copy, writes `campaign_answer <empire> <scene> <answer>` and the orders that follow into the journal, and ends the chain of UNDO, with words of its own (`UndoEnd::said`: who was answered need not be another empire, #2368). The
recording holds what it changed as a change of the game, as it does with everything a campaign does. What an answer tells (a message, a goal) comes behind the talk with the reports. Goals are judged at the end of the turn; `end_map` ends the map behind the talk.

**While a question waits the turn does not end.** `end_turn()` refuses, TURN brings the talk again, a run of turns stops. Escape or CLOSE puts the question off, so that the player can look at the map; that is not in a save, and a load asks at once. Before the briefing (its pages may hang on the answer) and behind
the end of the map there is no putting off, and the box shows no CLOSE. A message behind the briefing that is still open when the game is saved comes again, as every window after a turn (#2362). In a sequence Escape at the question asks whether to leave the campaign, as at a choice; Escape in what is told before it goes on to the question. With `--turns` nobody is there: `answer_by_itself()` takes the first answer that can be given and
ends the talk. Quick clicks answer nothing: the box rests, as at every choice.

**Somebody who is gone:** a scene with a question in which every empire that speaks has been destroyed is dropped at the end of the turn, and logged.

**A scene before the briefing** (`Map::first_scene`) waits from the start on with `before`, as does a scene its answers lead to. Behind the last one the variables are kept (`MissionState::briefed`): the pages of the briefing hang on
them, so the key O shows the pages that were read, whatever the map changes later (#2365); a `{counter:...}` in them shows its number of now.
A save has them in a section of its own, `brif`: `map <station> <attempt> <maps behind>`, then `value <n>` for each variable. A program from before this keeps that section and passes over it, so it reads the save; lines of another map, which such a
program has kept, count for nothing.
The messages of the start stand in a section of their own, `camx`, with who was hired on the map: a program from before it keeps that section and passes over it, and it would refuse or forget what it does not know in the others (#2702, #2703). See [the save format](remake-save.md).

**In a save** (`MISN`): `talk <scene> <turn> <answers used, a bit each> <answer whose reply is told, or -1> <before the briefing 0/1>` in the place of `scene`, which stays for a scene that only waits; `reached <goal> <turn>` and `shown <scene> <turn>` when a condition `after` asks for them, `asked <a bit for each empire>`
when one asks for `asked_for`, `play_on offered|chosen <turn of the victory>`, `date <stardate x 10>` for the list of the saved games. A map that uses none of it is written as before. A program from before this step takes a save with such a line for damaged.

**The date.** The rules, the saves, the journal and the log go on counting from 3500.0. `date_shift()` says what is added, `stardate_text()` adds it for our own words, and the views carry it: the map, the information screen with its graph, the council, the audience, the summary, the note of a quiet turn, the lists of saved
games, a replay. The stamp in a crash report is that of the rules.

**Playing on.** `evaluate_mission()` notes at a victory by goals whether a goal that is shown and not required is still open (`PlayOn::offered`); the program asks. The other goals this turn brought, reached, missed or new, are told before the question (#2364); in every other case, also when an answer closes the last goal behind the victory, the box of the result names them. Who plays on has no result any more, and from then on every end of the map is a victory: a failure, the end of the empire, `end_map` with whatever name.
The author can forbid it (#2444): `play_on` (true or false) at the top of the file, and in a map for that map alone; left out it is allowed. `make_mission()` puts it into `Mission::may_play_on`, and `asks_to_play_on()` is the one place that says whether the
player is asked. A save has the files of its campaign, so one from before goes on as it was. A program from before this does not know the word and refuses a campaign that uses it.
The turns after the victory cost neither silver nor points; gold still asks for the other goals within its turns. A victory of the game's own kind (council, all others destroyed) does not ask, for the game is over there.

**Not built:** an answer in a script; portraits beside the answers; a talk in the campaign editor (E8).

## 26. What comes along (#2488, #2524 and #2525, step 5 of [`campaign-next.md`](campaign-next.md))

For authors: [`../campaign-start-guide.md`](../campaign-start-guide.md) section 13. Sample: [`the-caravan`](campaign-format/the-caravan/campaign.json), three maps in a row.

**Where it is.** `campaign/bag` has the bag and pure functions on it, `Map::bring` is what the author wrote, `Run::bag` the bag as the station was entered. `bring_along()` takes out of it what the map says and gives it to the
human. `carry_out_order()` handles money, research and leaders. `campaign/fleet` uses the campaign ship creation routine and the game's design checks. `bag_after()` fills it when the map ends: what stayed behind, and what the empire has now.

**When.** `prepare_campaign_map()` does it on the new game before `begin_mission()`, so `at_start`, the events, the script and the numbers of the start find it there. `after_running_map()` fills the bag, always from the game as it ended;
a defeat that means "try again" keeps the old one. The limit of orders for one evaluation does not count here.

- **Money** comes on top of what a new game gives. Percentage first, then `max`, then `at_least`. Debts count as nothing.
  Only the increase that fits under the treasury limit counts as received. Any excess from the bag stays there.
- **Technologies:** the cost is that of the research field. What no branch leads to has none and is above every limit. They are given from the cheapest to the dearest, as they would be researched, so that a field of which nothing is left
  opens the next one. What the settings of the new map leave out of the game (`left_out_of_game()`: the way to the invaders, what only battles by hand need) is not brought and stays in the bag.
- **The progress of the research** (S192) comes with the technologies unless the author writes `"progress": "reset"`: the order `bring_field` finishes a field that is open, branch by branch from its beginning, up to the first one that is too dear;
  there research goes on. A field that did not come stays open, and those behind it that did come are finished all the same (`hold` of the order): on the map before, a lock may have held it shut while research went on behind it. The endless levels at the end of a branch have their number, each with its own price. They are given before the technologies. The six fields that give all their technologies are finished whenever they come, for nothing of them is left. Collected points stay behind.
  An empire that gets every technology of a field finishes it only when all technologies available on the new map come along.
  Both prices for individual research count here. For an empire that draws by lot this includes the hidden candidates of the next draw (`can_reveal`).
- **Leaders:** `bring_leader` takes him from wherever the new map has put him, out of the list of offers of any empire or from the star where he waits (whose find is gone then), sets his experience and lets him begin as after a hire, without a price. An
  offer to the same empire makes room for him. Whoever serves another empire on this map, or finds no place, stays in the bag. The most experienced take the first places by default.
  The two whose skills every new game draws (`kLeadersWithDrawnSkills`) keep theirs: they are in the bag, and the value of their hire is reckoned anew. The guardian's officer, once brought along, is not given a second time (`guardian_reward()`).
- **At the end** a leader who serves counts as he is now; one who had stayed behind and was hired anew keeps the higher experience of the two. Who is gone (dead, let go) leaves the bag, also one who had stayed behind and was hired anew. His record does not tell a dismissal, so the campaign notes it
  (`note_let_go()`, marks of the player table), only while somebody waits in the bag. Who has not served here keeps his state.
  A refused offer or death in a rival's service leaves a waiting leader in the bag. The watch starts even without starting orders.
  Loading restores a missing watch and notes waiting leaders currently in the player's service. An older save can lack the history of a dismissal or death.
  The list of arrivals also tells the battle reward whether the guardian's officer came along, even after dismissal or death. The prize ship then has no officer, whoever wins.

**In a save** the lines `bag money <n>`, `bag technologies <n>,<n>,...`, `bag fields <n>,<n>,...`, `bag levels <field> <n>`, `bag leader <number> <experience>` (for the two with drawn skills `<general> <special>` behind it) stand in `CAMP` and in the file of the run, and the same with `along` in `MISN` for what has come along into the running map.
`service 0 <word> <number>` in `MISN` records dismissals (words 0 to 2), one bit per leader, and the watched empire plus one (word 3). Hires stand as `hired <word> <number>` in `camx`. Ascending, each once, inside the limits
of the game; anything else is refused as damaged, and so is a bag in a campaign that takes nothing along. **Only a campaign with a `bring` has any of it** (`fills_bag()`): all others are played, saved and read as before. A program from before this refuses
such a campaign with a sentence.

**Ships and designs (#2525, S201).** The destination map can say
`"bring": {"ships": {"choose": 4, "max_hull": 3, "at_least": 1, "reserve": "escort", "group": "veterans"}, "leaders": {}, "designs": true}`.
An empty ship object admits every size and number. The two counts may vary by difficulty. A positive minimum needs a named design of this map within the hull limit. It fills the shortfall after selection, even on the first map. Reserves and arrivals count together for the optional group, before starting orders. `remove_ships` in `at_start` spares them with or without a group (`MissionState::arrivals`, empty once the start is over): what a player brought must not be cleared away with the fleet of the new game. A later event takes every ship without a group. An unavailable reserve leaves a shortfall in the report.

- Only the mission's human empire supplies and receives the fleet, regardless of whose turn or seat is current. Campaigns have one human. Ordinary hot-seat games never use the bag.
- Ships in orbit, travelling, ordered to move or being refitted arrive repaired at the new home star with their existing design, name, crew level and experience. Movement, damage, unfinished work and old destinations stay behind. Colony ships, outpost ships and troop transports travel as ships too. A hull still on the production list, a scrapped ship or a loss is no survivor.
- The game rebuilds each record from checked parts. A working ship can use unknown equipment without teaching the empire how to make it. A ship that flies on one map flies on the next: a mix of parts that BUILD would not offer comes along, because an author, a computer empire or the guarded system made it so (`ship_pass()`). A locked part keeps the ship waiting. Of a record whose numbers no program understands only the name is left: the report of the next map says that the ship is lost, and its officer goes free. A name, a crew level or an experience that does not fit is corrected and costs no ship. The five player design slots travel separately when `designs` is true. The newest buildable plan for each slot replaces the corresponding starting design: the player's last wish counts. What the game itself has designed for a map is no wish and stands behind all of them (`made_by_game()`). BUILD fits the new empire's drive, armour and fuel. Other plans wait. The scratch slot never travels.
- A serving officer and ship travel together or wait together. Both limits apply. Without permission to take leaders, or with a reservation or no officer place, the ship waits. A leader without a ship follows the usual rule. With no ship transfer on the campaign route the old leader rules remain unchanged.
- One page lets the player mark ships and leaders when places are contested. Marked at the start are the most experienced leaders, and of the ships without an officer the warships, the larger hulls and the better crews first (`plan_for()`), so whoever only presses Enter gets a good fleet. A ship with an officer uses both places. The bag keeps each unmarked ship, even an identical sister ship. A retry uses the original bag. After play only survivors of the current fleet join those still waiting.
- Free fleet slots are a hard limit. Excess ships wait. Command points are a soft limit. The report before the briefing lists arrivals, reserves, waiting ships and their reasons, missing reserves and the actual excess command cost per turn. The cost includes starting orders. A first-turn load uses the saved report and never creates ships again.

What does not come waits only when a map behind this one can take it (`taken_behind()`); else the page of the choice
and the report say that it stays behind (#2863). It is asked for each ship (#2886): by its size, and with an officer aboard only a
map counts that takes ships and leaders. It is asked for what that map allows, too (#3017): no ship with a part that is locked at
its start, by name or by cost, no plans without tactical battles, and no leader it keeps for its story. An officer whose ship can never come waits only when a map takes leaders and none takes
ships any more. The author is warned when ships come to a map and neither it nor a later one takes leaders. Where the
report does not list them, on a map that takes nothing at all or whose limits are 0, one sentence says so.

The report counts ships and designs by outcome, including each reason for waiting. **D** or a right click opens
the list with individual names, numbers, experience, officers and reasons. **Escape** goes straight to the briefing
from either view. When a starting order of the map takes arrivals away again, the report says so (`along gone`, their
places in the list of arrivals, from 1), and they do not wait anywhere any more. The run stands at the new map as soon
as the page of the choice opens, so closing the program there costs only the marks. The report identifies ships received as they were before an unfinished refit.

The route means the current station and those reachable through its links and forks. A decision that closes the last
route with ships releases waiting officers for selection on their own. Earlier entrances keep the original pair.
Plan collection and installation skip maps with tactical combat off. Their automatic slots are tied to hull classes.
On a tactical map, `knows` and `lacks` take effect before plans are checked and installed, before starting events.

**What travels in a ship or a plan.** Offsets are hexadecimal in the [ship record](../re/formats/save.md).
The first 99 bytes are the design. A ship in refit uses the copy made when the order was given. Its crew and officer
come from the live record. The three support kinds use the game's own design for their kind with the saved name,
drive and armour. The Guardian's prize and captured Antaran ships are known by their picture (`fixed_design()`), not
by their parts: each turn end gives ships at home the empire's best drive, and a battle without tactics renews every
part (#2860). So it is on the map where they were won or captured; a better drive they bring to a later map stays there
as with every ship that comes along (#2885). Nobody can refit them. 0.167 and 0.168 know them only with the parts of their first day, so a run file
with one has the minor version 3, and a save has the critical part `PRIZ`: those programs say that a newer one wrote it. Each part is checked for itself; only these ships may have a weapon that fires to all
four sides by its own arc number. A plan is checked as BUILD does it, but without the shots that a starting design has
for weapons other than missiles (#2861): they give no shots in a battle.

| Bytes | Field | On arrival and why |
|---|---|---|
| 00–0F | Name and terminator | Keep up to 15 letters. Change font codes with the data language for every entrance, arrival and plan. An unnamed ship gets `?`. |
| 10, 11 | Hull, kind | Keep the warship class or support kind for the size limit and the ship's role. |
| 12, 15 | Shield, computer | Keep the equipment. A locked part waits. Only a plan needs local knowledge. |
| 13, 16 | Drive, armour | A ship keeps both; a weaker drive is improved at the end of a turn. Which ships came along stands as `ship <slot>` in the section `came` (`kShipBroughtBit`, #2885). BUILD fits the local pair to plans, so locks on the old pair do not block a plan. |
| 14 | Parsecs | Derive from the fitted drive or the fixed design so movement uses valid values. |
| 17–1B | Special systems | Keep the installed bits, including AI devices beyond the eight player slots. Check their numbers and locks. |
| 1C–5B, eight groups of eight | +0–1 weapon, +2 mounted, +3 working | Keep the weapon and mount count. Restore every mount because damage is repaired. |
| Same groups | +4 arc, +5–6 modifications, +7 ammunition | Keep checked settings, including AI and strategic rack bytes even where the weapon ignores ammunition. |
| 5C | Picture | Preserve the class variant. Picture 44 keeps the prize exempt from REFIT. |
| 5D | Builder | Preserve capture as a flag. Use a different local builder for foreign ships and the local Antaran code for their ships. REFIT, relocation and salvage compare builder and owner. |
| 5E–5F, 60, 61–62 | Cost, combat speed, build date | Generate with the design on the new map. Neither a refit price nor the old calendar applies. |
| 63, 64 | Owner, mode | The campaign human receives the ship in orbit, even when another hot-seat player ended the turn. |
| 65–66, 67–68, 69–6A | Star or order, X, Y | Use the new home star and its coordinates. Old locations have no meaning here. |
| 6B, 6C, 6D | Ignore nebulae, speed, distance left | Clear with the old trip. |
| 6E, 6F, 70 | Shield, drive and computer damage | Clear on repair. |
| 71, 72–73 | Crew level, experience | Keep both so the same crew serves. |
| 74–75 | Officer | Restore both assignments together if allowed, otherwise the pair waits. No officer is −1. |
| 76–7A, 7B–7C, 7D–7E | Damaged devices, armour and structure damage | Clear on repair. |
| 7F, 80 | AI task, newly built | Clear old orders and count the arrival against command points immediately. |

**Leaders reserved for the story (#2543).** The map's `reserved_leaders` lists unique leader numbers from 0 to 66. After generation and before choosing or bringing leaders, `reserve_map_leaders` removes any starting offer or find for each one. The reservation blocks future offers to every empire and the Guardian's officer reward. The ship and the rest of the reward stay the same.
A waiting leader stays in the bag. The checks follow the ways to each map and warn about earlier hires and conflicts with `bring`.

Events and answers can `allow` or `forbid` a leader for everyone (`kind` is `leader`, `number` is one number or a list). Neither moves a serving leader. `give_leader` uses the same hire and gifts as the script order, clearing the reservation on success. A full roster, a dead leader or one already employed prevents the gift.
If the gift fills the last place, an outstanding offer that no longer fits is withdrawn before the human or computer player can pay for it.
When the story gives officer 65, `MISN` records `guardian 2`. Like an arrival from the bag, this prevents a second appearance on the Guardian's prize ship even after dismissal or death. The Antaran fortress fights without officer 66 while the story reserves that officer or an empire employs them.
The current locks live in player marks and in `MISN` as `reserved 0 <word> <bits>`, words 0 to 2. A load takes only these marks. A retry applies the map's list afresh.

**Choosing leaders (#2524).** With a positive `bring.leaders.choose` and more eligible leaders than places, `app/campaign_leaders` shows the bag before any starting orders. Reserved leaders, other unavailable leaders and kinds with no free place do not count towards opening the page. It reads the new map's leader records, including the kind, and previews saved skills and experience with the same rules as the leaders screen.
The initial marks follow experience, breaking ties by record number. The total limit depends on difficulty. Each kind has four places under the usual rules. The player can take fewer, even none.
Only the marked leaders get orders. A retry asks again with the same bag. With zero places or when all fit, there is no question. Four places of each kind are a limit, too, also without `choose`.

A first-turn save records confirmation in the optional `pick` section. It names this attempt and the leaders who came, even if the list is empty. Loading checks it against `along` and ignores a mismatch. Older saves still have the actual arrivals in `MISN`. Loading never repeats the choice or the orders.

**Compatibility.** The version before #2524 and #2543 already understands `choose`. It selects by experience on a fresh attempt and skips the ancillary `pick` section on load, keeping the actual arrivals. It rejects campaigns using `reserved_leaders`, `give_leader` or `allow` or `forbid` with `kind: "leader"`. This also applies to the campaign embedded in a save (`CDEF`). That reader also rejects unknown lines such as `reserved` and `guardian 2` in the critical `MISN` section. The current reader accepts saves without these additions.

**The page** "What comes along" lists what the player receives at the start, including a minimum on the first map and technologies that leaders bring. Each new technology appears once. The page stands before the briefing, also when a save of the first turn is loaded. A technology that came along and that the map takes away again at once (`lacks`, section 27) is not named, nor is it in the
lines `along` of the save (`drop_lost()`, #2611); the bag keeps it for a later map.

**Fleet records.** `bag ship` and `bag design` in the run and `CAMP` carry the source, kind, drive, armour, crew level, experience, officer and the design order's text form. The source is the design slot (0 to 4) or −1 for a ship. In `MISN`, `along ship` names the position in the original bag or −1 for a reserve. `along fleet` and `along plans` hold the results in bag order, `along command` the reserve shortfall and command cost. The optional `pick` section names selected ship positions too. A load checks the numbers before using them. A new map checks the parts against its own rules. A program from before #2525 refuses these campaigns and saves. Earlier saves need no fleet records.

After the officer, optional `captured`, `refit` and `extra <bits>` qualify the design. A `bag twin` gives the
zero-based index of an earlier ship without an officer, crew level, XP and optionally a replacement name. It copies
the equipment, never the identity. In a run file, each `keep <first> <count>` copies an ordered, disjoint range
of the preceding entrance's ships before the new rows. Indices in twins refer to new rows. The reader bounds the
ranges, expansion and final fleet and checks officers again. A file with ships or designs has the minor version 2, so a
program from before says that a newer one wrote it. The run and each fleet section retain their 16 MiB limits.

**Limits that no real campaign reaches.** At most 500 ships come along (`kShipLimit`, the author's check says so) and
1000 wait (`kMostWaiting`). Of more, those without an officer, the support ships and the small ones go first, and the
next report tells how many (`bag given_up`). So a save always has room. A run file that still gets too large forgets its
oldest stations, no more than needed and never the one it stands at (`write_fitting_run_file()`); the running program
forgets the same ones, or they would come back as the newest. A file also holds at most 1000 stations: for the next one the oldest on another way goes, here too never the one it stands at. The places that `at_start` needs are kept free before
anything comes along (`arrival_room()`): the most that are taken at one time when its orders run in their order, with
those of the goals they reach, less what they take away again.

**Numbers of a ship.** Reading and writing have the same limit for each number (`sim::fleet_numbers()`). The experience
of a crew goes up to 32766: only the training step brings it back to `turn.crew_xp_cap`, which a mod may raise (#2850).

`MISN` keeps the original design of each pending refit in a `refit` line. Old saves and runs load without these
extensions. A refit already underway in such a save has only the design in the ship record. Its earlier equipment
cannot be recovered. The preceding reader rejects unfamiliar ship fields, twin, keep or refit lines.

On Hard the checks warn when ships are enabled without a minimum. An author can leave the minimum at zero. Race picks and relations still wait.

## 27. What research may do (#2502)

**Decided (S192, 2026-12-30):** the author decides whether research is endless or ends at a point, which technologies are locked, also by the course of the story, what is known or unknown at the start of a map, and whether the progress of the map before is
kept (section 26). For authors: [`../campaign-start-guide.md`](../campaign-start-guide.md) section 14. Sample: [`the-caravan`](campaign-format/the-caravan/campaign.json).

**One kind of lock.** No endless levels and a highest cost are nothing but many locks: `limit_research` locks what costs too much (an endless field by the price of its first level, so later levels stay open) and, without endless levels, the technologies of the eight endless fields, `lock_technology` a single one or frees it, `take_technology` makes an empire
forget one. All three are orders of the campaign (`sim/campaign_orders`), and events give them as `allow` and `forbid`. At the start `campaign/research` applies the locks, then what comes along, then `knows` and `lacks` of each empire, then `at_start`. Exclusions apply even to a technology learned as a side effect of another.

**Where a lock lives.** In the marks of the player table (`sim/campaign_marks.hpp`), behind those of the treaties: 16 for each empire, a bit for each technology that is locked, a bit for each of them that was on offer before, and one mark that says that
something was noted at all. So the locks go with the table through every part of a turn. An empire without that mark is asked nothing further: an ordinary game, and a map that says nothing, play byte for byte as before (a test holds both).

**What asks for it.**

| Place | What a lock does |
|---|---|
| `Research::may_get` | false: trade, demands, gifts, theft, spoils, finds and the gifts of leaders all ask here |
| the state "on offer" of a technology | taken away, so neither the window nor a computer player can choose it |
| `Research::reveal_app` | never draws a locked one for a race that cannot choose |
| the event that gives a weapon or a shield | leaves it out |
| a captured ship that is scrapped | teaches nothing locked; the draws of an ordinary game are the same |
| the first choice of a computer player | it finishes six fields before all others; one of them that locks hold shut is not waited for |
| the last choice of a computer player, an endless level | only those that are open; with none its people do other work (as when everything is known) |

`give_technology` and `knows` go past the locks on purpose: one empire can have what nobody else gets.

**The branches.** The original knows a branch as a chain: a field is finished, the next one opens. With locks `settle_branch()` works out the state of the whole branch each time something in it changes: finished fields stay finished; the first one with something on offer is
open; one in which only locks hold the rest is shut and is passed over. **A shut field does not count as finished,** or parts of ships would get cheaper by a lock. A technology that is freed late opens its field again, for itself alone; a later field that is open already stays open. What the empire once passed over there stays passed over, and the tree says so (`never_offered()` tells it from what its race never gets). When the story locks such a one and frees it again, it is on offer (#2518).

An empire that draws by lot keeps its current offer when the story frees one or more alternatives. They can come up in later draws.
If an older save offers several in an ordinary field, the running project stays, or the first offer in field order if there is no project. The points stay.

**In the tree** (`sim/tech_tree`, `app/encyclopedia`): the sign `*`, which is itself in the fonts of every language, and the word "locked" in the legend, only where something is locked. A player who hides future technology sees no name of it:
there the "..." of a branch has the sign when locks alone hold it (`held_by_locks`).

**In a save:** lines `research <empire> <word> <number>` in `MISN`, only when there are any. A program from before this refuses a campaign with the new words with a sentence.

**Not built:** locked buildings and classes of ships; the page in the campaign editor; a sentence of the game's own when something is freed.

## 28. A campaign as one file (#465)

Step 8 of [`campaign-next.md`](campaign-next.md), section 6. For authors see [`../campaign-start-guide.md`](../campaign-start-guide.md) section 15.

**The file.** `name.omcampaign` is a zip archive. `src/package` reads it, the same code as for mods: never unpacked to the disk, every limit looked at before memory is taken, every name compared with a short list. `campaign_format()` is that list:

| In it | |
|---|---|
| `campaign.json`, `text/<language>.json`, `script/main.lua` | what the game reads (`files_of()`), with the limits of a folder |
| `readme.txt`, `licence.txt` or `license.txt` | for people; the game does not read them |
| anything else | the whole file is refused, with a sentence that names it |

**Two numbers.** The SHA-256 of the file as it lies on the disk (`PackageFiles::file_sha256`) is what two players compare; any program can compute it. The number of the content (`Package::sha256`), over the texts, is the one saves and runs go by, as before: a save holds the
texts and no archive. A folder has only the second one, so the same campaign as a folder and as a file has the same content and is the same campaign for a run.

**The run** has a second line `file <sha256>` when it was started from a file. In a save it stands in a part of its own (`FILE`, [`remake-save.md`](remake-save.md)); a file `.omrun` with it has the minor version 1. So a program from before says that a newer one wrote them, not that they are damaged.
What was begun from a folder is written byte for byte as before.

**In the program** the list and `--campaign PATH` take a file where they take a folder (`read_files()`). A file that cannot be used stands in the list with the reason.
With `--campaign FILE.omcampaign` the question about a new script opens over the main menu. N leaves the player there.
Naming a folder still counts as consent because its author usually starts it that way.

**The tool:** `campaign pack` makes the file from a folder that can be played, reads it back like a stranger's and compares the content before it writes; the same folder always gives the same bytes. `campaign info` and `campaign check` take both ([`../tools/campaign.md`](../tools/campaign.md)).

**Tests:** `tests/campaign/packed_file_test.cpp` (the bad archives of the mods' tests, limits, the run), `tests/save/remake_save_campaign_test.cpp`, `tests/cli/campaign_tool_test.cpp`, `tests/app/campaign_file_test.cpp`; the fuzzer `fuzz_campaign_file`.

**Dropping a file (#2526).** Only the Remake takes drops. A file ending in `.zip` gets a hint to change the ending
without unpacking it, also in the list. For `.omcampaign` the window shows the checked campaign and asks before writing.
The copy is named `<id>-<version>-<first eight digits>.omcampaign`. A leading dash protects against DOS device names.
An occupied name gets a suffix such as `-2`. The sender's file stays where it is.

**The question waits** (`DroppedFiles`, #2776) while a network game is on at either end, while a turn's battles, a battle by hand, a ground battle, a run of turns or an import is
open, and while the top window asks something binding. It then begins with the sentence that the file had to wait. One file is taken at a time; of others dropped with it or meanwhile
the question says that they have to be dropped again. The import page of the first start has nothing it could ask with: a file dropped there waits for the main menu (`DroppedFiles::add_early`, #2829). An import from the settings begins the program anew; what waits goes along into that round (`run_rounds`).

**What the player is told.** After COPY and REPLACE one line says that it worked, also over the list of campaigns, where the new one can stand on another page (#2837). The folder is made with all those above it (#2830).
A file that cannot be read or played is explained in plain sentences; which file, line or byte is wrong stands in the log only, as an error, so that the small log has it, too (#2836). A campaign for a newer
version says that instead. The list and `campaign check` keep the exact words: an author needs them.

The full file number decides whether the player already has it. For another file with the same id the player sees both
versions and numbers and can REPLACE the one shown or KEEP BOTH. Equal versions with different numbers get a warning.
The check is repeated before writing. A failure to make the new copy leaves the old one in place. The old file first gets a name of its own (`<name>-old-1`)
and is looked at once more: a file that another program has put there meanwhile comes back. A name that is taken is never written over, and one OpenMOO2 at a time works in the folder
(`FolderLock`). **What stays open:** another program that does not know this lock can change the old file between the last look and its removal, a few milliseconds. The list has room for 200 campaigns; a full one takes no
new file but can replace one, and `.zip` files take no place. When the old file cannot go from a full list, the new one is taken back (#2777): with 201 one would be hidden. Runs and saves keep
their own files. See `tests/platform/window_test.cpp` and `tests/app/campaign_file_test.cpp`.

**Still open** are official campaigns, copying the full number, comparing numbers in a network game and opening a file in the editor.

## 29. The goals in view (#2927, step 7 of [`campaign-next.md`](campaign-next.md))

**Beside the map.** From 16:9 on (854 x 480) a strip of 214 dots at the left shows the title of the map, the counters the author shows, and the goals that are still open with how far they are. The map is laid out for
the rest, so no star and no button is covered. It is the strip of the panels of mods (#2846, `ui/mod_panels`), which a campaign does not have: `PanelsBeside` fills it from `goals_beside()` then. What differs there: it takes all the
height instead of twelve lines; its button GOALS does what the key O does; its words stay while a box is open, for else they would flicker at every click on a star, and while a turn asks its questions, where they are those from before it; where a window has no room for it there is no tab either,
so nothing of it is seen at 4:3. The small arrow or Shift + X folds it away. Not there: while a guide speaks (it says itself what is to be done), without a campaign, in Classic, with the setting `campaign_goals` off.

**The window of the goals** (key O) is the metal window of a mod's page with a head of its own and CLOSE in the middle: counters, goals under their headings with how they stand, what loses the map, then the briefing.
It scrolls, so twelve goals fit at 640 x 480. What is reached stands in green, what is missed or no longer possible in grey. However it closes, the question whether one plays on comes behind it as before. Without the pictures of that
window the plain boxes come (`goal_boxes`).

**At the start of a map** the briefing keeps its boxes. The last one, with the goals, stays away where the strip shows them (`Session::goals_in_view`, asked when the briefing opens): the last page of the briefing then says what loses the map, that the
goals stand beside it and how all of it is shown again. In a narrow window, with the strip folded away or switched off, and for a map without a page the box comes as before.

**After loading** a game that is not at the start of a map: one box with three lines (`recap_box`), before everything else that waits on the map.

**For the author:** `"show"` of a counter names the text with its name, `"bar": true` adds a bar. It is full at `"max"`, which must stand there and be above 0; a value below 0 goes to the left of a zero line. Flags are not shown.
In the editor the count of a condition or an effect has these three as fields ("the player sees the count", "a largest number", "with a bar"); they belong to the count and are the same wherever it is named.

**One source:** the lines of the strip, the window, the briefing and the recap all come from `goal_sections()`. What another empire has is told in none of them. All of it only reads: a game is the same byte for byte with the strip on and off.

**Tests:** `tests/app/campaign_goals_data_test.cpp` (both languages, five windows, the map beside the strip dot for dot), `tests/app/campaign_game_test.cpp`, `tests/ui/mod_panels_test.cpp`, `tests/ui/mod_page_screen_test.cpp`,
`tests/campaign/reader_test.cpp`, `tests/editor/rules_test.cpp`.

## 30. The page after a map and the card (#2929, step 12 of [`campaign-next.md`](campaign-next.md))

For authors: [`../campaign-start-guide.md`](../campaign-start-guide.md) section 16. Sample: [`the-caravan`](campaign-format/the-caravan/campaign.json). Judged as section 9 says.

**How the windows follow each other.** The boxes of the last turn, the question whether the player stays, **the page after the map**, the story between the maps, "What comes along" (section 26), the briefing, the goals (not where they stand beside the map, section 29).
The page after the map names only the sums of what a later map takes, in one sentence; who arrives and who waits says the page before that map. So nothing is told twice. After a defeat without a way on the page has the buttons
"Try again" and "Leave" in the place of the question box that stood behind it. What comes next takes the place of the page, as with the boxes; only the window of the stations lies over the card. The points of a defeat count, and stand on its page, when the story goes on with it. At the end: the epilogue, then **the card**.

| Part | Where |
|---|---|
| Numbers of a map, sums, rank, the way, the author's lines, the part `card` of a file | `campaign/card` |
| What a map has to tell, noted at its end | `numbers_of_map` in `app/campaign_game` |
| Playing time | `app/play_time`, asked by the main loop |
| The words of both pages | `result_page`, `last_result_page`, `card_page` in `app/campaign_boxes` |
| The two windows, one metal box each; the card stands alone before the stars, so it covers no painting | `ui/campaign_pages` |

**What is counted, and by whom.** Goals, colonies, people, technologies and leaders are read from the map as it ended. Battles and ships come from the record every game of the Remake keeps of the player's empire
([`empire-record.md`](empire-record.md)): nothing is counted twice, a turn does nothing new, and no random number is drawn. A record with a gap says nothing about them. **What nobody has noted is a dash, and so is every sum with it**, never a number
that is too small. Playing time stands still without a key or a click for five minutes, and a pause of the PC counts a minute at most; a run by a machine measures none. The author's test in the editor keeps nothing and shows all of it (`Campaign::tried_out`), but for a campaign that leaves no trace.

**Medals and points are there or not** for the whole campaign (`awards_of()`): medals when a map has any, points when a goal, an ending or a silver mark gives some. Without them there is no line, no column, no sum and no rank, also in the window of
the stations. Columns for attempts, battles and ships are there when one map has something to tell. A narrow window leaves out battles, then ships destroyed, ships lost and attempts.

**Ranks without the author's names** are measured by the points the goals of the maps on this way and its ending have together (`points_to_have()`), at 0, 25, 50, 75 and 100 per cent: who reaches all of them on normal has the
highest one, and speed or a higher level makes up for a goal that was missed.

**The way** has a stop for each map and the ending. A `?` below a stop: from the place before it the story could have gone to another map or ending that the player has not come to, in any run of this campaign ("Another way" begins a run of its own). What is told and chosen in between is passed through. Titles of places not
seen are never told, only how many maps and endings there are.

**In the files.** A part `card` in the save and in the file of the run (lower-case letters: a program from before keeps it and passes over it, and its minor version stays). `map <place> <station> <turns> <attempts> <points>`, then 13 numbers in the order of
`Figure` (-1 = not known) and three words with a bit for each leader, or `-`; `tried <station> <attempt> <maps behind> <turns> <seconds>` for the failed attempts at the map he stands at; only in a save `now <station> <attempt> <maps behind> <turn> <seconds>`, the
playing time, which counts only for a save of exactly this turn. Each line names its map, so what an older program has played on in between takes no wrong numbers. A line that is none of these, or fits no map, says nothing. Two visits of a station are the same whatever the card knows of them
(`same_visit`).

**Filled in by us:** the five names of the ranks and their borders, `on` of a line, the limits (5 ranks, 10 lines), the minute and the five minutes of the playing time, leaders but no ships under "With you on every map" (a ship has no number that stays the same over several maps).

**Ranks the editor writes** begin at the same shares of the best way that can be walked: of ways that part only one counts, and who loses a map has not reached what he had to.

**Keys:** Enter and Space press the lit button, Tab, Left and Right move the light where there are two, Escape leaves, Up, Down and the pages turn the lines.

**Not built:** the list of the best, the card as a picture, medals in the list of the campaigns.
