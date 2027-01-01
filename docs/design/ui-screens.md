# Game screens: structure and the pattern for M3+ screens

Status 2026-12-13 (issue #61, the first game screen: the read-only galaxy map). Every later screen (colony, planets,
fleets, ship design, popups) follows this pattern. Decisions behind it: [ADR 0004](../decisions/0004-engine-and-presentation.md)
(no engine, own 640x480 canvas, Classic/Modern), [ADR 0005](../decisions/0005-architecture-and-determinism.md) (layers,
simulation driven by commands, player views), [ADR 0012](../decisions/0012-testing-and-parity.md) (pixel audit).
**A new window of the Remake names its places** (`Screen::mark_fields`), so it can be used without a mouse:
[`play-without-mouse.md`](play-without-mouse.md).

## Layers involved

```
app      main loop: platform events -> ui::InputEvent, screen clock, screen stack, 640x480 screen -> canvas -> window
  |        session: data folder (content::DataFiles) + picture cache (ui::Assets) + the loaded save
ui       Screen, Transition, ScreenStack, Surface (640x480 + screen palette + clip), Assets, the screens themselves
  |        reads: sim player views (never the raw state), presentation state of its own (map viewport, scroll offsets)
render   Framebuffer8 (indexed canvas), Sprite + draw_sprite (the original's draw and clip rules), scaling rules
platform SDL3 only: window, events (window pixels), presentation of the canvas
sim      state records and player views (ui reads views; later ui sends commands)
save     original save -> sim records (+ presentation fields such as the galaxy-map scale)
content  DataFiles: a folder of *.LBX files (imported or an installed game), read-only; edition detection
formats  picture/palette/font/LBX decoders, RLE runs, PNG
```

