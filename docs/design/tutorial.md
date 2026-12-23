# Tutorial for new players (#306)

Status 2026-12-24. Remake only. Wanted by the owner on 2026-12-19 ([`comfort-features.md`](comfort-features.md)).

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
  a large fleet box at 640 columns the box is 300 wide instead of 320.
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
| race relations | the plates |

While a box stands over the main menu, the credits rest; afterwards they begin anew.

## Steps

| # | Step | Framed place | Done when |
|---|---|---|---|
| 1 | Start a game | NEW GAME on the main menu | the galaxy map of a game shows |
| 2 | Look at the map | the own home star | a star's box was opened |
| 3 | Choose research | the research figure | a project is chosen (after the research box, if one was chosen before) |
| 4 | Fill a build list | COLONIES, the item in production | a first item changed, or the build screen was left with an item chosen |
| 5 | Move colonists | COLONIES, the colonists | farmers, workers, scientists differ at the same total |
| 6 | Send a ship | an own fleet | one more own fleet has a course |
| 7 | Found a colony | a fleet with a colony ship | one more colony |
| 8 | End the turn | TURN | the stardate moved on |
| 9 | Talk to another empire | RACES | an audience was opened; skipped by itself while no empire is known |
| 10 | The end | none | CLOSE |

"Changed" is measured against the state when the step began. A loaded older game or another seat starts the
measurement anew.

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
