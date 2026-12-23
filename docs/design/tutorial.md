# Tutorial for new players (#306)

Status 2026-12-22. Remake only. Wanted by the owner on 2026-12-19 ([`comfort-features.md`](comfort-features.md)).

## Decisions

- **A guide beside the game, not a scenario.** The player plays an ordinary game; a box says what to try next and a
  frame marks the place. No map of its own, no scripted events, no forced input.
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
- **What stays free** (`ui::tutorial_keep_free`): the framed place, and per screen the fleet box wherever it opened,
  the fields of the listed empires and the buttons of the race screen, the rows of the colonies list and its sort bar,
  the colony's upper part with LEADERS and RETURN, the menu of the main menu and the button bar of the map. No button
  of the tutorial lies on a button of the game (the value boxes right of the map may lie under the box's body). Beside
  a large fleet box at 640 columns the box is 300 wide instead of 320.
- **No room:** the box is left out and only the frame is drawn (the race screen with all seven empires listed, a
  colonies list with more than six colonies). Fields without an empire may be covered: nothing else is free there.
- **Every step** has SKIP STEP; the box has END GUIDE.
- **No small battle.** A safe set-up would need a game or a state made up for it; a fight inside the player's own
  game would change that game. The step is left out.
- **No game names** in any text: the texts say "a star", "a project", "another empire".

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
| frame, box, hit test, places of the fixed parts | `ui/tutorial_layer.*` |
| facts from the session, offer, settings | `app/tutorial_guide.*`, called from the main loop |

The box is the metal dialog of the game menu ([`native-look.md`](native-look.md)), cut smaller from the same picture.

## Tests

`tests/core/tutorial_test.cpp` (steps, conditions, skipping), `tests/ui/tutorial_layer_test.cpp` (every step,
screen and width: what stays free; clicks; nothing drawn while off; with game data the button words in both languages), `tests/app/tutorial_guide_test.cpp` (offer, switch off).
Only a run of the program with game data can show the look and the places of the frames.
