# Tutorial for new players (#306)

Status 2026-12-24, proposal for a tutorial game below. Remake only. Wanted by the owner on 2026-12-19 ([`comfort-features.md`](comfort-features.md)).

## Decisions

- **A guide beside the game, not a scenario.** The player plays an ordinary game; a box says what to try next and the
  place is marked in the game's own look. No map of its own, no scripted events, no forced input.
- **It only reads.** No rule, random draw, save data or replay changes; no command is ever given for the player.
- **Nothing of the campaign system (#287) is reused:** it is a design only, no code exists. Its conditions are
  evaluated by the simulation at turn ends; the tutorial's conditions are mostly about what the player looks at, so
  they stay a small table of their own.
- **Switch:** `tutorial` among the comforts (settings file and F10), off by default, forced off in Classic. Switching
  it on starts at the first step. Progress (`tutorial_step`, `tutorial_offered`) is kept in the settings file.
- **Offer:** once, a Yes / No box over the main menu at the first interactive start of the Remake. Headless and
  scripted runs, and runs that load a save or a battle directly, never show it (`--tutorial-offer` shows it in a headless run, for
  pictures). Any answer (Escape = No) is the last. Seen running 2026-12-23 in both languages at 640, 960 and 1280 columns.
- **From the main menu later:** F10 opens the settings there; the switch starts the tutorial. The menu picture gets
  no new button, so it is unchanged in both modes while the tutorial is off.
- **With the switch off** nothing is drawn and no event is taken.
- **Where the box shows:** only on the screens a step names, never over windows, battles or videos. A click on its
  body moves it elsewhere, for what it happens to hide.
- **What stays free** (`ui::tutorial_keep_free`): the marked place, and per screen the fleet box wherever it opened,
  the fields of the listed empires and the buttons of the race screen, the rows of the colonies list and its sort bar,
  the colony's upper part with LEADERS and RETURN, the menu of the main menu and the button bar of the map. No button
  of the tutorial lies on a button of the game (the value boxes right of the map may lie under the box's body). Beside
  a large fleet box at 640 columns the box is 300 wide instead of 320; on the race relations it stays within one column of
  plates and is 282 wide at 640 columns (#557), so that it never lies over the pipe between them.
- **No room:** the box is left out and only the mark is drawn (the race screen with all seven empires listed, a
  colonies list with more than six colonies). Fields without an empire may be covered: nothing else is free there.
- **Every step** has SKIP STEP; the box has END GUIDE.
- **No small battle.** A safe set-up would need a game or a state made up for it; a fight inside the player's own
  game would change that game. The step is left out.
- **No game names** in any text: the texts say "a star", "a project", "another empire".

## Marks (#527)

Wish of the owner (2026-12-23): no foreign frame; a place looks as if the game itself drew attention to it. A step names a place,
`ui::tutorial_mark_kind` its kind, `ui::draw_tutorial_mark` knows how that kind is marked, so a new step needs nothing of its own.

| Kind | Mark | Why it is the game's own |
|---|---|---|
| button | its own lit or pressed picture, slowly on and off; the plates of the map's bar go down as a whole, with their lamps | the picture the game shows under the pointer or while it is held |
| star | the pulsing corner brackets of the star box, and the name glows | the brackets mark a planet in the star box, the name glows under the pointer |
| planet | the same brackets | as in the star box; no step uses it yet |
| fleet | the same brackets, close; the icon plays its frames | the icon plays them under the pointer |
| figure (research) | picture and number get brighter | the map's red figures glow the same way |
| line (names of the colonies) | the words get brighter, not the lines of the table | the list writes the chosen colony brighter |
| colonists | the people get brighter, not the rows | the game lets the colonist under the pointer blink |

- **Pace:** 2.6 seconds from bright to bright, eight steps; a new place begins lit.
- **Calm pictures:** the mark stands still, fully lit.
- **Without colour:** with the signs for colour-blind players, and with calm pictures, the brackets stand round every kind of place.
- The brackets are cut from the player's own picture at run time and fitted to the place; they are corners, never a closed frame.

## Where the box stands (#528)

In a corner of the screen's inside, `kTutorialGap` (8) pixels from the frame's inner edge both ways, on every screen and at every
size: lower left, else upper left, lower right, upper right, then the middle of the two edges. A click on its body takes the next one.
`ui::tutorial_inside` knows the inside:

| Screen | Its edges |
|---|---|
| main menu | the pipes; below the struts of the corners, or the device in the middle where the box reaches it (in a picture of less than 1028 columns) |
| galaxy map, fleet box | the map window |
| colonies list | the table; with more than four colonies down to the sort bar |
| colony | the edges of the landscape, the panel above, the row of the garrison below |
| race relations | the plates of one of the two columns |

While a box stands over the main menu, the credits rest; afterwards they begin anew.

## Steps

| # | Step | Marked place | Done when |
|---|---|---|---|
| 1 | Start a game | NEW GAME on the main menu | the galaxy map of a game shows |
| 2 | Look at the map | the own home star | a star's box was opened |
| 3 | Choose research | the research figure | a project is chosen (after the research box, if one was chosen before) |
| 4 | Fill a build list | COLONIES, the item in production | a first item changed, or the build screen was left with an item chosen |
| 5 | Move colonists | COLONIES, the colonists | farmers, workers, scientists differ at the same total |
| 6 | Send a ship | an own fleet | one more own fleet has a course |
| 7 | Found a colony | a fleet with a colony ship | one more colony |
| 8 | End the turn | TURN | the stardate moved on |
| 9 | Talk to another empire (on the race relations the box says how, `TutorialScreen::english`) | RACES | an audience was opened; skipped by itself while no empire is known |
| 10 | The end | none | CLOSE |

"Changed" is measured against the state when the step began. A loaded older game or another seat starts the
measurement anew.

## The tutorial game (proposal, 2026-12-24, not built)

Wish of the owner (#532, #529, #531, #533): a game of its own that is the same every time; every step is one action with its reason; a guided
battle and a choice at the end. When it is built it replaces the table "Steps" above and the first two decisions (a guide beside any
game; it only reads). Marked **M** = measured with the program (release build, no window, 2026-12-23/24), **G** = guess or calculated.

### The start

| Setting | Value | Why |
|---|---|---|
| Difficulty | the easiest | mistakes cost little |
| Galaxy | small (20 stars), average age | everything is near; the end of the game is in sight |
| Empires | 3 | one to fight, one to meet later; the council needs three |
| Technology | the middle start | ships and a colony ship are there at once |
| Battles by hand | on | without it there is no battle screen |
| Random events, invaders | off | nothing disturbs a step |
| Rules, galaxy window | *Recommended*, normal | the player only confirms |
| Race | number 5 of the data (sixth button) | no weakness to explain, its government is good at research |
| Start number | **1505** | below |

**Why 1505.** The numbers 1 to 1699 were made and searched by rule **M**: a good free planet two turns away; behind it a star out of reach until that
colony stands; no guardian near. Nine fitted, six of them were played for some turns. Three meet two empires at once (220, 818, 1436). 942 and 1557 would do
too, but in 942 the target is a poor cold planet, and in 1557 the enemy's home is 2.5 parsecs from it. In 1505:

- **M** Home to the colony star 3.9 parsecs = 2 turns. Its best planet: medium, rich minerals, room for 9 people, feeds its first people itself.
- **M** From home to the target star it is 6.04 parsecs: the order is refused. From the colony it is 3.1: allowed. So the player sees why colonies matter for war.
- **M** The target is worth it: a medium planet with rich minerals and a good climate.
- **M** Exactly one empire is met, on the turn after the founding, in all six random states tried; its greeting opens by itself. After both endings it is
  out of contact again (its home is 6.4 parsecs away). The guardian of the special star is 7.9 parsecs from home.
- **M** Same stars, planets, colonies and random state with 1.31 in English, German, French, Spanish and Italian, 1.40b23 and 1.50; only names differ. The German
  game was played to turn 7 with the same orders: equal but for names. Not checked: 1.1, 1.2, 1.30.
- Weak point: few stars lie near home, so after the tutorial the player must research range before growing further.

### What our code prepares

Nothing is stored in a file; our code changes the finished new game with the game's own means. The first box says that it is a practice game.

| When | What | Why |
|---|---|---|
| Start | the neighbour's colony ship founds its colony at the target star at once (one colonist, no base, no troops) | else the near target does not exist **M** |
| Start | the player's two first ships become two warships of the same small hull: strong shield and armour, three beams, four bomb racks | the shield takes more off each hit than the enemy's beam can do; without bombs the bombing had one hit and the colony stood **M** |
| Start | two transports with troops and one scout more | invasion; step 6. All ships together need 6 of 6 command points: no extra cost **M** |
| Last turn of the flight | one weak enemy ship **without drive** arrives at the target together with the player | see below |

**Why the last line cannot happen at the start (M, tried in 942):** computer players send their ships about. A guard placed at the start had left when the
player came, one without drive too; then there is **no battle at all**, only the question what to do with the colony. A guard with a drive fled in
the second round. Without a drive and arriving in the same turn it stays and fights. In 1505 one or two enemy scouts came by as well; they flee.

### Always allowed

SKIP STEP, END GUIDE, moving the box, quit game, Alt+F4 and closing the window, F10, save, help (F1, right click), and Escape / RETURN to
the screen before. Everything else but the listed places does nothing; the box lights up once. "Way" = the buttons that lead to the marked place and back.

### The steps

The ten steps of today stay as the base. One change of order: the first two turns (8a) come before the colony (7), because the scout must look first. 10 is
now the war, the end moves to 15. "T" = turns ended so far.

| # | T | Screen, marked | The box says | Why | Reacts | Done when |
|---|---|---|---|---|---|---|
| 1a | - | main menu, NEW GAME | a practice game, about 20 minutes, always the same | - | NEW GAME | options open |
| 1b | - | options, ACCEPT (two pages) | what the five pictures and three switches mean; they are set | small and easy: you see the whole game soon | ACCEPT | rules open |
| 1c | - | rules, ACCEPT | the faults of the original are repaired here; leave it | - | ACCEPT | races open |
| 1d | - | races, the sixth button | take this race | good at research, no weakness | this button | name opens |
| 1e | - | ruler name, ACCEPT | your name, or leave it | - | typing, ACCEPT | banner opens |
| 1f | - | banner, all colours | choose one; your ships and stars wear it | - | the colours | map opens |
| 1g | - | home star name, ACCEPT | name your star, or leave it | - | typing, ACCEPT | prompt closed |
| 2 | 0 | map, home star | click it: your planets; then close | all begins here | the star, CLOSE | star box closed |
| 3 | 0 | map, research; then one line | choose the laboratory | it adds research every turn, for the whole game | the figure, this line | it is the goal |
| 4 | 0 | COLONIES, colony, CHANGE, one line, OK | build freighters | they carry food between colonies; after the invasion one food is missing **M** | the way, this line, OK | first in the list |
| 5 | 0 | colony, last worker; then the row of scientists | move **one** worker to research: 9 becomes 14, industry 6 becomes 3 **M** | nothing big can be built yet; knowledge comes first. Farmers stay: food is exactly enough | this colonist, this row, the way | one scientist more |
| 6 | 0 | map, fleet; scout; the star next door | send the scout, two turns | look before you send people | fleet, scout, this star | it has a course |
| 8a | 0-2 | map, TURN, twice | end the turn; what now happens | everybody moves at the same time | TURN, boxes that open | T = 2 |
| 7a | 2 | PLANETS, SEND COLONY SHIP, the first line | the scout found these; send the colony ship to the best one, two turns | it can grow food, has rich minerals and the most room of those | the way, this button, this line, a question if one comes | it has a course |
| 8b | 2-4 | map, TURN, twice | - | - | TURN, boxes that open | T = 4 |
| 7b | 4 | question of the game, YES; landing; star name | found the colony | more people, more industry, longer reach | YES, the click, ACCEPT | second colony |
| 8c | 4 | map, TURN | end the turn | the longer reach: somebody will notice you | TURN | T = 5 |
| 9a | 5 | greeting of the other empire | you have met somebody; click on | contact comes from colonies near each other | the click | map |
| 9b | 5 | RACES, AUDIENCE, portrait; then leave | look at mood and choices, ask for nothing | each proposal costs goodwill | the way, AUDIENCE, portrait, leaving | audience closed |
| 10a | 5 | RACES, declare war, portrait, YES | declare war | without a treaty the rules do not demand it; with one the game asks first and your name suffers. Declared, all is clear | this button, portrait, YES | war stands for the turn's end |
| 10b | 5 | map, fleet; two warships and two transports; the target star | send all four, three turns | war is good for planets you cannot settle yourself; transports need escort; now the star is in reach, before the colony it was not | fleet, these four, this star | they have a course |
| 11 | 5-8 | map, TURN, three times | what happens meanwhile: research, building, flight | - | TURN, boxes that open | the question whom to attack |
| 12 | 8 | that window, the planet | attack the planet, not only the ships | only then the colony is decided afterwards | the planet | battle opens |
| 13a | 8 | battle: ring, name, lists at the bottom (two pages) | whose turn it is; weapons, shield, hull | - | the box's button | page read |
| 13b | 8 | battle, cells near the enemy | fly closer | near shots hit more often and harder | marked cells, map scrolling | ship moved |
| 13c | 8 | DONE | now the second ship | one ship after the other | DONE | second ship's turn |
| 13d | 8 | the four sides round the ship | each side has its own shield; turn a weak one away | - | the box's button | page read |
| 13e | 8 | the enemy ship | fire, as often as it needs | all weapons that reach fire at once | enemy ship, cells, DONE, WAIT, AUTO | the enemy is destroyed |
| 14 | 8 | the window over the planet, both buttons (two pages) | invade: 8 of yours against 1 colonist **M**, you get the planet. Bomb: quick, but nothing is left | the only step with two ways | INVADE, BOMBARD | one is chosen |
| 14a | 8 | ground battle, a click | what the numbers mean | - | the click | the planet is yours |
| 14b | 8 | the strikes, a click | what fell; the place is free for a colony ship | - | the click | the colony is gone |
| 15 | 8 | map | what you learned; next: the freighters are half built next turn, buy the rest; use the new planet; then a laboratory and factories | - | CLOSE | the game is free |

**Length:** 15 chapters, 32 lines, 31 for one way (14a or 14b), 8 turns **M**, 15 to 20 minutes **G**.
The battle: 3 rounds when the computer plays it **M**, 4 to 6 by hand **G**. The planets on the attack window move from turn to turn **M**, so every mark finds its
place by what it is, never by fixed pixels.

### When something comes in between

| What | Answer |
|---|---|
| a report, a leader's offer, news after a turn | the box moves aside, all of that window's buttons react, then the step goes on (a leader's offer was seen once after a bombing **M**) |
| the question "something is idle" at TURN | not in the tutorial game |
| NO at the colony question, or the planet choice closed | the step stands; the fleet button for colonising is marked |
| the third empire is met, or somebody demands something | one sentence; the player answers freely; the step goes on |
| TURN more often than planned, an attack | cannot happen while the list holds; else the step finds its star, ship or planet by its role and goes on |
| the player loads another game | the guide rests; it goes on with the tutorial's own save |
| the marked thing is gone | the step is skipped with one sentence; never a dead end |

### The battle can always be won

- **M** 50 battles of this very game on the screen, each with about 100 random clicks, turns, WAIT, DONE and weapon switches, then AUTO: **all 50 won**, no
  damage to the player's ships. In 3 of them AUTO had to be pressed again: a click while a ship was flying is lost, and in the look mode too (seen in
  942). So the guide must wait for the ship and end the look mode before it calls AUTO.
- **M** 20 battles with random input only, without AUTO: 4 won, 16 not finished when the test stopped, none lost.
- **M** The strong shield is the reason: the guard's beams do at most 4, the shield takes 5 off every hit.
- **M** Who only presses DONE **loses**: after 52 rounds the battle goes to the defender and the fleet flies home. So after 5
  rounds without a shot the box explains again, after 10 AUTO is the marked button, after 20 AUTO starts by itself.
- Not allowed in the battle: RETREAT, boarding, self-destruction, and the planet as a target (bombs would decide the colony too early).
- **M** The computed battle (no screen) lost one or both ships each time it was seen; the tutorial never uses it.
- If the fleet is lost or back home all the same: our code gives the ships again at the colony, and 10b begins anew with one friendly sentence.
- Only the *Recommended* rules were tried. All other rule sets, and battles won by hand as the steps say: part B.

### Leaving, going on, starting again

- **END GUIDE** at any time: the game goes on as an ordinary one with all that is there. A guard that has not come yet does not come.
- **After step 15** the same. The neighbour is still at war, but after both endings out of contact **M**; the box says so.
- **Again:** F10, "Tutorial" (S39); with a running game it asks first and offers to save.
- **Saving:** the step belongs to the saved game, not to the settings, so every save goes on where it was.
- **Progress of the old ten steps** (`tutorial_step` 0 to 9): 0 (no game yet) becomes 1a. 1 to 9 belong to a game that is not the prepared one:
  one friendly sentence, the guide ends, the game stays, and the new tutorial is offered. A version mark in the settings keeps the two apart.

### Is the advice good play?

24 games on 1505 to turn 50, four random states for each way, the colony on turn 3 in all of them, without war. All **M**, means of four:

| Way | Turn 30: people / industry / research / BC | Turn 50 | New buildings |
|---|---|---|---|
| Nothing changed, trade goods | 12 / 6.2 / 12.8 / 464 | 14 / 6.2 / 12.8 / 837 | 0 |
| Usual beginner: jobs unchanged, housing, factories first, buys | 12 / 6.2 / 12.8 / 389 | 14 / 12.5 / 17.2 / 592 | 1.8 |
| **Tutorial:** one worker to research, freighters, laboratory first, buys | 12 / 3 / 29 / 270 | 14 / 7.2 / **36.5** / 412 | **3** |
| The same, but factories first | 12 / 5 / 23 / 276 | 14 / 10.8 / 30.5 / 432 | 3 |
| Both workers to research at once, no freighters | 12 / 9 / 23 / 272 | 14 / 5 / 41 / 437 | 3 |

- Twice the research of the usual way, more buildings, same number of people; less money and less industry. That this is "better" is a judgement: early
  knowledge brings the buildings, money lying about does nothing.
- One of the four tutorial games stood at 23 research at turn 50, because its workers were just building. The gap to the last line is what the freighters cost.
- **M** (tried in 942) With freighters the conquered colony got its food, without them none, after 5 and 10 turns.
- The ways go on after the tutorial: workers return when a building can be built, and it is bought when half is done. The box of step 15 says so.
- Rough: a scripted player, one start, no war in it, and the colony two turns earlier than in the list. Part B repeats it with the real steps.

### Questions for the owner

1. **May our code also step in once later, on the last turn of the flight?** Recommended: yes. At the start alone it does not work, there would be no battle.
2. **SKIP STEP: does the guide then do the step itself?** Recommended: yes. Without the colony there is no contact and no battle.
3. **Hall of fame: no entry from this game?** Recommended: none, also when it is played on to its end, because the start is a gift.
4. **At the end a button "see the other way too"** (back to the choice between invasion and bombing)? Recommended: yes, once; it costs a minute and shows both.

## Code

| Part | Where |
|---|---|
| step table, conditions, progress (no SDL, no game data) | `core/tutorial.*` |
| box, hit test, places of the fixed parts | `ui/tutorial_layer.*` |
| marks by the kind of place | `ui/tutorial_marks.*` |
| facts from the session, offer, settings | `app/tutorial_guide.*`, called from the main loop |

The box is the metal dialog of the game menu ([`native-look.md`](native-look.md)), cut smaller from the same picture.

## Tests

`tests/core/tutorial_test.cpp` (steps, conditions, skipping), `tests/ui/tutorial_layer_test.cpp` (every step,
screen and width: what stays free, the distance to the frame; clicks; nothing drawn while off; with game data the button words in both languages), `tests/ui/tutorial_marks_test.cpp` (every kind, calm pictures, signs), `tests/app/tutorial_guide_test.cpp` (offer, switch off).
Only a run of the program with game data can show the look and the places of the marks.
