# Tutorial for new players (#306, #532)

Status 2026-12-25: the tutorial as a small campaign is complete. The owner has accepted the list of its 32 steps (S110) and its look (S121). A tester (#1054) and a reader
(#1056) went through it, and what they found is repaired. Remake only.

## What it is (decided by the owner, 2026-12-24)

- **A small campaign, no special code beside the game** (S81): the folder `data/campaigns/tutorial`, started from CAMPAIGN (S85) as every other one. All it
  needs is a part of the format that every campaign can use: the guide ([`campaign.md`](campaign.md) section 20), held ships, ships that come in a turn,
  the effect `remove_ships`, the screens of a new game.
- **A practice game that is the same every time:** same seed, same map, same ships; every step asks for one action and says why. Only the marked place
  reacts (#529); always allowed are the game menu, the settings, help, and closing the window.
- **No trace** (S77, S78): no saving (SAVE is dimmed; a click or right click on it says why), no automatic save, no save when the window closes, no score, no hall
  of fame, no replay. END GUIDE and QUIT ask once and lead to the main menu; LOAD GAME and NEW GAME ask once and end it. Leaving early means starting again from step 1.
- **The end** is a box that says what was learned and what to do next (a NEW GAME), then the main menu. No button to see the other ending (S76).
- **SKIP STEP does the step for the player** (S80), visibly: the guide clicks the marked places itself.
- **The battle always happens** (S81): the two guards at the target are held there, cannot flee, and both are gone after one round.

## The map

| Setting | Value | Why |
|---|---|---|
| Difficulty | the easiest | mistakes cost little |
| Galaxy | small (20 stars), average age, seed **1505** | everything is near; the end of the game is in sight |
| Empires | 3; the player's neighbour and a third one that is not met | one to meet and to fight |
| Technology | the middle start | ships and a colony ship are there |
| Battles by hand on, random events and invaders off | | nothing disturbs a step |
| Rules | *Recommended* | the player only confirms |
| Race | number 5 of the data | no weakness to explain, its government is good at research |

**Why 1505** (searched among the numbers 1 to 1699): a good free planet two turns away (3.9 parsecs: medium, rich minerals, feeds its first
people itself); behind it, 3.1 parsecs farther, a star that cannot be reached from home (6.04 parsecs) but from that colony, with a good planet; no guardian
near; exactly one empire is met, on the turn after the founding.

What the campaign file prepares:

| When | What | Why |
|---|---|---|
| Start | the ships a new game gives to the player and the neighbour are taken away | the player gets the ships the steps speak of, one after the other; no foreign scout comes by |
| Start | the player has one scout | step 11 needs no choosing |
| Start | the neighbour has a colony at the target (one colonist) and two weak ships with the slowest drive, held there (without any drive a battle puts both on the same place) | the near target; the battle |
| Start | the planet for the colony gets a climate like the Earth's; the small one beside it, which had more food and minerals, only the usual minerals; the barren one behind it is medium and no longer huge (#1809, `change_planet`) | the marked planet is clearly the best of the list: 2 food, 5 industry a worker, room for 12 |
| Turn 2 | the player's colony ship | it is there when the scout has found a planet, and not before, so the game does not ask every turn whether to settle at home |
| Turn 5 | two warships (small hull, the fastest drive, eight beams, ten bombs, strong shield) and two transports | after the colony ship is used up: 5 of 6 command points, no extra cost |
| War | locked for 30 turns once it is declared | no offer of peace between two steps |

## The steps

32 steps, 35 pages, 8 turns. "T" = turns ended so far. A step may need several clicks; every click has its own mark and sentence.

| # | T | Step (id) | What the player does | Why |
|---|---|---|---|---|
| 1 | - | options | reads two pages, ACCEPT | set for a first game: easy, small, three empires |
| 2 | - | rules | ACCEPT | they repair faults of the original |
| 3 | - | race | the marked race | good at research, no weakness |
| 4 | - | ruler | a name or ACCEPT | - |
| 5 | - | banner | any colour | ships and stars wear it |
| 6 | 0 | star_name | a name or ACCEPT | - |
| 7 | 0 | look | sees where the home star is (below); home star, CLOSE | everything begins here |
| 8 | 0 | research | the research figure, the marked project | a laboratory, once built, gives more research for the whole game |
| 9 | 0 | build | COLONIES, the colony, CHANGE, freighters, OK | they carry food; the conquered planet will need some |
| 10 | 0 | people | one worker to the scientists | research 9 becomes 14, building takes longer in return |
| 11 | 0 | scout | the ship, the star next door | look before you send people |
| 12 | 0-2 | turns_1 | TURN, twice | everybody moves at the same time |
| 13 | 2 | settle | closes the report, PLANETS, the best planet | food, rich minerals and room for 12 people; no planet of the list beats it in food, minerals or size (#1809) |
| 14 | 2-4 | turns_2 | TURN, twice | - |
| 15 | 4 | found | YES | more people, more industry, longer reach |
| 16 | 4 | landed | watches the landing, looks at the colony, RETURN | it asks what to build; in an own game it gets an order here |
| 17 | 4 | turn_3 | TURN | the longer reach: others notice you |
| 18 | 5 | greeting | listens | contact comes from colonies near each other |
| 19 | 5 | audience | RACES, AUDIENCE, the portrait, good bye | each request costs goodwill: only look |
| 20 | 5 | war | DECLARE WAR, the portrait, YES | one way to a planet you cannot settle |
| 21 | 5 | fleet | the four new ships, the target star | transports need escort; before the colony it was out of reach |
| 22 | 5-7 | turns_4 | TURN, three times | - |
| 23 | 7 | target | the planet | its two guards fight with it; the game refuses the fleet of an owner who has a colony there |
| 24 | 7 | battle | reads two pages | whose turn it is; the ship, its weapons, how much it can still take |
| 25 | 7 | near | the dot on the radar, the marked cell | near shots hit more often and harder |
| 26 | 7 | fire | the enemy | all weapons that reach fire at once |
| 27 | 7 | done | DONE | one ship after the other |
| 28 | 7 | near_2 | the marked cell | the same with the second ship |
| 29 | 7 | fire_2 | the other enemy | - |
| 30 | 7 | over | DONE | the battle ends with the round |
| 31 | 7 | choice | INVADE or BOMBARD | the planet is yours, or nothing is left |
| 32 | 7-8 | result | watches | - |

Changed against the list the owner saw before: the scout is the only ship at first, the colony ship and the warships come when they are needed; the two guards stand
there from the start; step 24 no longer speaks of shields, nothing in this battle needs them; the battle is one round.

**Where the home star is** (#1010): when the star map appears, it comes closer until the home star stands large in the middle; the star pulses gently three times and the map goes
back to where it was. The box and its mark come after that. A click or a key ends it at once. It is `"look_at"` of the step, a part of the format
([`campaign.md`](campaign.md) section 20). In a first version the star stayed at its place while the map grew around it; the closer view was then mostly empty
space with the nebula and a neighbour's star in it, because the home star stands at the edge of the galaxy.

Step 21 begins with the same look at the target of the fleet (S121). In a pulse the star shrinks to 80 % of its size and grows again; before #2614 it shrank to a tenth, which was too strong.

**The texts:** a box says what to do and why, in one to three short sentences, one word for one thing (scout, warship, transport, guard). Where a window of the game leaves
only a strip free, the text must fit on one line (steps 13, 23, 31, 32); a test plays the tutorial in both languages and fails when a box would cover what it
speaks of. In the ground combat the box stands between the numbers at the top and the ground the troops fight on (#1811). Should there be no free place all the same (another campaign, another language), the box stands over the window and leaves only the marked place free.

While TURN is marked (steps 12, 14, 17, 22) the box also leaves the player's flying ships free, their way and the star they fly to, as long as there is another place for it:
the flight is the one thing that happens then.

**When something comes in between:** a window the step says nothing about reacts as always and has no box, then the step goes on. A screen that is not on
the way marks its own way back, and the box names the button by its word (#1808). NO at the colony question, or the closed choice of the target: TURN is marked, and the game asks again next turn. Every shot missed:
DONE is marked and the next ship goes on.

## Measured

With the program of this branch without a window (2026-12-24), on the repaired campaign code (#620), played by its own guide, which clicks what is marked:

- **Every step comes about every time.** With the data of 1.31 (English, German, French, Spanish, Italian), 1.40b23 and 1.50, and with each of the eight banners: 32 steps,
  contact on turn 5, both guards destroyed in the first round by a ship each, the end on turn 8. Invading and bombarding both lead to the closing box.
- **Every setting:** each setting that is a switch or a short list was turned the other way, one at a time (101 runs). Three stopped the guide and are repaired:
  a click on a star opens the colony, fleets do not come selected, larger boxes. While the guide marks something in a box, that box keeps its normal size.
- Pictures of all steps were looked at in English and German at 640 x 480; in German at 1280 x 720 the greater part of them.
- Twice the same way gives the same game byte for byte, and the save folder stays empty (`tests/app/campaign_guide_data_test.cpp`).
- **Random clicks and keys** all through the tutorial, 32 times (about 400 inputs each), while the guide does the steps: 20 came to the end in the same 8 turns, 11 left by their own input
  (END GUIDE, CANCEL, QUIT or NEW GAME), one stood at the question of END GUIDE when the run was over; none got stuck, none wrote a file.
- The look at the home star: the same picture before and after it at 4:3, 16:9 and 32:9, with and without the seamless zoom; it can be ended at any moment
  (`tests/ui/map_visit_test.cpp`).
- About 1100 words. **Estimated:** 15 minutes for a person. The guide alone needs about a minute of screen time for all flights, landings and shots.
- **Not measured:** a person playing it by hand; versions before 1.31; several settings changed at once; other rule presets; a fleet that is lost after all (the guards have
  one weak beam against a strong shield; it was never seen). Easy, Normal and Hard in the list of campaigns make no difference here.

## Marks (#527)

Wish of the owner (2026-12-23): no foreign frame; a place looks as if the game itself drew attention to it. A step names a place,
`ui::TutorialMarkKind` its kind, `ui::draw_tutorial_mark` knows how that kind is marked, so a new step needs nothing of its own.

| Kind | Mark | Why it is the game's own |
|---|---|---|
| button | the coloured letters of its own lit or pressed picture, slowly on and off, exactly on the letters of the button (#1810); the plates of the map's bar go down as a whole, with their lamps | the colour the game gives the word while the button is held |
| star | the pulsing corner brackets of the star box with the star exactly in their middle (#1805), and the name glows | the brackets mark a planet in the star box, the name glows under the pointer |
| planet | the same brackets | as in the star box; also for a line of the list of the planets, a portrait, a ship in the fleet box, a colonist and a row of work; on a planet they lie on the brackets the game draws under the pointer (#1807), round words they stand as far from the letters on every side (#1806) |
| fleet | the same brackets, close; the icon plays its frames | the icon plays them under the pointer |
| figure (research) | picture and number get brighter | the map's red figures glow the same way |
| line (names of the colonies) | the words get brighter, not the lines of the table; the corners stand round the whole name field of the row, in every look (#2613) | the list writes the chosen colony brighter |
| colonists | the people get brighter, not the rows | the game lets the colonist under the pointer blink |

- **Pace:** 2.6 seconds from bright to bright, eight steps; a new place begins lit.
- **Calm pictures:** the mark stands still, fully lit. A star also has a steady ring of light round its brackets, as the map does not move to it then (#2463); stars, names and the boxes over the map lie before the ring, it never touches the frame of the map, and the box with the words leaves it free where there is another place.
- **A button without a lit picture** (the grey ACCEPT of the rules and of the names) has the brackets always: it only gets a little brighter.
- **The letters of a held button** stand one or two pixels beside those of the resting one. `draw_tutorial_mark` looks in both pictures for the place where the word fits, so no button needs a number of its own.
- **Several buttons of one choice** (INVADE and BOMBARD, step 31 and its reminder) have one frame round all of them, in every look, and each word glows (#2617). `ui::common_frame` makes it where their own
  frames would overlap; the side towards another button (CANCEL) lies on the edge between them. Buttons apart, or with another one between them, are marked one by one.
- **Without colour:** with the signs for colour-blind players, and with calm pictures, the brackets stand round every kind of place.
- The brackets are cut from the player's own picture at run time and fitted to the place; they are corners, never a closed frame.

### Light instead of the corners (#2501, S198)

A wish of the owner, a switch of its own: `tutorial_light` (Settings, Gameplay, Helpers), off at first, Remake only. It holds for the tutorial and for the guides of all campaigns; the campaign
editor keeps its corners. With the switch off no picture changes.

- **A star of the map** has the ring of the calm pictures (#2463), here with every setting. **Everything else** has a frame of the same light, colour, width and softness, with round corners,
  4 pixels outside of the place. Round the name of a colony it follows the lines of the whole name field (#2613). Round a line of the other lists (the project, an item to build) it stands close to the words, wherever the field ends that can be clicked: 3 pixels above and below the
  letters, 7 beside them (`TutorialMark::words`; every screen measures its own letters). Several places in one mark (the banners) have one frame round all, as the corners do.
- **Every marked place has it,** also the buttons, figures and lines that have no corners today; their letters and pictures glow as before.
- **It comes and goes with the mark,** and at its darkest a little stays, as with the corners. With calm pictures it stands still.
- **Readable:** what is clearly brighter than a dark ground round it (letters, small pictures) stays, with a dark gap of a pixel. A straight stroke of 14 pixels or more is a line of the metal, no letter:
  the light covers it, so the frame has no holes. The same holds for the ring; there also what is as bright as a star stays. A dot with none straight beside it is no letter: the green area of an empire is
  a pattern of such dots, and before that it took the whole ring away, a nebula a third of it (measured 2026-12-30). The ring of the calm pictures follows the same rule (#2516).
- **A star under the box of a fleet** has a frame over that box, for of a ring behind it nothing would be seen.
- **Its own window only:** in a box over the map or in the field of a battle the light ends at the edge of that window (`TutorialMark::light_in`). Where the place lies at the edge, that side of the frame moves inwards.
- **The words fit to it:** the sentence of step 1 that names the white corners has a second one for the light, and so may every text of a guide ([`campaign.md`](campaign.md) section 20).
- The words of the guide leave the light free as long as there is another place for them (`TutorialLayer::free_layout`); else they stand over a part of it, never over the marked place. After a click on the box, too: then the player wants it elsewhere.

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

**At a size of the picture chosen by the player** (#454, [`tall-screens.md`](tall-screens.md) "Step 10") the box keeps the size of the other boxes over the map, and its marks have the dots of what they mark:
those of the map and the battle the small ones, those in a box the box's own. A screen gives its places in its own coordinates; the guide turns them into places of the picture for the
clicks and for what stays free, and into the box's dots for a mark in a box (`Screen::in_picture`, `Screen::in_boxes`, `TutorialMark::on_boxes`). The size may change while the guide is open.

## Is the advice good play?

Measured before the colony's planet became a better one (#1809), and not repeated since: all ways use the same planet. 24 games on 1505 to turn 50, four random states for each way, the colony on turn 3 in all of them, without war. Measured, means of four:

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
- Tried in another galaxy: With freighters the conquered colony got its food, without them none, after 5 and 10 turns.
- Rough: a scripted player, one start, no war in it, and the colony two turns earlier than in the steps.

## Code

| Part | Where |
|---|---|
| the tutorial itself: map, ships, steps, texts in both languages | `data/campaigns/tutorial` |
| the guide: model and reader | `campaign/guide.hpp`, `campaign/reader.cpp` |
| where the parts of every screen are | `ui/guide_places.*`, `Screen::guide_place` |
| which step it is, what reacts, SKIP STEP | `app/campaign_guide.*` |
| the box and its places, the marks | `ui/tutorial_layer.*`, `ui/tutorial_marks.*` |

The box is the metal dialog of the game menu ([`native-look.md`](native-look.md)), cut from the same picture; a guide's box is only as high as its text and gets low and
wide where a window of the game leaves no room else (between the edge of the picture and the box that asks whom to attack, at 640 columns).

## The question of the first start (#306, #1068)

At the first start by a person a box over the main menu asks once whether he wants the tutorial (`app/tutorial_offer.*`, Remake only).
A left press on the box that counts sounds like a field. Presses beside it, and those that are ignored, are silent, even on a menu button.
YES opens it as CAMPAIGN would, NO closes the
box; the answer is `tutorial_offered` in the settings file. The box names CAMPAIGN, where the tutorial stays, and the right click and F1 for who says no (#1524). It is as high as its text (#2606). In the first 1.5 seconds no key and no click answers it, for whoever skips the start presses once more than needed (#2609). No question where the folder of the tutorial is missing, and none in runs by
a machine; `--tutorial-offer` shows it in a headless run. The first tour of ten steps beside any game (2026-12-22) is gone, with its switch `tutorial` and its place `tutorial_step`: a
file that has these lines is read without a warning, and they do nothing.

## Tests

`tests/campaign/reader_test.cpp` (the guide in the format, the tutorial's files without a warning), `tests/app/campaign_guide_data_test.cpp` (with the player's data: played by its
guide to both endings, twice the same, no file written; what reacts), `tests/app/campaign_guide_faults_data_test.cpp` (every fault once found in the guide; the pointer in the battle), `tests/app/tutorial_places_data_test.cpp` (measured in the pictures at three sizes: frames, glows, the ground combat, what the words say), `tests/save/campaign_ships_test.cpp` (`remove_ships`), `tests/ui/tutorial_layer_test.cpp` and
`tests/ui/tutorial_marks_test.cpp` (the box and the marks), `tests/app/tutorial_offer_test.cpp` (the question). To look at it: a headless run with
`--campaign data/campaigns/tutorial --guide-play 150` (`--guide-choice 1` = bombard) tells in its log at which tick every box stands.

**With every new repair of the recommended preset the tutorial has to be played again.** It takes that preset, so such a repair can change the course of its game: another empire decides
differently, a battle ends another way. The fingerprint of the map does not see that, and the CI cannot play it, because it has no game data. The runs `tutorial` and `tutorial-de` of the
local suite (`original/tools/reference_suite.json`) do it and belong to the local checks of every such batch; before a release the finished program plays it at five widths in both languages.
