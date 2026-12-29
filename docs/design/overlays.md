# Quality-of-life overlays (issue #170)

Status 2026-12-19. Owner decision of 2026-12-15 (ADR 0013, open-decisions C1): optional information layers on the
original screens, **Remake (Modern) only**, **off in Classic**, never changing a rule. Every overlay is
**off by default** (owner, 2026-12-23, decision S36), an exception to "Remake Recommended = every enhancement" (the settings file and the settings screen switch them on). Code: `core/comfort_settings.hpp`
(`OverlaySettings`), `sim/map_overlay.hpp` (data), `ui/galaxy_map.*` (map drawing), `ui/colonies_list_screen.*` (list
drawing), `ui/settings_screen.*` (switches), `app/app.cpp` (wiring). Second group: `sim/star_colonies.*` (data),
`ui/more_overlays.*`, `ui/map_areas.*`, `ui/fleet_figures.*` (drawing), `ui/settings_screen.*` (switches), `app/comforts.*` (wiring).

## Decision: comfort settings, not rule options

Overlays are **comfort settings** (`overlay_*` keys of `openmoo2.ini`, [`settings.md`](settings.md)), not `opt.ui.*`
rule options ([`rule-options.md`](rule-options.md)). Reasons:

1. An overlay only draws; it changes no result, no save content and no parity test. Rule options are chosen before a
   game starts, stored as `option` lines of the save sidecar and make a game "modified rules"; an overlay in the
   sidecar would wrongly mark every game as modified and would lock a purely visual choice for the game's lifetime.
2. A player wants to switch a layer on and off in the middle of a game (F10, takes effect at once). Rule options are
   fixed per game (open-decisions A5).
3. ADR 0006 keeps the registry for what changes rules ("Recommended" there means the rule set). A per-user view
   preference belongs with the other per-user preferences, which are already never stored in a save.

"Off in Classic" is enforced by `effective_comfort_settings(stored, classic = true)`, which forces every overlay off
whatever the file says (as for fade speed or video scaling); the settings screen is not offered in Classic.
The default values (all off) are in `default_comfort_settings()`.

**The original's pixels stay untouched when an overlay is off**: a screen draws its overlays after the original layers
and only when at least one is on (`MapOverlays` null or `any()` false = the code path of the original picture).

## Candidates

"Needs" lists the existing view data. Status: **now** = implemented, **later** = candidate.

### Galaxy map