`ui` sits one layer above `render` (it draws into render's canvas) and beside `platform` (neither uses the other);
`app` joins them. The layer table is in `cmake/OpenMOO2Options.cmake` and `scripts/ci/check_layers.py`.

## The parts

| Part | What it is | Rules |
|---|---|---|
| `ui::Surface` | The original's screen: 640x480 indices, the 256-colour screen palette (6-bit, as the VGA DAC), the clip rectangle | Screens draw only here and only at the original's coordinates. Palette: a screen sets its base palette (a `FONTS.LBX` palette) and applies the palette parts of the pictures it draws, in the original's order. Clip: inclusive, limited to the screen like the original's clip setter; `clear_clip()` = clipping off |
| `render::FontSet`, `draw_text` | The six fonts of the font archive with decoded glyphs; a string drawn with colour slots, optional outline style, spacing override and clip | Slot -> palette index and outline colours are the screen's choice (the galaxy map's are in `docs/re/galaxy-map.md`); the clip cuts per pixel; a string ends at NUL or code 21 |
| `render::Sprite`, `draw_sprite` | One stored frame of a picture entry, drawn with the original's blitter rules | Never a plain masked copy: inside the clip all stored RLE bytes are written (0 included); partly clipped, 0 is transparent and the right edge is cut per run ([`../re/formats/lbx-images.md`](../re/formats/lbx-images.md) "Drawing and clipping") |
| `ui::Screen` | One screen or popup | `name()`, `opaque()` (false for popups), `handle(InputEvent) -> Transition`, `tick() -> Transition` (a screen can end by itself, e.g. a video), `draw(Surface&)`. Drawing never fails: a screen's factory loads every picture first and returns `Expected` |
| `ui::Transition` | What the stack does after `handle` | `stay`, `push(screen)`, `pop`, `replace(screen)`, `quit`; applied after the handler returned (a screen never dies inside its own call) |
| `ui::ScreenStack` | The open screens, bottom to top | Input and ticks go to the top screen only. Drawing starts at the highest opaque screen and goes up (so a popup is drawn over the screen below it). An empty stack or a `quit` ends the program |
| `ui::InputEvent` | Key (named keys, letters/digits, F1-F12, modifiers) or mouse (move, down, up; button) | Mouse positions are **screen pixels** (0..639, 0..479; outside on the Modern bars). Screens never see SDL keycodes or window pixels |
| Mouse pointer | `Screen::pointer_cursor(pos)` (default 1 = normal, 0 = none), `Screen::system_pointer()` (which point of it counts: [`../re/mouse-pointer.md`](../re/mouse-pointer.md)), `Surface::pointer_images()` (the screen palette's 20 images, set in `draw`), `ui::draw_pointer` | The pointer is an overlay of the presented canvas (not in the 640x480 picture or `--snap`); top-left on the mouse, index 0 transparent; in a battle the middle of the picture counts, everywhere else that corner. Classic = original pictures, Modern = system pointer, `--pointer original\|system` overrides ([`../re/mouse-pointer.md`](../re/mouse-pointer.md)) |
| `ui::Assets` | Decoded pictures (`Sprite`), picture headers and font palettes, cached | Errors name the archive, the entry and the problem |
| app main loop | Owns the platform window, the stack, the surface and the session; runs beside the window's thread ([`even-pictures.md`](even-pictures.md)) | The window itself handles F11 and Alt+Enter ([`display.md`](display.md)); global keys (F10) are handled before routing; window pixel -> canvas pixel (`render::window_to_logical`) -> screen pixel (minus the centring offset). The screen clock ticks 60 times per second of real time (headless runs: one tick per frame, so snapshots are reproducible) |

## Presentation

The stack draws one 640x480 screen; only a wide screen (`Screen::wide()`) gets more columns, and only in a widescreen window of Modern ([`widescreen.md`](widescreen.md)). The app
puts the picture into the presentation canvas:

- **Classic** (`--classic`): the canvas is the 640x480 screen; the window shows it at the largest whole-number factor.
  This is the reference for pixel comparisons with the original.
- **Modern** (default): the canvas follows the window (whole-number zoom, ADR 0004); presentation level 1 = the
  640x480 screen centred, bars index 0. Level 2 (`widescreen` setting, on by default, #164): the canvas is 480 to 600 rows high
  and as wide as the window allows, the wide screens use all of it, a darkened star field surrounds every other screen.

**Another size under a held button** (Remake, #1920): when the canvas, the boxes' scale or the player's size changes while a
mouse button is held, the stack forgets the press (`ScreenStack::set_canvas`, the same as a lost focus): a place pressed in the old
picture means nothing in the new one. The boxes of the guide, of the first question and the bar of an editor's test do the
same (`ScreenStack::moves`). Classic's canvas never changes.

`--snap PATH` writes the 640x480 screen (not the canvas) as PNG when the program ends, in both modes; with
`--canvas-width` the whole canvas.

## Simulation and presentation

- A screen gets a **player view** (`sim::GalaxyView` for the map) and its own **presentation state** (for the map:
  `ui::MapViewport` = scale and view corner, the starfield parallax offsets). Presentation state is never part of
  the simulation; fields of it that the original keeps in the save (the galaxy-map scale steps) come from the save
  layer through the app.
- Screens do not change the simulation. A player's action is a simulation command (ADR 0005,
  [`commands.md`](commands.md)).
- Visual effects that need randomness (none today: the stars of the map do not twinkle, [`../re/galaxy-map.md`](../re/galaxy-map.md)) use their own
  generator, never the simulation's.

## How to add a screen (checklist)

1. RE first: which pictures (archive, entry, frame), palette, positions, draw order and clip the original uses; write
   it down in `docs/re/` (own words, own names). Verify with a DOSBox capture.
2. A player view in `sim` for what the screen shows (or extend one), filled from the state.
3. A `ui` screen class plus a loader (`load_<screen>_art(Assets&, view) -> Expected`) and a free draw function
   (`draw_<screen>(Surface&, art, view, state)`) so tests and the capture comparison can call it without a window.
4. Unit tests with synthetic pictures (`tests/ui/galaxy_fixture.hpp` is the model) and, data-gated, a comparison with
   captures of the original (`tests/ui/galaxy_map_data_test.cpp` is the model; cases in a local file).
5. The screen opens through a `Transition` from another screen (or from the app for the first screen).

**While a picture fades out it stands still** (as in the original, `docs/re/new-game.md` "Fades between screens"): the click that ended it may have put the next
person's view or another game into the session already. A screen that reads such a value when it draws asks `Screen::fading_out()` first; the galaxy map and the notes on it do (#1453).

## The colony screen and the star system popup (#86)

`ui::ColonyScreen` follows the checklist: RE in [`../re/colony-screen.md`](../re/colony-screen.md); player view
`sim::ColonyView` (filled by `save::to_colony_view`) and `sim::StarSystemView` (`save::to_star_system_view`); loader
`load_colony_screen_art` + the layer functions `draw_colony_backdrop / panel / buildings / satellites / readouts /
buttons` (and `draw_colony_screen` = all of them in the original's order, so the capture comparison can test each
layer); the building placement is `ui::build_colony_layout` (own `sim::Rng` seeded with the colony index; golden
vectors from a Python model in `tests/ui/colony_screen_test.cpp`); the numeric building rules it needs are
`sim/building_rules.hpp`. Opening: the galaxy map's `set_star_handler` (a click on a star, nearest within 8 pixels)
-> `ui::StarSystemPopup` (non-opaque; the real popup since #88: [`../re/star-system-popup.md`](../re/star-system-popup.md),
loader `load_star_system_popup_art`, free draw function `draw_star_system_popup`, placed by `popup_origin` from the
star's screen position, which the map passes to its star handler) -> an own colony's planet icon -> the colony screen; RETURN, Enter and Escape pop. The clicks are handlers (`ColonyScreen::Actions`, filled by `app/src/colony_actions.cpp`): pick up, put down, send, the box
`ui::ColonySendBox`, sell, LEADERS, another colony, auto build (#245). `openmoo2 --load SAVE --colony N` opens colony slot N directly.
What the switches of the command line may do (`app/start_screens.hpp`, #1343, #1510): with a window no more than a click could, in both modes. `--colony` opens an own colony only, `--report` and
`--audience` an empire the player has met. In a save of several people at one computer `--order`, `--turns` and every switch that opens a screen are refused with a sentence, because nobody has sat down yet. With `--headless`
(tests) all of them do everything, as before.
The data-gated test reads `OPENMOO2_COLONY_CASES` (lines `<save> <colony slot> <capture.png> [pointer=x,y] [carrying] [ignore=x,y,w,h]...`).
Since #244 the test compares the whole picture (only the pointer's 24 x 24 pixels are left out; a word `pointer=x,y`
puts the pointer there, `carrying` means a colonist was picked up). The texts and readouts are `ui/colony_panel.hpp`: the view `sim::ColonyPanelView`
(`save::to_colony_panel_view`), the loader `load_colony_panel_art` (texts are made once, `ColonyPanelTexts`), one draw function per
readout, and `ColonyFrameState` (clock, pointer, carrying) for what changes from frame to frame: flashing texts, the own planet's mark, the
thing under the pointer. Panel background, roads and vegetation: #196; BUY and CHANGE: #184 ([`commands.md`](commands.md)). On a wide
canvas `ui::ColonyPlaces` says where each part is ([`widescreen.md`](widescreen.md) "The colony screen", #164): the loader places everything for 640
columns, `place_colony_art` moves it.

## The colonies list (#114)

`ui::ColoniesListScreen` follows the checklist: RE in [`../re/colonies-list.md`](../re/colonies-list.md); player view
`sim::ColoniesListView` (filled by `save::to_colonies_list_view`, which also computes turns, BUY state and the maximum
population with the C++ economy); loader `load_colonies_list_art`, free draw function `draw_colonies_list` with the
presentation state `ColoniesListState` (sort order, first row, selected colony); the sort is the pure function
`colonies_list_sort`. Texts come from the player's data (E strings, tech names) through `core::format_game_text` and the
new paragraph printer `render::layout_paragraph / squeeze_paragraph / draw_paragraph` (colour sets, right alignment,
squeeze; the subset verified in the capture). Opening: the galaxy map's COLONIES button (`set_colonies_handler`) or
`--colonies`; a click on a row's name pushes the colony screen. Keys: `n p f i s r b` sort, `+` and `-` scroll, in the
Remake the cursor and page keys, too (#1482); Escape and RETURN leave. Data-gated test `tests/ui/colonies_list_data_test.cpp` (`OPENMOO2_COLONIES_CASES`: lines
`<save> <capture.png> [keys=...] [hover=x,y] [ignore=x,y,w,h]`). The rows, the map
box (`ui/list_map_box.hpp`), morale faces and events (`ui/colony_marks.hpp`), colonists in hand (`app/colonist_orders.hpp`:
questions, boxes, orders) and the help boxes ([`../re/help-areas.md`](../re/help-areas.md)) follow the original since #251.
BUY on a row sends the buy command (#184, [`commands.md`](commands.md)); the screen asks the app for a new view
(`ColoniesListScreen::Refresh`) whenever `Session::revision` changed, and keeps sort and scroll position.
## The research screen (#126)

`ui::ResearchBoxScreen` follows the checklist: RE in [`../re/research-screen.md`](../re/research-screen.md); player view
`sim::ResearchBoxView` built by `sim::research_box_view(const ResearchState&, player, const ResearchRules&)` (the list
rules of docs/re/research.md 4.1 and the box's own rules: target listed, repeatable counters + 1) from the player record
of the research state that `save::to_research_state` reads from the save (#121) and the Classic `research.rules` table
(`content::GameRules::research`); loader `load_research_box_art` (texts: tech names,
a message and an E string of the player's data, `Assets::language()` / `tech_names()` / `language_message()`) and the free
draw function `draw_research_box(Surface&, art, state)` (the capture comparison draws exactly that). Opening: the galaxy map's
`set_research_handler` (a click on the research readout, `kResearchReadout`) -> the app pushes the non-opaque box;
Escape and the CANCEL button pop. `openmoo2 --load SAVE --research` opens it directly. The data-gated test reads
`OPENMOO2_RESEARCH_CASES` (lines `<save> <capture.png> [hover=<slot>,<line>] [ignore=x,y,w,h]...`).
**Hook for the research commands:** `ResearchBoxScreen::set_pick_handler` (send the research command with field and app;
the app installs it: a click on a line sends the command and closes the box). The same screen is the advisor dialog (`ui/research_advisor.hpp`: opaque, the
slots at x + 81, the scientist beside them), shows the field list of a header click (`ui/research_list.hpp`) and the pressed button
frames, and opens the help of a technology on a right click (`ui/research_help.hpp`, #274). Case words of the data test:
`help=x,y` (a right click), `list=<slot>,<page>`, `advisor`.

### Scroll bars

`ui/scroll_bar.hpp` (#275) holds the arithmetic of the original's two kinds of bar (`ScrollBar`, `row_at_height`; RE:
[`../re/planets-list.md`](../re/planets-list.md) "Scroll bar") and `BarHold`, which says when the left button holds one: from a press on the
bar's field to the release, also when the pointer leaves the field in between (then nothing moves). While a bar is held the rows and
cells of the screen do not react. Every list with a bar uses it: planets, colonies, the colony screen's box with the colonies,
fleets, fleet panel, the leaders' ship page, the refit list and the design boxes (these with their own hold). The wide layouts pass their
shift.

## The new-game flow (#135)

Without `--load` the program opens the **main menu** of the player's data (without data: a person reads why, a headless or scripted run shows the test picture). RE and
verification: [`../re/new-game.md`](../re/new-game.md). Screens in `ui/new_game_screens.hpp`: `MainMenuScreen`,
`NewGameOptionsScreen`, `RaceSelectScreen`, `CustomRaceScreen`, `RulerNameScreen`, `BannerScreen`, each with a loader (`load_main_menu_art`,
`load_new_game_options_art`, `load_race_select_art`, `load_ruler_name_art`, `load_banner_art`), a free draw function (`draw_main_menu`,
`draw_new_game_options`, `draw_race_select`, `draw_ruler_name`, `draw_banner_select`) and a state
struct, so the data-gated test `tests/ui/new_game_data_test.cpp` (cases in `OPENMOO2_NEWGAME_CASES`) compares each look
with captures. Simulation side: `sim/new_game.hpp` (`NewGameSettings`, cycling, race traits from the pick bytes, race
assignment of the other empires, generator settings, `new_game_galaxy_view`); data side: `content/new_game_data.hpp`
(race traits, home star names, ruler names). The app (`app/new_game.cpp`, `open_main_menu`, `start_new_game`) chains
main menu -> options (push) -> race selection (replace) -> ruler name (replace) -> banner colour (replace) -> generated galaxy map (replace); the galaxy seed is `--seed N` or
taken from the clock. Headless navigation: `docs/tools/input-script.md` ("New game" example). A new game has a full game state since #182, so its map has the star popup, the colonies list and the other screens. After it the home star name prompt opens (`app/home_star.cpp`). The custom race screen (`sim/custom_race.hpp`, `race.rules`) and the race description lines are made (#143, #144).

## The planets list (#133)

`ui::PlanetsListScreen`, built like the colonies list: RE in [`../re/planets-list.md`](../re/planets-list.md); player view
`sim::PlanetsListView` (filled by `save::to_planets_list_view`: the explored, unsettled planets with their row facts and
the flags of the five restrictions, the star map's stars); the restriction and sort rules are pure functions
(`sim::planet_passes`, `sim::PlanetsListOrder::refilter / resort`, the latter on `sim::watcom_qsort`, the original's
unstable library sort); loader `load_planets_list_art`, free draw function `draw_planets_list` with the presentation
state `PlanetsListState` (restrictions, sort button, first row, the scroll bar's position value, hover row, scanned
star). The row texts use E and H strings from the player's data; the E words are shared with the colonies list
(`ui/planet_words.hpp`). Opening: the galaxy map's PLANETS button (`set_planets_handler`) or `--planets`. Keys: digits
1 to 5 switch the restrictions, `+` and `-` scroll, in the Remake up / down / page keys, too (#1482), Escape and RETURN leave; the sort buttons, the
restrictions, the arrows and a click on a map star work with the mouse. The SEND buttons send the colonise order (#146, #204). Data-gated test `tests/ui/planets_list_data_test.cpp` (`OPENMOO2_PLANETS_CASES`: lines
`<save> <capture.png> [key=c] [click=x,y] [hover=x,y] [ignore=x,y,w,h]`, steps replayed in order). The ship markers, route line and travel-time text are drawn (#146); the animation phases of the markers are not reproduced.

## The leaders screen (#151)

`ui::LeadersScreen`, built like the planets list: RE in [`../re/leaders-screen.md`](../re/leaders-screen.md); player view
`sim::LeadersView` (filled by `save::to_leaders_view`: the viewer's first four hired or offered ship officers and colony
leaders in record order with level, cost, upkeep, place and skill lines, the stars of the small map, the star line data; level,
cost and upkeep come from the C++ leader and economy rules); the 54-row skill table is the published rule table
`leaders.skill` (`sim::LeaderRules::skills`: kind, mask, value, divisor, E string number of the name, print format); loader
`load_leaders_art`, free draw function `draw_leaders` with the presentation state `LeadersState` (page, shown star, hovered panel,
flash value). Opening: the galaxy map's LEADERS button (`set_leaders_handler`) or `--leaders`; it opens on the colony page; the colony
screen's LEADERS button opens it on the colony's star (`open_at_star`). Keys: `s`
ship officers page, `c` colony page, Escape and the RETURN button leave (in Classic Enter clicks at the pointer, as in the original); a click on a tab switches the page.
**Orders (#247):** the clicks are in `leaders_input.cpp`; the app gives the screen a `LeadersHost` (`preview`: the view after the steps so
far, `commit`: send them as one `LeaderOrders` when the screen is left, `assets` for the boxes); without a host the screen only shows.
What the Remake adds on a wide window (names on the map, list of posts, card, #469) is in `leaders_wide.cpp`, its switches come through
`LeadersHost::extras` ([`widescreen.md`](widescreen.md) "The leaders screen").
What a leader on offer brings along (#704, #1009, Remake only, every width) is in `leader_gifts.*`: a sign on the portrait (`gift_sign`), its tooltip (`LeadersScreen::tooltip`) and the line of the hire box and the card; `sim::LeaderRow::gifts` holds it, filled by
`sim::leader_gifts` ([`comfort-features.md`](comfort-features.md)).
The hire popup is `ui::LeaderOfferScreen` (`leader_offer_screen.*`), also used for the offer after a turn (`app/leader_offers.cpp`, armed by
the turn prompts of the map). Data-gated test
`tests/ui/leaders_screen_data_test.cpp` (`OPENMOO2_LEADERS_SCREEN_CASES`: lines `<save> <capture.png> [key=c] [click=x,y]
[rclick=x,y] [hover=x,y] [ignore=x,y,w,h]`; boxes and popups open on top as in the program).

## The diplomacy screen (#186)

`ui::RacesScreen` (the original's "race relations" screen of the RACES button, screen id 6; the player's spies are carried from row to row, #935), built like the leaders screen: RE in
[`../re/diplomacy-screen.md`](../re/diplomacy-screen.md); player view `sim::RacesView` (filled by `save::to_races_view`: the met
empires in empire order, then the eliminated ones and, with the lore skill, every other empire, at most seven, each with its race,
colour, leader name, attitude, treaty, trade and research values, tribute, spies with their mode and the ignore mark; plus the
viewer's two spy values from the espionage port); loader `load_races_art` (RACES.LBX, the BILLTEXT messages and the E strings of the
treaty words), the treaty line text `ui::races_treaty_text`, free draw function `draw_races` with the presentation state `RacesState`
(hovered slider). Opening: the galaxy map's RACES button (`set_diplomacy_handler`) or `--diplomacy` (`--races`); RETURN and Escape
leave. The pointer on a slider prints the mood word. AUDIENCE, REPORT, DECLARE WAR, IGNORE and the spy mode buttons work through handlers of the app (#188 to #190); DECLARE WAR on an empire that is at war with the viewer already brings a notice in the Remake only (#2383); the audience itself is the next section. Data-gated test `tests/ui/races_screen_data_test.cpp` (`OPENMOO2_RACES_SCREEN_CASES`: lines `<save> <capture.png>
[key=x] [click=x,y] [hover=x,y] [ignore=x,y,w,h]`).

## The audience scene and the race report (#188, #189)

`ui::AudienceScreen` (RE: [`../re/diplomacy-audience.md`](../re/diplomacy-audience.md)): player view `sim::AudienceView` (filled by
`save::to_audience_view`: the other empire's race, colour and leader, the menu flags and the greeting kind), loader `load_audience_art`
(DIPLOMAT.LBX room and hologram frames drawn over each other into one frame buffer per step, the texts with their placeholders), free
draw function `draw_audience` with `AudienceState` (frame, highlighted entry); the screen clock (`tick`) plays the 38 entrance frames
once and then loops the 32 hologram frames. `ui::ReportScreen` (RE: [`../re/diplomacy-report.md`](../re/diplomacy-report.md)): view
`sim::ReportView` (`save::to_report_view`), `load_report_art`, `draw_report`; pixel-equal, with the reported
empire's spies at the viewer since #903. Both open from the diplomacy screen: the AUDIENCE and REPORT buttons choose a mode (`RacesMode`), a click on a
portrait in the mode runs `RacesScreen::set_audience_handler` / `set_report_handler`; start options `--audience N` and `--report N`.
Data-gated tests `tests/ui/audience_screen_data_test.cpp` (`OPENMOO2_AUDIENCE_CASES`) and `report_screen_data_test.cpp`
(`OPENMOO2_REPORT_CASES`).

## Open points

- Text drawing is there (`render::draw_text` with `render::FontSet`, `ui::Assets::fonts()`; the galaxy map draws star
  names, #74). The values of the right panel are drawn by `ui::draw_map_values` (#240). Open: the highlighted-name variant; the pointer is done (#84):
  Classic draws the original's cursor pictures, see [`../re/mouse-pointer.md`](../re/mouse-pointer.md).
- Animations need the original's timing (main-screen frame rate): palette cycling, the twinkling of the scanned star in the planets list.

## Data folder, logging and save sanity checks (#65)

- **`--data DIR`** is any folder that directly holds the game's `*.LBX` files: the importer's output (default) or an
  installed game folder. It is only read. `content::detect` (the importer's edition detection) identifies it when a save
  opens, and `app::edition_notes` turns the result into warnings (never a refusal): data older than 1.31, the digital
  1.40b-era English data, an unrecognised folder, a default language other than English.
- **Console log:** without `--log` or `OPENMOO2_LOG` only warnings and errors reach the console (`Config::console_level`);
  the log file and the in-memory ring keep their ADR 0011 levels. A failure is printed once: by its log line when the
  console shows errors, else as a plain `openmoo2:` line on stderr.
- **Save sanity checks** (`save::read_galaxy_block`, `save::to_game_state`): the fields the map uses are range-checked
  and a violation *refuses* the save with the file, offset and value: map scale (10, 12, 14, 15, 18, 20, 30; a larger galaxy 10 to 115), zoom cap (0..3),
  galaxy size (1..1518 x 1..1200, a larger one up to 5800x2320), nebula count (0..4) and kind (0..11), star position inside the galaxy, star size
  (0..2) and class (0..6), current player below the player count. Links the map does not read only *warn* (one line per
  kind, with the first example): star orbit -> planet number, planet -> star, planet -> colony, a nebula placed
  outside the galaxy, the colony high-water mark. The format has no checksum, so damage in fields nobody reads cannot
  be found.

## The fleets screen (#153, #248)

`ui::FleetsScreen`, built like the planets list: RE in [`../re/fleets-screen.md`](../re/fleets-screen.md); player view
`sim::FleetsView` (filled by `save::to_fleets_view`: the galaxy map's fleet icons with their member ships, per icon the ships in
grid order (`sim::sort_fleet_ships` on `sim::watcom_qsort`), the small map's stars, the officer and ship facts that light the buttons);
loader `load_fleets_art`, free draw function `draw_fleets` with the presentation state `FleetsState` (shown fleet, first grid row,
selected ships, scanned ship, the blinking icon's frame). Opening: the galaxy map's FLEETS button (`set_fleets_handler`) or `--fleets`.
The screen class is in `fleets_actions.cpp` (clicks, keys, orders), the line between the arrows and the ship data in `fleets_panel.cpp`, the
app's side in `app/src/fleet_handlers.cpp`: `FleetsHooks` gives the trip planner, the facts before an order, `issue_command` and the boxes; when
`Session::revision` changes the screen loads its view again. Computed values (beam attack and defence, hit points) come from
`sim::fill_fleet_details`. Keys: Escape leaves, Enter too (in the Remake it presses the mark, in Classic it clicks at the pointer), S, A, R, L, U, C as the buttons, `-` `+` scroll, `,` `.` the fleets, F5 / Alt+F5 the
relocations; the mouse wheel scrolls. Data-gated test `tests/ui/fleets_data_test.cpp`
(`OPENMOO2_FLEETS_CASES`: lines `<save> <capture.png> [click=x,y] [hover=x,y] [tick=N] [ignore=x,y,w,h]`).

## The window with all data of a ship (#268)

`ui::ShipWindowScreen`: RE in [`../re/ship-window.md`](../re/ship-window.md); player view `sim::ShipWindowView` (`sim/ship_window.hpp`), computed
from a combat record, so campaign ships and ships in a battle share one path. It opens over the fleet panel, the fleets screen and the ship
page of the leaders screen (right click on an own ship); `battle_ship_window` makes it for a combat record, and the battle screen gets it
through the hook `TacticalRun::scan`. The name line sends `RenameShip`. `draw_battle_portrait` (`ui/battle_portrait.hpp`) draws the ship
with its shield outlines, or the planet with its garrison. Data-gated test `tests/ui/ship_window_data_test.cpp`
(`OPENMOO2_SHIP_WINDOW_CASES`: lines `<save | battle state> <capture.png> ship=N [on=fleets] [ignore=x,y,w,h]`).

## The ship design screen (#175, #246)

`ui::ShipDesignScreen`, built like the leaders screen: RE in [`../re/ship-design-screen.md`](../re/ship-design-screen.md); player view
`sim::ShipDesignView` (filled by `save::to_ship_design_view` through `sim::make_ship_design_view`: the design template of one of the
viewer's five design slots as the original builds it when the screen opens, with every number of the three text panels, the weapon lines,
the special system ids, the free space and the lit or dull state of the count buttons and of BUILD; names and descriptions stay ids, the
screen resolves them from the player's data); loader `load_ship_design_art` (DESIGN.LBX, SHIPS.LBX, FONTS palette 4, the tech name list,
the TECHDESC descriptions, the H strings), free draw function `draw_ship_design`. Opening: the build screen's DESIGN and REFIT
(`app/src/ship_design_flow.cpp`), `--ship-design` with `--design-slot N` or the **D key** on the galaxy map (`set_design_handler`). Keys:
1..5 switch the slot of an unchanged design, Escape and CANCEL leave. The Remake counts the traits of the race in speed, parsecs, beam attack, beam
defence and missile evasion, as the finished ship has them (`design_screen_rules`, #2313); Classic shows the bare design, as the original. The training of a new crew
is not counted.

Editing: the screen owns a `sim::DesignEditor`, the working copy with every limit of the original; the boxes (`ui/design_boxes.hpp`:
`DesignPartBox`, `DesignSpecialBox`, `DesignWeaponBox`, `DesignListScroll`) are plain models with `hit` and `draw`, filled from the editor's
lists. BUILD calls the app's `Store`, which sends `sim::StoreDesign` or hands the design to the build screen's refit order.
`DesignScreenMemory` keeps what the original keeps between two openings (the filters and the mark of a changed name); it lives in the
`Session`. Data-gated test `tests/ui/ship_design_data_test.cpp` (`OPENMOO2_DESIGN_CASES`, with recorded input), unit tests
`tests/sim/design_editor_test.cpp`, `tests/sim/ship_design_screen_test.cpp`, `tests/save/ship_design_screen_test.cpp`,
`tests/ui/ship_design_screen_test.cpp`.

### The boxes in the Remake (#2988, #2989, #2990)

`ShipDesignScreen::set_own_boxes`, called for the Remake only; without it every box is the original's.

- **One look (#2989):** the boxes for special systems, shields and computers look like the weapon box: its upper end, its closed list field, its scroll bar and marker, its letters and its 14 rows from line to
  line, at the same place. In place of the filters, arcs and modifications there is only the metal strip below the list with CANCEL in it. `ui/design_frame` puts both ends together at run
  time from the player's own pictures; no picture is in the repository. A click on a line takes the part at once, as before. The title is the painted one of the original, also for
  shields and computers.
- **Sorting (#2988, `ui/design_sort`):** a click on a heading of the weapons or the special systems sorts by it, the second one turns the order round, the third one brings the original's order back. Numbers begin
  with the largest (damage: its highest value), words with A in the order of the encyclopedia's lists; a line without a value in the column stands at the end both ways, equal ones keep the original's
  order. "Fill the rest" and "none" always stay at the top. Only the lines move: a line carries its weapon or system, and the design is not touched. The list scrolls to the chosen line. A changed arc or
  modification changes the numbers of the chosen weapon but not its place, until the list is filled anew. The order of each list stays until the program ends (`DesignScreenMemory`). With the keys the
  headings are an area of their own behind the list.
- **The picture (#2990, `ui/design_picture`):** a right click on a line (with the keys: Shift + Enter) opens a square window with the turning picture of its technology in the room of the encyclopedia, with the same
  size rules, pace and first view, and nothing else ([`encyclopedia.md`](encyclopedia.md)). With the animations off, the pictures of the encyclopedia held or the calm look it stands still; a technology that only has a still picture shows that,
  one without any opens nothing. The next click or Escape closes the window and does nothing else; a right click on another line with a picture shows that one. From 144 free columns beside
  the box on it stands in the middle of them (240 at most; the 1280 x 540 of a 21:9 screen have 322), else over the right part of the list, beside its scroll bar. It is drawn last and puts its colours into places of the palette
  that no dot of the picture uses, so nothing else changes its colour.

Tests: `tests/ui/design_boxes_test.cpp`.

## Remake-only screens (#156, #233)

Screens with no original counterpart (the Rules window `ui::RulesScreen`, the galaxy settings `ui::GalaxySettingsScreen`, the settings dialog `ui::SettingsScreen`, the help box
`ui::HelpBoxScreen`) are put together from the original's own frames, buttons, switches, scroll bars and fonts, cut at run time from
the player's data, so they look as if the original had them (owner, 2026-12-18; before that they were flat panels). Rules, parts, colours and
spacing: [`native-look.md`](native-look.md); shared code `ui/native_look.hpp`. They take input as `InputEvent`s and are tested without game
data: a screen without pictures behaves the same and draws nothing. Details of the Rules window: [`rule-options.md`](rule-options.md).
Their texts exist in English and German (UTF-8 in the source; umlauts are composed glyphs, see "Language and umlauts" there);
the mouse wheel is an input event of its own (`InputEvent::Type::mouse_wheel`, delivered with the middle button so that
screens that only look for the left button ignore it; input script command `wheel`).

### The comforts over the screens (#234)

`app::Comforts` ([`comfort-features.md`](comfort-features.md)) sits between the main loop and the stack: it sees every
key (`key`) and mouse event (`mouse`) first, ticks after the stack and draws its layer (messages, tooltips) over the
finished picture. Two functions of the stack exist for it:

- `ScreenStack::request(transition)` applies a transition that no handler of the top screen returned (the T key ends the
  turn as the button does).
- `ScreenStack::reset(screen)` closes everything and starts with one screen (a load in the running game). It destroys the
  screens, so only code outside of them may call it; the quick load is done in `Comforts::tick`.

A new screen with pictures that need words gets a pure function in `ui/tooltips.*` and a line in `Comforts::tooltip`.

## The tactical combat screen (#185, #187)

`ui::TacticalScreen`: RE in [`../re/tactical-combat-screen.md`](../re/tactical-combat-screen.md). Input is a
`ui::TacticalSetup` (the combat records as far as the map reads them: view, layer offsets, tick, ships with side, colour, cell,
facing, hull class and picture, the planet's picture, the selected ship), read from a text file (`ui::parse_tactical_setup`;
`original/tools/tactical_setup.py` writes one from a running original) or made from a battle state
(`tactical_setup_from_state`). Loader `load_tactical_art` (map, ship and monster pictures, the combat palette with the two sides'
colours), free draw function `draw_tactical`.

With a `ui::TacticalRun` (a whole battle: state, rule tables, panel art) the battle is played (#187): the screen steps
`sim::TacticalBattle`; while a human ship waits, clicks and keys become `sim::TacticalOrder`s (`tactical_pick` tells what the
pointer is over), nothing else changes the battle. Refused orders open the original's message box. The panel
(`ui/tactical_panel.hpp`) is a view model (`tactical_panel`, testable without pictures) plus `draw_tactical_panel`; the boarding
box is `TacticalBoardScreen`. Opening: `--tactical FILE` (with `--data`) or a battle of the turn (`src/app/src/turn_run.cpp`).
The options panel is `ui/tactical_options.cpp`, the animations `ui/tactical_anim.cpp`. Data-gated test `tests/ui/tactical_data_test.cpp` (`OPENMOO2_TACTICAL_CASES`: lines
`<setup.txt> <capture.png> [ignore=x,y,w,h]`), unit tests `tests/ui/tactical_screen_test.cpp`.

## The dialogs of a human attacker (#187)

`ui/battle_dialogs.hpp`: `TargetDialog` (the star system box as a choice of the target; reports planet or fleet, the app decides)
and `ColonyPopup` (the popup over a beaten colony and its bombing). The popup reads `sim::ColonyPopupView` again after every bomb hit and
shows the buttons of `sim::colony_popup_buttons`; its explosions take their places from a counter of its own, the game's draws happen in
the simulation. Behaviour of the original: [`../re/turn-sequence.md`](../re/turn-sequence.md) section 9. `src/app/src/battle_questions.cpp`
turns the waiting question of the turn into one of these screens (texts, refusals, the treaty question) over a map drawn from the battle
step's tables; `TurnWorker` (`turn_run.cpp`) hands the answer back with the next frame.
