# Quality-of-life overlays (issue #170)

Status 2026-12-19. Owner decision of 2026-12-15 (ADR 0013, open-decisions C1): optional information layers on the
original screens, **Remake (Modern) only**, **off in Classic**, never changing a rule. The owner decides the defaults
later: "Remake Recommended" = every overlay unless the owner removes one. Until then every overlay is **off by
default** (the settings file and the settings screen switch them on). Code: `core/comfort_settings.hpp`
(`OverlaySettings`), `sim/map_overlay.hpp` (data), `ui/galaxy_map.*` (map drawing), `ui/colonies_list_screen.*` (list
drawing), `ui/settings_screen.*` (switches), `app/app.cpp` (wiring). Second group: `sim/star_colonies.*` (data),
`ui/more_overlays.*` (drawing), `ui/settings_screen.*` (switches), `app/comforts.*` (wiring).

## Decision: comfort settings, not rule options

Overlays are **comfort settings** (`overlay_*` keys of `settings.ini`, [`settings.md`](settings.md)), not `opt.ui.*`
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
"Recommended = all" becomes a change of the default values in `default_comfort_settings()` once the owner decides.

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
| M5 | Fleet destination lines + eta for ordered fleets | A line and a turn count for fleets that are ordered but not yet moving | Shows what an order will do before the turn ends | the ships' speed (not in the sim state yet) | later |
| M6 | Colony growth markers | At the left of every own star: a green arrow up = a colony grows, a red arrow down = one shrinks (this wins), two yellow lines = all are full | Find trouble without opening every colony | `ColoniesListRow::growth`, `population`, `max_population` (`sim::star_colonies`) | **now** (`overlay_colony_state`) |
| M7 | Unexplored star marker | A "?" at every star the viewer has not explored | Plan scouting | `NameTone::hidden` | **now** (`overlay_unexplored`) |
| M8 | Production summary | Under the name of every own star: a pickaxe with the turns until the first item is done, and a red "!" when a colony builds nothing | Spot idle colonies | `ColoniesListRow` queue data (`sim::star_colonies`) | **now** (`overlay_production`) |
| M9 | Supply / fuel range of ships | The range a selected fleet can reach and return from | Avoid stranding ships | ship range per hull and tech (the movement rules have it) | later |

### Lists and other screens

| # | Overlay | Shows | Why it helps | Needs | Status |
|---|---|---|---|---|---|
| L1 | Colonies list: population and growth | Under every colony name: population / maximum and the growth in the scan text's own "+Nk" form (the original shows both only for the selected colony) | Compare all colonies without selecting each | `ColoniesListRow::population`, `max_population`, `growth` | **now** (`overlay_list_growth`) |
| L2 | Colonies list: net numbers | Net food, industry and research as figures next to the icon rows | The icons hide the exact value | `ProductionRow::total`, `spent` | **now** (`overlay_list_net`) |
| L3 | Planets list: distance to the nearest own colony | An extra numeric column | Pick colony targets | star positions (`sim::own_colony_parsecs`) | **now** (`overlay_distances`) |
| L4 | Fleets screen: total upkeep / speed | Extra figures per fleet | Judge a fleet at a glance | ship records | later |
| L5 | Research box: expected turns of every project | "about N turns" at the lower right of each slot | Plan research | `sim::research_turns` (the original's own estimate) | **now** (`overlay_research_turns`) |

## Design details of the implemented overlays

- **Layer order (map):** after the fleet icons (so numbers lie on top of icons), clipped to the map window, before the
  stardate. Text uses the original's small fonts and the viewer's empire colours (the colours of its star names), with
  the same outline.
- **M1** outline: solid line in the green of the own movement lines; radius in galaxy units = (scanner parsecs +
  building bonus) x 30. Ships with a stealth value need a closer scanner, so the outline is the largest range of the
  rule, not a promise that everything inside is seen (hypothesis for the exact stealth threshold; the range numbers
  come from the same code that decides what the map shows).
- **M2** text right of the star sprite, **M3** right of the fleet icon's top, **M4** centred above the destination
  star using the game's own "eta" string, so no new text needs translating.
- **L1** is a line of numbers in font 0 below the name box (the name box ends 23 pixels below the row's top; the row
  pitch is 31). A negative growth is drawn in the game's red.
- **M6, M8** are our own 7 x 7 drawings (the game has no pictures this small) in the closest colours of the screen's
  palette. The figures are worked out again when the game changed while the map was covered (`Comforts::tick`). Goods and
  housing never finish, so they show no number and no "!"; a colony with automatic build is never "idle".
- **M7** stands where the star's name will be; black holes get none.
- **L2** stands in the lower right corner of each job column: output minus upkeep, food with its sign, red when negative.
  Shipped-in food is not counted: the number says what the colony itself makes.
- **L3** is the third line of the size column, e.g. "4 pc", counted as the trips of the fleets are (rounded up). Outposts
  are no colonies here. It is hidden while a warning box is open.
- **L5** uses the present research points and the points already collected. A breakthrough is random once the points
  exceed the cost, so it is an expectation (*about*), not a promise.
- The new-game map (before the first save) shows no overlays: it has no game state to derive them from; every map
  built from a loaded game or after a turn end has them.

## Settings screen

Five more rows of switches (F10, Modern): "Map: scanner range", "Map: colony counts", "Map: fleet ship counts",
"Map: arrival turns", "List: pop and growth"; the second group is on the page behind "More...". Changes apply at once because the screens read the settings at every
drawing.

## Tests

`tests/core/comfort_settings_test.cpp` (keys, file round trip, Classic forced off), `tests/sim/map_overlay_test.cpp`
(counts, ranges, arrivals), `tests/ui/galaxy_map_test.cpp` (octagon, off = identical pixels, only outline pixels
change), `tests/sim/star_colonies_test.cpp` and `tests/ui/more_overlays_test.cpp` (second group),
`tests/ui/colonies_list_screen_test.cpp` (growth text), `tests/ui/settings_screen_test.cpp` (the rows).
Screenshots: `openmoo2 --headless --data DIR --load SAVE --settings FILE --snap N out.png` with a settings file that
switches overlays on.