| # | Overlay | Shows | Why it helps | Needs | Status |
|---|---|---|---|---|---|
| M1 | Scanner range | An outline around every own colony star at the colony's scanner range (base range of the empire's scanner technology plus the best range building there). The original measures distance as the larger axis difference plus half the smaller one, so the outline is an octagon, not a circle | See at a glance which fleets and stars the empire can watch and where a gap is | `Empire::scanner_state`, `ColonySite::range_bonus`, star positions (`sim::map_overlay_view`) | **now** (key `overlay_scan_range`) |
| M2 | Colony counts | A small number beside every own star: colonies, and "+n" for outposts | The map shows only the star's colour, not how developed it is | `ColonySite` per star | **now** (`overlay_colony_badges`) |
| M3 | Fleet ship counts | "xN" beside the icon of every own fleet with two or more ships | One icon stands for any number of ships | `FleetSight::ships` | **now** (`overlay_fleet_ships`) |
| M4 | Arrival turns | At every destination star of an own fleet in transit: the game's "eta" text with the turns until the first fleet arrives | The original puts the eta only beside the moving icon; many fleets make the destinations hard to read | `FleetSight::line_to`, `eta` (`sim::own_arrivals`) | **now** (`overlay_arrivals`) |
| M5 | Turns of ordered fleets | The game's "eta" text also beside an own fleet that has its order but has not left yet. The line to the destination is already there: the original draws it for moving and for ordered own fleets | Shows what an order will do before the turn ends | `FleetSight::order_eta` (the planned turns in the ship record) | **now** (`overlay_order_turns`) |
| M6 | Colony growth markers | At the left of every own star: a green arrow up = a colony grows, a red arrow down = one shrinks (this wins), two yellow lines = all are full | Find trouble without opening every colony | `ColoniesListRow::growth`, `population`, `max_population` (`sim::star_colonies`) | **now** (`overlay_colony_state`) |
| M7 | Unexplored star marker | A "?" at every star the viewer has not explored | Plan scouting | `StarSight::explored` | **now** (`overlay_unexplored`) |
| M8 | Production summary | Under the name of every own star: a pickaxe with the turns until the first item is done, and a red "!" when a colony builds nothing | Spot idle colonies | `ColoniesListRow` queue data (`sim::star_colonies`) | **now** (`overlay_production`) |
| M9 | Range of the ships | One dotted outline around everything the own ships can reach from the colonies and outposts of the empire and its allies; while the panel of an own fleet is open, the range of that fleet | Plan outposts and attacks without trying each star | `MapOverlayView::supply`, `ship_range`, `FleetSight::range` | **now** (`overlay_ship_range`) |
| M10 | Areas of the empires (#698) | The area every empire controls in its colour, in one of five styles ([`map-areas.md`](map-areas.md)) | See at a glance who lives where and where two empires meet | `NameTone::owner`, `owner_colour` (`sim::held_stars`) | **now** (`overlay_areas`) |

### Lists and other screens

| # | Overlay | Shows | Why it helps | Needs | Status |
|---|---|---|---|---|---|
| L1 | Colonies list: population and growth | Under every colony name: population / maximum and the growth in the scan text's own "+Nk" form (the original shows both only for the selected colony) | Compare all colonies without selecting each | `ColoniesListRow::population`, `max_population`, `growth` | **now** (`overlay_list_growth`) |
| L2 | Colonies list: net numbers | Net food, industry and research as figures next to the icon rows | The icons hide the exact value | `ProductionRow::total`, `spent` | **now** (`overlay_list_net`) |
| L3 | Planets list: distance to the nearest own colony | An extra numeric column | Pick colony targets | star positions (`sim::own_colony_parsecs`) | **now** (`overlay_distances`) |
| L4 | Fleets screen: speed, range, command points | One line between the ship grid and the buttons, for the selected ships or, when none is selected, for the whole own fleet | Judge a fleet at a glance; see what a split would bring | `FleetsShip::travel`, `sim::fleet_figures` | **now** (`overlay_fleet_figures`) |
| L5 | Research box: expected turns of every project | "about N turns" at the lower right of each slot | Plan research | `sim::research_turns` (the original's own estimate) | **now** (`overlay_research_turns`) |

## Design details of the implemented overlays

- **Layer order (map):** after the fleet icons (so numbers lie on top of icons), clipped to the map window, before the
  stardate. Text uses the original's small fonts and the viewer's empire colours (the colours of its star names), with
  the same outline.
- **M1** outline: solid line in the green of the own movement lines; radius in galaxy units = (scanner parsecs +
  building bonus) x 30. Ships with a stealth value need a closer scanner, so the outline is the largest range of the
  rule, not a promise that everything inside is seen (hypothesis for the exact stealth threshold; the range numbers
  come from the same code that decides what the map shows).
- **At the window's edges** (#890) a figure keeps its usual place as long as it is whole in the map's window. Else it takes the first
  place round the star that is whole and covers neither the star, its name, another figure nor, if possible, icons and other names:
  below the name, beside it, above the star, beside the star (`ui/src/map_figures.*`). A star that is itself outside takes its
  figures out with it.
- **M2** text right of the star sprite, **M3** right of the fleet icon's top, **M4** centred above the destination
  star using the game's own "eta" string, so no new text needs translating.
- **L1** is a line of numbers in font 0 below the name box (the name box ends 23 pixels below the row's top; the row
  pitch is 31). A negative growth is drawn in the game's red.
- **M6, M8** are our own 7 x 7 drawings (the game has no pictures this small) in the closest colours of the screen's
  palette. The figures are worked out again when the game changed while the map was covered (`Comforts::tick`). Goods and
  housing never finish, so they show no number and no "!"; a colony with automatic build is never "idle".
- **M7** stands where the star's name will be; under the name when the map shows one of a star that is not explored (a colony of
  a known empire, #2221). No mark at a name in brackets (it says the same) and none at a black hole.
- **L2** stands in the lower right corner of each job column: output minus upkeep, food with its sign, red when negative.
  Shipped-in food is not counted: the number says what the colony itself makes.
- **L3** is the third line of the size column, e.g. "4 pc", counted as the trips of the fleets are (rounded up). Outposts
  are no colonies here. It is hidden while a warning box is open.
- **L5** uses the present research points and the points already collected, and the cost the turn compares with (a repeatable field is
  shown one step dearer, #703). The chance of the next turn is a comfort of its own ([`comfort-features.md`](comfort-features.md)). A breakthrough is random once the points
  exceed the cost, so it is an expectation (*about*), not a promise.
- **M5** uses the text and font of the original's own "eta" of a moving fleet, 4 pixels further left (the icon waits
  at the upper left of the star). Nothing is planned again: the
  number is the one the order stored in the ships.
- **M9** counts as the trip planner does: true circles (not the octagon of the scanners) of range x 30 galaxy units,
  half as much again when every ship of the open fleet has the special for a longer range (the shortest range counts).
  Circles that overlap become one outline. No line without a limit. Two rules are not in the picture: a black hole can
  block a lane inside the outline, and an explored wormhole can lead out of it; the fleet panel's readout stays the
  judge for a single star.
- **M10** (#698, decision S87: a setting of its own; off at first because it changes the look of the whole map). The rule: *a place belongs
  to the empire that owns the nearest star, up to 4 parsecs away.* The styles with
  round edges go a little further where stars of an empire stand close together ([`map-areas.md`](map-areas.md)).
  - **Whose star it is** says the map itself: a star counts for the empire in whose colour its name is written. `sim::held_stars` gets the
    finished `GalaxyView` and not the game's state, so the layer cannot know more than the map shows. A colony of an empire the player has not
    met leaves no trace, no area and no bend in the border of another one. Several people at one computer each see their own.
  - **Why no real range:** the range of ships or scanners, the size of colonies or their number would tell what the player does not know. So
    the reach is the same for every empire and every star. It says who lives nearest, not who can fight there.
  - **Order:** above the nebulae, below lines, names, stars, fleets and every other overlay. With the layer on the lines always come after the
    nebulae.
  - **Colours:** the border has the colour of the names. Inside each empire has a dark shade of its own from the map's palette, chosen by its hue: a tint
    mixed from the bright colour finds no dark green and no dark brown there, so it showed the area of one empire in the colour of another. No
    shade is the colour of a line that lies over it (`ui/map_lines.hpp` has them all, a test compares), or the line would be gone there. All
    darker greens of the palette are colours of lines: green and the five new colours have a brighter shade that fills one pixel in four,
    which is as dark as the others. The wormhole lines' own grey is about as dark as the shades, so they are lighter while the layer is on. Only
    the first 192 palette entries are used, because boxes over the map change some of the others. The border is as wide as the other lines
    of the map and grows with the seamless zoom (#905); its place is exact to a part of a pixel. With red-green blindness the dark
    shades of brown and red look nearly the same; the setting for signs beside the colours (`access_signs`) puts the
    empire's shape beside every name, so each area still says whose it is, and the one for lines in blue and orange (`access_line_colours`) keeps the
    green lines visible on brown, orange and yellow.
  - **The five styles**, how they are made, their speed and their tests: [`map-areas.md`](map-areas.md).
- **L4** shows the speed the trip planner uses (the empire's drive, plus the best navigator among the ships), the
  shortest range and the sum of the command points (hull class + 1 for each ship; a ship built in this turn counts from
  the next one, as in the command summary). There is no money figure per fleet: a ship costs money only when the empire
  has too few command points, and that sum belongs to the empire, not to a fleet. Other empires' fleets show nothing.
- The new-game map (before the first save) shows no overlays: it has no game state to derive them from; every map
  built from a loaded game or after a turn end has them.

## Settings screen

All are switches of the page Interface (F10, Modern), under "Galaxy map" and "Lists and boxes" ([`menus.md`](menus.md)). Changes apply at
once because the screens read the settings at every drawing.

## Tests

`tests/core/comfort_settings_test.cpp` (keys, file round trip, Classic forced off), `tests/sim/map_overlay_test.cpp`
(counts, ranges, arrivals), `tests/ui/galaxy_map_test.cpp` (octagon, off = identical pixels, only outline pixels
change), `tests/sim/star_colonies_test.cpp` and `tests/ui/more_overlays_test.cpp` (second group, range outline, fleet
figures), `tests/sim/map_areas_test.cpp` and `tests/ui/map_areas_test.cpp` (areas: the rule, nothing unknown, off = the same picture,
Classic), `tests/sim/commands_test.cpp` (a ship's figures leave the game state as it was),
`tests/ui/colonies_list_screen_test.cpp` (growth text), `tests/ui/settings_screen_test.cpp` (the rows).
Screenshots: `openmoo2 --headless --data DIR --load SAVE --settings FILE --snap N out.png` with a settings file that
switches overlays on.
