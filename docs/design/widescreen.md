# Widescreen (issue #164)

Status 2026-12-26: everything here is built. Presentation level 2 of [ADR 0004](../decisions/0004-engine-and-presentation.md): screens with a
scrollable view use the extra width, every other screen stays as it is and is centred on a filled background. **No new
or redrawn graphics**: everything shown comes from the player's own data at run time. A high-resolution interface stays
out of scope (open-decisions D1). Remake only; Classic keeps 640x480 and its pixels.
How the screens fill the height as well: [`tall-screens.md`](tall-screens.md) (#438).

## Words

| Word | Meaning |
|---|---|
| surface | what the screens draw into (`ui::Surface`): 640x480, or as much of the canvas as the screen can fill (`Screen::largest_canvas()`, [`tall-screens.md`](tall-screens.md)) |
| canvas width | how many columns the window has room for, 640..1280, always even (`render::widescreen_canvas_width`) |
| stage | everything the window shows, in canvas pixels: the surface in the middle, the backdrop around it |
| backdrop | the picture around a surface that does not fill the stage |
| frame | the 640x480 area of the surface a popup over the wide map works in |

## Size and scale

The window decides (how it opens and what is remembered: [`display.md`](display.md)). With the setting on, `render::AspectMode::wide` gives:

1. `fit` = the largest scale at which 640x480 fits into the window.
2. **Whole-number scale** (nearest neighbour, every game pixel is a square block) when the largest whole number that fits
   leaves room for at most 120 more rows ([`tall-screens.md`](tall-screens.md)); in a window narrower than 4:3 also when it
   covers at least 7/8 of the width.
3. Otherwise the picture **fills** the window at `fit`, with sharp scaling: enlarged to the next whole number first,
   then reduced smoothly. Only the edges between game pixels are softened, by less than one window pixel.
4. The stage is as many canvas pixels as the window holds at that scale; the canvas width is the stage width, limited to
   640..1280, its height the stage's.
5. A smaller whole-number scale chosen by the player has no limit of 1280; it counts for the map, battles and long lists ([`tall-screens.md`](tall-screens.md) "Step 10", #454).

| Window | Scale | Stage | Canvas | Remark |
|---|---|---|---|---|
| 1920x1080 | 2 | 960x540 | 960x540 | crisp, 60 more rows |
| 2560x1440 | 3 (100 %) | 854x480 | 854x480 | crisp, fills the screen (one window pixel is cut off at each side) |
| 3840x2160 | 4 | 960x540 | 960x540 | crisp, as 1080p |
| 3440x1440 | 3 | 1148x480 | 1148x480 | 21:9 |
| 2560x1080 | 2 | 1280x540 | 1280x540 | 21:9 |
| 1920x1200 | 2 | 960x600 | 960x600 | crisp, 120 more rows |
| 1366x768 | 1.6 | 854x480 | 854x480 | filled: whole pixels would need 288 more rows |
| 1280x960 | 2 | 640x480 | 640x480 | 4:3: as before |

The maximum of 1280 covers 21:9 at both common heights. 32:9 gets backdrop at the sides.

The setting value `fill` always uses rule 3 (480 rows: larger at 1080p, softer edges), but for the map, battles and long lists at a size the player has chosen ([`tall-screens.md`](tall-screens.md) "Step 10").

## The setting

`widescreen = off | crisp | fill | 16:9 | 21:9 | 32:9` in the comfort settings ([`settings.md`](settings.md)), default `fill` for new players (#1055, Q86): with no
settings file yet. A file from before keeps its value, and one without the line means `crisp`, the default until 2026-12-25 (`silent_file_config`). `off` is
the 640x480 screen in the middle with black bars, as large as whole pixels allow (as in Classic). Forced to `off` in Classic. It is a view preference: never in a save, never a rule, and it takes effect at once.

With the setting on, the automatic window size is a multiple of 854x480 instead of 640x480 (21:9: 1138x480, 32:9: 1706x480).

### A fixed shape (#2934)

`16:9`, `21:9` and `32:9` enlarge the picture as `fill` does, in the largest part of the window or the monitor that has the shape, with black bars around it (`app::picture_resolution`, so laid out as a smaller resolution in full screen is). *Picture size* works with them. `off` keeps a shape, too, the original's 4:3.

- **Two percent more or less are the same shape** (`platform::has_shape`): 2560x1080, 3440x1440, 3840x1600 and 5120x2160 are all 21:9, 1366x768 is 16:9. Such a monitor is filled to its edges.
- **Resolution** offers only sizes of the shape: in a window the usual ones that fit, in full screen also those the monitor does not report, since its mode never changes ([`display.md`](display.md)). *Automatic* is the largest part of the monitor that has the shape. With Crisp and Fill the lists are as they were.
- **Choosing a shape** changes a window of another one to the largest size of it that fits, and a resolution of another one to *Automatic* (`DisplayControl::choose_shape`). Behind full screen the window waits until it is shown again: who only tries the shapes there finds it as it was.
- **A window dragged, maximized or snapped to another shape** makes the setting Fill, at once in the file, or with the Accept of a page that holds changes back; its Cancel gives the window and the shape back (`app::shape_is_over`, `SettingsKeeper::let_go_of_shape`); with its shape kept nothing changes. What the game, full screen or a monitor that comes or goes does to the window does not count (`DisplayControl::take_player_size`). Cancel on an open page brings back both.
- A window of another shape remembered from before is not touched at the start; the picture then has bars.
- Classic reads `off` and never comes to any of this: its window can have every shape, as ever.

## Screens

- A screen says with `Screen::wide()` that it can use the extra width: the galaxy map, the colonies list, the
  planets list, the fleets screen, the leaders screen, the build screen, the colony screen, the battle screen, the landing scene, the
  ground combat, the ship design screen, the information screen, the race relations, the race report, the main menu, the score
  screen and the hall of fame do. The screen stack sets
  `Screen::canvas_width()` before any input or drawing and calls `canvas_changed()` when it changes.
- The **bottom visible screen** decides: if it is wide, the surface has the canvas width; if not, the surface is the
  640x480 one, drawn by exactly the code of before.
- Between the two: a screen with `Screen::sides()` draws at 640x480 in the middle, but its background goes on to the edges of
  the canvas ("The screens of a new game"); a scene with `Screen::framed()` has a frame
  beside it, before the star field ("The painted scenes").
- A **popup over a wide screen** is not changed: the screen stack gives it a 640x480 frame of the surface (copied out, drawn
  by the popup, copied back), so its coordinates, clip rectangles and blending stay the original's. The stack
  subtracts the frame's position from the mouse position. Frames are centred, unless the popup belongs to a point of
  the map: then the frame is moved so that the box comes to lie beside the star (`map_frame_shift`,
  `Screen::set_frame_shift`). When the picture changes size in the Remake, the open star box or fleet panel asks the
  map for the new position of the star or fleet. The box stays on the side of it where it was, left or right, above or
  below, while it does not cover it there (`MapBoxScreen::stand_on`, #2835); else it keeps one of the two, else it goes
  where it would open now.
  A frame still growing continues at the same step from the new position.
- **Backdrop**: the star field of the map, darkened, with a shadow towards the screen. It is converted to RGB with its own
  palette, so it never takes colours from the screen's 256. It fades together with the screen. Around videos, and
  without game data, the surround stays black. `ui::Backdrop` makes the picture, `app::WideStage` puts everything
  together, mouse pointer included.

## The galaxy map

`ui::MapLayout` (`ui/map_layout.hpp`) holds every position that depends on the size of the canvas (rows: [`tall-screens.md`](tall-screens.md)). With `extra` = width - 640:

- The **map window** is (22, 22) to (527 + extra, 421); the right panel moves by `extra`.
- The **frame** is continued with its own parts. A row band is cut at plain places and the gap is filled from columns next to
  the cut, so no ornament is stretched:
  - top rail: cut left and right of the centre ornament, which stays in the middle; its last two rows (22 and 23) hang into the map window and go with it (#2420);
  - button bar with the original's six buttons (the one with eight: "Two more buttons in the bar"): each becomes wider by a sixth of `extra`. The plate grows equally on both sides of the
    lettering, the ribbed lower part is tiled (a pressed button has sunk: only its own rows are cut lower, its lamps go on); ZOOM keeps its size;
  - the corners, the left border and the right panel are copied unchanged.
- The **buttons'** mouse rectangles come from the same cuts.
- **Two more buttons in the bar** (#1892, S170, `map_buttons`, on at first): from 16:9 on, on every wider window too, the bar has COLONIES, PLANETS, FLEETS, DESIGN,
  ZOOM, LEADERS, RACES, INFO, CODEX. 4:3, 16:10 and Classic keep the original's six (`ui::long_bar_fits`: at least 840 columns and nearly 16:9).
  - DESIGN does what D does, CODEX what H does; a right click explains them, the tooltip names the key. Both need the encyclopedia's switch, so that each side has as many.
  - The picture (`ui::BarParts`, `ui/map_bar.*`) is put together at run time from the player's own bar: its painted joints stand at equal
    distances. The third joint of a side is a painted one once more. A joint that moved leans a column more or less
    over its height, so they still lean more the farther they are from ZOOM. No part is stretched.
  - The metal between two joints is laid anew, so no piece is seen twice (#2422): the ribs and the slots at the top are the mean of all of the painted button, at one distance that
    fits a whole number of times between the painted ribs beside both joints; plain rows go evenly from joint to joint; the lamps of a button that is down keep their shape and stand at even distances, never closer than painted.
  - A button that is down takes its joints from the painted picture of a pressed button; its word stands seven rows lower.
  - The help areas, the marks without a mouse, the tutorial, the campaign's guide and the boxes over the map ask `MapLayout`, which knows both bars. The replay's own bar covers either.
- **The words of the bar** (#2626, Remake at every size; Classic keeps the painted picture): all nine are our own letters, stored dot by dot
  (`src/ui/src/bar_words.hpp`), as the owner chose them by their looks. Each word has one slant, taken from its plate, and stands in the middle of it. The long bar has
  eight words and the original's bar of six another set, drawn for its narrower plates; ZOOM is the same in both, upright. The words are English in every language, like the painted ones.
  - On the original's six buttons `ui::without_bar_words` lays the plates of the frame and of the six pictures of a held button plain (as the long bar does) and draws ZOOM anew;
    `ui::write_bar_words` writes the six words. On a window between 4:3 and 16:9 they are written after widening, because some are wider than the painted ones.
- **Whole galaxy view**: at the whole-galaxy scale the galaxy fills the original's window, so a wider one shows it centred
  with more space around it. The extra width pays off when zoomed in. A **wide galaxy** (16:9, 21:9 or 32:9, #432, #1430) is shown as large as the
  window allows instead (`ui::whole_scale_for`): [`large-galaxies.md`](large-galaxies.md).
- **Zoom and scroll** (new, Remake at every width; the remake's map had neither): the scales are the original's (10, 15,
  20, 30 below the whole-galaxy scale, and that one). ZOOM + / - zoom about the middle, the mouse wheel about the pointer;
  dragging on empty space (any button) and Shift with the arrow keys scroll (the arrows alone take the light from star to star, [`play-without-mouse.md`](play-without-mouse.md)) (and, as a setting, the window's edge, #437). The view never leaves the galaxy; an axis on which
  everything fits is centred. The view survives a turn end (`ui::MapCamera` in the session) and starts as the whole
  galaxy for every loaded or new game. The keys + and - do the same as the
  two buttons. Classic has the original's zoom with its frame instead ([`../re/galaxy-map.md`](../re/galaxy-map.md), "Zoom, keys and clicks").
- **Seamless zoom** (#600, setting `seamless_zoom`, off at first): any scale instead of the steps, see "Seamless zoom" below.
- With the fleet panel open the wheel, Shift with the arrow keys and dragging outside the box still move the map, so a
  destination outside the view can be reached.

At width 640 in the whole-galaxy view every pixel is the one of before (tested against the old drawing path and by the
comparison with the original's captures).

### Seamless zoom

Setting `seamless_zoom` (#600, Remake only, **off** at first). Without it nothing of this section runs. Code: `ui::MapGlide`
(`ui/map_glide.hpp`), `MapViewport::fine`, `GalaxyMapScreen::navigate_fine`, sizes `ui/map_growth.hpp`.

- **Any scale.** One notch of the wheel is 1.25 times closer or further away, about the pointer. ZOOM + / - and the keys + and - go to the
  next of the scales 3.6, 5, 7, 10, 15, 20, 30 and the whole galaxy, about the middle: the original's four are among them.
- **Glide.** The camera holds the goal (it survives a turn end as before), the glide what is shown on the way. It is a critically damped spring on the
  logarithm of the scale, one step per screen tick: one notch takes about 16 ticks (a quarter of a second, the end of it hardly visible), several add up without a jerk. The galaxy point under the
  pointer is worked out once per notch, so it does not drift; on a star it is the star itself, which then stays on its pixel. Wheel steps below one notch (touch pads) act at once, without a glide.
  Dragging and scrolling move by whole pixels, also during the glide. With "Calm pictures" the map is at its goal at once.
- **Positions** all come from `MapViewport::to_screen`: the exact value, rounded down. Two stars are never more than a pixel off their
  exact distance. The canvas has whole pixels, so towards the end of a glide far stars still move pixel by pixel, not all in the same tick.
- **Everything grows** (#905, the owner's wish after trying it). One number says how far the map has grown: 0 = the whole galaxy, 1 = the closest view
  (`ui::map_growth`, `ui/map_growth.hpp`). At 0 everything has the size it has without the setting, at 1 it is 3.2 times as large as the original's largest
  picture, in every galaxy the same (S106: strong; it was tried at 5 before, there it is 2.3 to 2.6 times). In between the size grows by the same factor for the same part of the way. Stars that lie close together grow less, each pair
  by itself (`star_limits`): in the closest view neither a star nor its name comes to lie on a neighbour. It holds for stars, black holes, fleets and monsters with their places beside the star, the
  marks of gates, and the width of the lines (wormholes, fleets, new ships sent elsewhere). A click reaches as far as the star is large.
- **Nebulae** grow with the distances, because they must cover the stars they slow down. The original has four pictures of each, which are not made in the
  ratio of its scales (kind 0: 185, 138, 87, 61 pixels wide; exact would be 185, 123, 92, 62). Taking the next larger one, as before #905, let the cloud stand
  still for a moment and then jump; now it goes evenly from the size of the whole galaxy to that of the largest picture.
- **Smooth and at parts of a pixel** (`render::SmoothPainter`). The source is the original's largest picture; near the whole galaxy the small one turns into
  it. Mixed colours become the nearest of the palette's first 192 entries, because boxes over the map change the others. Places are not rounded to pixels, so
  nothing trembles: `tests/ui/map_growth_test.cpp` measures middle and brightness over a series of 240 pictures.
- **Names and figures** are never scaled: they stay sharp. They have the original's three sizes of letters, which change at the scales 10 and 20 and fade
  during 6 ticks. The signs beside the colours keep their size, they are as small as a shape can be read.
- **Far stars** spread a little from the middle, the nearest of the three layers most (1.35 times in the closest view); they stay single pixels. Each
  goes to the nearest pixel by itself: when whole layers moved by a pixel at once, that was seen as a jerk.
- **Depth** (#1005, setting `map_depth`, on at first, S119: the owner tried it off, light and strong and chose light). Stars are in front and grow most. The
  three layers of far stars spread and follow more unlike each other the closer the map is; a few dots of the nearest one become two pixels wide.
  A nebula has to stay where it slows the ships down, so it does not take part. Two faint, somewhat larger pictures of it are its veils: one behind it that
  stays behind and one before it that runs ahead. They fade out as a fine grain, because the palette has too few dark colours for an even
  fade, they never make a pixel darker, and they are weaker than the cloud everywhere: a star beside the cloud is not inside it. Everything
  depends on the view alone, so nothing moves while the map stands, and in the whole galaxy there is no difference.
- **The last step to the whole galaxy moves nothing.** The whole galaxy is drawn as without the setting, with the original's pictures on whole pixels. Near it
  every place slides to the middle of the pixel the original gives it (`growing_place`), so the last picture on the way is the same. Only in the enlarged
  galaxies of the Remake, whose whole scale is none of the original's, a nebula changes its look a little there. Measured as the difference between two pictures
  in a row: it runs out evenly, zooming in, out and with a turn on the way.
- **Limits.** Out: the whole galaxy, drawn exactly as without the setting. In: scale 3.6, nearly three times as close as the original's closest, in every galaxy (S106; it was 5
  at first). The window at 640 columns then holds one to four stars. Beside the galaxy there may
  be as much empty space as in the whole view: otherwise a wide window would push the galaxy away from the pointer until it fills the window.
- A name moved in from the window's border slides under its star. A star slides out of the window instead of vanishing when its centre
  leaves it. The signs beside the colours keep their places beside their stars during the glide and are placed again at its end. The far stars follow the
  middle of the view.
- A click hits what is seen: it uses the viewport drawn last. A box that opens at a star or a fleet stops the glide, so the star stays beside its box.
- Switching the setting off goes to the nearest of the original's steps.

## The colonies list and the planets list

`ui::ColoniesListLayout` and `ui::PlanetsListLayout` (`ui/wide_lists.hpp`) hold every position that depends on the width,
the bands and cuts of the two background pictures and the moved help areas; `make_wide_picture` continues a picture.
The figures of the added columns are drawn by `ui/wide_columns.*` and `planets_list_screen.cpp`. More rows of
the canvas give more lines: [`tall-screens.md`](tall-screens.md).

How `extra` = width - 640 is used:

1. **Added columns first**, as many as fit. They show only what the player sees elsewhere in the game (the colony
   screen, the planet window, the same list's own texts).
2. The **rest is air** for the original's columns: longer names and building texts stay on one line, colonists stand less
   close.

| Colonies list, `extra` from | Added columns, between scientists and building |
|---|---|
| 54 | population / maximum, growth below it |
| 100 | + morale |
| 214 (854 columns, 16:9 at 1440p) | population, and what is left of food, industry, research and BC |
| 260 | + morale |
| 304 (960 columns, 1080p) | + industry lost to pollution |

| Planets list, `extra` from | Added columns, right of the size |
|---|---|
| 58 | distance to the nearest own colony, in parsecs |
| 138 | + special |
| 214 | + owner, or the guard |

- A new column is put together from an original one: its left end, plain columns, its right end. The lettering of the
  original headings is never cut or stretched. Headings of new columns are the game's small pictures (the four outputs,
  industry lost, the mask for morale) or a word of our own in the game's font, English or German.
- In the colonies list the box with the output pictures grows with the canvas, so many pictures stand less close; the
  map, the empire's figures and RETURN keep their size at the right. The seven sort buttons keep their size and spread
  over the bar; with 212 columns or more the Remake's four further ones stand in the same row (#436). In the planets list the scroll bar and the whole right panel move.
- Where the outputs have columns, the sort buttons for food, industry, research and BC go by the number in the column, what is left after the
  upkeep (#2208). In a narrow window of the Remake and in Classic they go by the whole output, as in the original.
- With a column for the special and the owner, these no longer stand under the planet's name. The overlays L1, L2 and L3
  are not drawn while the same figure has a column.
- Clicks, carrying colonists, the wheel, keys, help, tooltips and the stars of the small maps use the same layout.
  The warning box and the planet window stand in the middle.
- Months left are not a column: the building column already says them.
- The text of a colony without farming takes two lines in the German original and starts higher for that. Where a
  wider list holds it in one line, it stands where a one-line text does.

## The fleets screen

`ui::FleetsLayout` (`ui/wide_fleets.hpp`) holds the number of columns, every position, the cuts of the picture and the
moved help areas. The extra width goes to the grid of ships:

| Canvas | Ships in a row | Ships seen at once |
|---|---|---|
| 640 | 4 | 20 |
| 854 (16:9 at 1440p) | 7 | 35 |
| 960 (1080p) | 9 | 45 |
| 1120 | 11 | 55 |
| 1280 | 14 | 70 |

- The new cells are copies of the picture's own cells. What is left over (less than one cell) stands in equal parts left
  and right of the grid as the metal plate of the same picture.
- The map, the line below it, the data panel, ALL and LEADERS keep their size and place. RELOCATE, Support and Combat
  stand in the middle below the grid, SCRAP, RETURN and the scroll bar at the right. The gaps between them are filled
  with the plate, begun at another column each time so that its repetition is not seen.
- A ship row counts as many ships as the grid has columns: scroll steps, the thumb, marking by dragging, clicks, help
  areas, the pointer and the line of figures (overlay L4) all ask the layout. When the canvas width changes, the ship at
  the top left stays in the top row. More rows of the canvas give more rows of ships ([`tall-screens.md`](tall-screens.md)).

## The leaders screen

`ui::LeadersLayout` (`ui/wide_leaders.hpp`). The extra width is shared: the rows of the leaders get at least 60 columns,
the right half the rest in steps of 62, the width of a ship cell; what is left over goes to the rows too. In the right half the star
map and the list of posts come first, the card last (#469).

| Canvas | Width of a leader's text | Star map | List of posts | Card | Ships in a row (without the card) |
|---|---|---|---|---|---|
| 640 | 204 | 318 | - | - | 5 |
| 854 (16:9 at 1440p) | 294 | 442 | 122, two lines a post | - | 7 |
| 960 (1080p) | 276 | 566 | 246 | - | 9 |
| 1148 (21:9 at 1440p) | 278 | 504 | 184, two lines a post | 246 | 8 (12) |
| 1280 | 286 | 628 | 308 | 246 | 10 (14) |

The list stands there from 824 columns on, the card from 1134. The boxes of both are painted into the widened background from the
frame of the original's own boxes, corner by corner, the plain part repeated.

- The wider rows give air, not more text: at 640 columns no skill is cut either. Measured for all 54 skills at all six
  levels in five languages: at least 4 pixels stay free between name and value (German), 22 or more in the others. The
  portraits keep their place, the tab of the ship officers moves to the new end of the rows.
- The **system display** keeps its size: at the left beside the posts, without them in the middle of a wider box with more of its
  own stars. It is drawn in a 640x480 frame as a popup is.
- The **star map** reaches over the whole box on both pages: the stars go farther apart from left to right, markers and icons keep their
  size. Distances from left to right look longer than they are; a leader's travel time does not depend on them.
- **Names on the map** (colony page, setting `leaders_map_names`, key N): the stars with an own colony, with "(leader)" or "(leader, turns)". The rule
  is `place_map_names` (`ui/map_names.hpp`): a name stands beside, above or below its star at one of 20 places and never touches another
  name, a star, the box around an own star, a fleet icon or the edge, and never stands close beside another own star, where it would seem to name that one. First every star gets its bare name, those with a leader first; a single
  name in the way moves aside if it can. A star with a leader (there or on the way) that still has no name gets one farther
  away (up to 42 columns) with a thin line to the star; the line crosses no other star, icon or name. If that fails too,
  names of stars without a leader give way (#524). Then the leaders' names are added where there is still room. A name
  without room is left out: the pointer on the star or the list of posts tells it. The places are worked out when something changes, not at every drawing.
- **List of posts** (colony page): the own colonies' stars, first those with a leader there, then those with one on the way, then the free ones,
  each group by name. The pointer on a row boxes its star on the map, a click does what a click on the star or its name does. More
  posts than rows: the ship page's scroll bar, the wheel, `+` and `-`.
- **Card** (both pages, setting `leaders_card`, key K): portrait, post, arrival, price, upkeep and every skill with a sentence of our own on what it gives. It
  shows the leader under the pointer, else the selected one, the one the pointer was on last, the one of the shown star, the first one. The
  sentences (`ui/leader_words.*`) take their numbers from the rules that use the skill, which differ from the printed value for a few
  skills ([`../re/leaders.md`](../re/leaders.md) section 9); a skill that works at a post only says so while the leader has none.
  For a leader on offer the technologies stand above the skills, the new ones first (#704, #1009, setting `leaders_gifts`, [`comfort-features.md`](comfort-features.md)).
- HIRE, POOL and DISMISS stay together, because the original covers them with one picture while a leader is hired.
  RETURN stands at the right; the same picture's empty line fills the gap between them.

## The build screen

`ui::BuildLayout` (`ui/wide_build.hpp`) holds the three widths, the places of the rows of both lists, the cuts of the
frame and the moved help areas. The extra width is shared by the three panels:

| Canvas | Building list | Middle panel (description) | Ship list |
|---|---|---|---|
| 640 | 171 | 248 | 138 |
| 854 (16:9 at 1440p) | + 160 | + 26 | + 28 |
| 960 (1080p) | + 189 | + 88 | + 43 |
| 1120 | + 234 | + 180 | + 66 |
| 1280 | + 279 | + 273 | + 88 |

- **Long building lists stand in two columns.** The original puts all names below each other: from 24 names on the rows
  move together and the font shrinks, down to rows of 10 pixels. From 830 columns on such a list is split in half, so up to
  46 names keep the full pitch of 19. The alphabet goes down the first column and on in the second. A shorter list keeps
  its one column.
- **Font of a list** (`build_list_style`): the original goes by the number of rows alone and then takes the next smaller
  font for the whole list while one name is too wide. On a wide canvas the largest font is taken that fits the pitch and
  the width; one pixel between the letters instead of two is tried before a smaller font. The whole list still has one
  font. With every building on the list, English and German names stand in the largest font from 854 and 1120 columns on.
- **Middle panel**: the item's picture keeps its size, the panel with name and cost, the description, the title and the
  queue get wider together. The design data of a ship keep their size at the left.
- **Ship list and buttons**: the buttons keep their size and stand in the middle of a wider plate, whose gaps are filled
  with plain parts of the same plate. The metal between the border and the outer buttons is continued with its own columns.
- **Frame**: the panels are holes in the picture, so only the rails above and below them and the lines of the queue are
  continued (`make_wide_build_frame`). The holes stay holes.
- **Landscape**: the colony screen's own, the same picture continued sideways (see "The landscape" below; one shared
  function, `wide_colony_backdrop`, whose last pictures are kept), with the roads and buildings as there (the cut-off ends
  of the outermost ones included). Its middle stays behind the middle panel as in the original, so the colony stands where it
  did. The two screens show the same place and look the same.
- **Popups** (both refit boxes, questions, notices) stand over the middle panel as in the original (`box_shift`), so the
  lists beside them stay readable; a box over a refit box stands where that one stands. Their 640x480 frame is moved like
  that of the star box, and anew when the window changes its size (`set_frame_place`, #2574).

More rows of the canvas make the lists and the description higher ([`tall-screens.md`](tall-screens.md), "What step 6 built").

## The colony screen

`ui::ColonyPlaces` (`ui/wide_colony.hpp`) holds how much wider the groups of the panel are, by how much every other part
moves, the cuts of the frame and the moved help areas. The pictures are loaded for 640 columns; the screen moves them to their places
(`place_colony_art`) when the canvas or the colony changes, so drawing, clicks, carried colonists and hover read the same positions.

The panel reaches over the whole canvas. How its groups share the extra columns, and how many icons stand in a row before
they are squeezed:

| Canvas | Planets of the star | Production (icons) | Colonists (icons) | Item in production |
|---|---|---|---|---|
| 640 | 82 | 167 (8) | 190 (6) | 112 |
| 854 (16:9 at 1440p) | + 26 | + 75 (12) | + 113 (10) | as at 640 |
| 960 (1080p) | + 40 | + 112 (13) | + 168 (11) | as at 640 |
| 1066 | + 53 | + 149 (15) | + 224 (13) | as at 640 |
| 1280 | + 56 | + 233 (20) | + 351 (18) | as at 640 |

- The **colony** with its roads, plants, buildings and satellites stands in the middle, as large as in the original. The garrison
  stands at the left edge (more units one by one before a number takes their place), the officer, LEADERS and RETURN at
  the right edge, the button for idle colonists below the colonists.
- **Frame**: the rails and the lines are continued where they have one shade for a while, so no step is seen.
- **Boxes** stand in the middle, the garrison box above the garrison, also after another size of the window (#2574). The box with the colonies is a wide screen itself:
  it keeps its size, but the colonists hang at the pointer on the whole canvas.
- **Ends of roads and buildings**: the pictures of the outermost corners and of the cells (0, 5) and (5, 0) are cut off at the
  original's edges. The missing end is taken from the picture of the same road or building one place further along
  (`colony_edge_roads`, `colony_edge_cells`).
- **More rows** of the canvas are sky between the panel and the landscape ([`tall-screens.md`](tall-screens.md), "What step 6 built").

### The landscape

Each kind of planet has three pictures of 640 columns, seen here in full colours. `continue_landscape`
(`ui/wide_landscape.hpp`) makes one picture of 1520 columns from them at run time, and every canvas shows its middle. The
colony screen and the build screen take it from `wide_colony_backdrop`, which keeps the last pictures. It is made in 22 to 36 ms on
a release build:

1. At both sides the **same picture goes on, moved sideways** by 440 to 584 columns. A place keeps its row, so distance, size
   and light stay right.
2. The copies are joined **along the winding cut** on which the two differ least, searched in the columns both have (80 to 200,
   from the sky to the bottom edge). Of all steps the one with the best cut is taken; a longer one is preferred,
   so that a landmark comes back as far away as possible.
3. The copy **takes over the shade** of the ground at the cut and finds back to its own within 128 columns. Where the two sides
   are different things (water and rock), it does not. Only colours of the picture itself are used.

The sky stays a hole; the stars behind it begin again every 640 columns. Nothing is stretched, blurred or stored, and changing the size of
the window changes no hill. The original's pixels stay except in those outer columns where a copy begins before the edge.

Tried with several planets, looked at in full size and not taken:

| Way | Why not |
|---|---|
| ground that fades into darkness | a small picture in a black frame; the steps of the 256 colours are seen |
| mirror image | the axis is plain to see in full colours |
| the copy turned around, with the same search | the best cut is always the mirror's axis |
| another picture of the same kind of planet | other ground, other sea level, other colours: an island in foreign land |

4. What is clearly **brighter than its rows** (a hill in the light) is darkened in the copies, from 48 columns behind the cut on, to a
   little above the light of the rows. So a bare planet's landmark stands out once, in the original's picture, and the copy is a
   dark hill among others.

## The battle screen

`ui/wide_tactical.hpp`: `TacticalCamera` decides which part of the battlefield is shown, `TacticalPanelPlaces` where the parts of the
panel stand. Cells stay 20 pixels, so columns are added; the field has 81 of them (rows: [`tall-screens.md`](tall-screens.md), "What step 7 built"):

| Canvas | Whole cells in a row | Pixels of a cut cell at the right |
|---|---|---|
| 640 | 32 | 0 |
| 704 | 35 | 4 |
| 854 (16:9 at 1440p) | 42 | 14 |
| 960 (1080p) | 48 | 0 |
| 1066 | 53 | 6 |
| 1280 | 64 | 0 |
| 1620 (only at a chosen picture size) | 81: the whole field | 0 |

Two fleets in open space start 30 cells apart, so from 854 columns on both are in sight; a planet and its base stand up to 45 cells from the
attacker and need 1066 or more. A cell that is cut at the right edge is drawn, with ships, missiles
and fighters (#2568), and takes clicks, but a ship there does not count as seen.

### The battle's view and the screen's view

The original's view of 32 x 18 cells is part of the battle's state, and rules read it (a shot at a ship outside of it moves the view, which
fills the grid of legal cells again; [`../re/tactical-ai.md`](../re/tactical-ai.md) section 10). Therefore:

- **The battle keeps its own view**, at every size, with the original's 32 x 18 cells. The simulation does not know how wide the window
  is, so a battle ends the same way in every window.
- The **screen has a view of its own**, `TacticalCamera::corner`. Drawing, the pointer's box, clicks, ship and stack hits, scrolling,
  animations and the radar's frame all read it, through `TacticalSetup::view_x`, `view_y` and `shift` (the way from the one view to
  the other in pixels: an animation is planned in the battle's view and moved by it when it is drawn). At 640 columns it is the battle's view.
- **It moves only when it must.** When the battle moves its view to show something (the ship whose turn it is, a target, a ship that
  breaks up), the screen looks whether that stands whole in its own columns. If so, nothing moves. If not, it goes there: the
  ship stands at least 8 cells from the edge, and of these places the one with the most ships in sight is taken. The original puts the ship in
  the middle. The pictures of a running animation are recorded for one size of the window; at another one they are fitted to it when they are drawn (`TacticalCamera::fit`, #1556).
- **Rows:** with 480 rows the view still jumps up and down as in the original; with more they follow the same rules as the columns.
- A ship that turns and a stack that flies only in the added columns are shown too. In the original they jump to their new place, because
  nobody sees them; the events say so (`visible`) and the camera corrects it for the wider view.
- **Scrolling**: the pointer at the left and right edge of the window, at the original's pace, until the last of the 81 columns. The
  battle's view goes along only as far as needed to stay inside. A click on the radar puts that place in the middle.
- **Background**: the three layers repeat every 640 columns as in the original. They move with the screen's view.

### The panel

With tiles (next section) only its two ends, the buttons and the small map are used. There the open options panel lies over a part of the small map: its plate takes the clicks without a sound, also while it slides, and nothing under it is
explained (#2569). Without them the panel is drawn as in the original and cut at two plain places. The ship, its portrait and the list of weapons stand at the left edge,
the buttons in the middle, the systems (or the ship under the pointer) and the radar at the right edge. Between them the plate around the
buttons goes on: brushed metal of the plain pixels beside the buttons in the same row. The radar frames the cells in sight.

**The outer edge** (Remake at every size, #2616): the original's panel has a black line along its top and black corners outside of its round
frame, painted into its picture. In the Remake the battlefield goes on there, with everything on it. `draw_behind_panel_edge` lets the battle
be drawn on a picture that is five rows higher, moves the panel up over it and keeps what is under the panel's outer black pixels, so nothing
that draws the battle knows of it. The pointer has the battlefield's shape there; clicks went to the battlefield there before, as in the
original. Classic is drawn as before.

Tried, looked at in full size and not taken:

| Way | Why not |
|---|---|
| the whole panel in the middle, metal at both sides | two empty plates at the edges, where the eye looks for something |
| a wider list of weapons | eight short lines in a black box of up to 790 columns |

### The panel's tiles

Issues #468, #891, #1015, decision S120. On a wide window the panel shows the own ship at the left edge, the ship under the pointer at the right one and
the buttons with the small map between them: a mirror, so both ships are read in the same way. Each side is a row of tiles; a tile has one or more tabs in the blue of the
original's WEAPONS and SPECIALS. In Classic, at 640 columns, below 658 and with `battle_tiles` switched off the panel is that of the section above.

**Which tiles.** The player's two lists (`battle_panel_own`, `battle_panel_target`, page "Tiles of the battle panel" of the options) say what is wanted: every content is a tile of its
own, a tab of the next tile towards the edge, or hidden. `plan_battle_tiles` (`ui/battle_tiles.hpp`) says what the picture has room for. It knows only the width in columns: no
window, no language, no font.

1. A side gets narrower step by step: its innermost tile becomes a tab of the one before it, until one is left; then the weapons lose their numbers; then the tabs that
   were tiles go, the innermost first. The target's side may lose its last tile, too.
2. Both sides take turns, the own one first. The first state that fits is taken, so a wider window never takes a tile away.
3. What is left goes to the tabs the player chose, then to INITIATIVE, then to wider tiles, a column each in turn up to their largest width; the rest is metal, half of it on
   each side of buttons and small map.
4. INITIATIVE as a tile of its own is the last wish: it needs 124 free columns. Before that it is the last tab of the weapons, from the width on where no wider window takes it away.

As it comes (H ship, A and W weapons with and without numbers, C crew, S special systems, Y systems, I initiative; `/` = tabs of one tile):

| From column | Own side | Target's side | Known size in this range |
|---|---|---|---|
| 658 | H, W/Y | H | 768 |
| 810 | H, W/C/Y | Y, H | |
| 822 | H, W/C/S | Y/W/C, H | |
| 844 | H, W/C/S/Y | Y/W/C, H | 854 |
| 960 | H, A/C/S/Y | Y/W/C, H | 960, 1024, 1066 |
| 1112 | H, A/C/S/Y | W/C, Y, H | |
| 1138 | H, A/C/S/Y/I | W/C, Y, H | 1148 |
| 1268 | H, A/I, C/S/Y | W/C, Y, H | 1280 |
| 1400 | H, A/I, C/S/Y | C, W, Y, H | |
| 1532 | H, A/I, C/Y, S | C, W, Y, H | |
| 1656 | H, A, C/Y, S, I | C, W, Y, H | 1720, 2560 |

| Tile | Least columns | Most |
|---|---|---|
| ship | 96 | 96 |
| weapons with numbers; with five tabs | 296; 322 | 340 |
| weapons without; with four tabs | 158; 179 | 200, with three tabs and more 230 |
| crew | 126 | 170, the target's 150 |
| special systems | 150 | 190 |
| systems, own and target's | 126, 146 | 170, 180 |
| initiative | 118 | 140 |

960 columns (a 1920x1080 screen) are used to the last one: a tile that needs one column more loses the numbers there.

- **Tabs:** a click or a key (`key_battle_tab_own` N, `key_battle_tab_target` Shift + N: the next content of that side that is not seen) opens one. The tab opened last wins wherever
  tiles join or part. The choice lasts for the battle. Where the strip is too short the closed tabs have short words. The letters are our own (`ui/battle_letters.hpp`), in
  both languages; the original has painted words for two tabs only.
- **The target stays** while the pointer is on the panel, so that its tabs can be used: the ship the pointer was on last, as long as the same ship has its turn. The original shows none there.
- **No target** and a cloaked enemy ship look the same: "No target", also when it hides after the pointer was on it. With `battle_hide_cloaked` off its picture and name are shown, as in the original; the other tiles say "Cloaked". A stack of missiles or fighters stands in the place of the ship's picture.
- **The speed left** stands in the lower right corner of the own ship's picture ("left/most"), whichever tab is open; its word at the left only where it covers nothing of the ship and its shields. What cannot move has the original's red word there instead. With signs beside the colours that corner has the sign of the empire, and the speed stands in the left one.
- **Too long:** the name is cut and gets "...", the count, arc or number behind it never (`shortened_line`); a ship's name is squeezed and made smaller first. Damage too long for its column is written in thousands ("20k-50k").
- **Numbers:** `TacticalBattle::shot_forecast` counts all 100 throws with the functions the shot itself uses (`Combat::beam_aim`,
  `beam_roll`, `beam_damage`), so it cannot drift from the rules and draws no random number. Damage is for the target's distance,
  before its shields and what reflects or absorbs; without a target for distance 0. A shot that goes round the ship counts all
  four sides, three shots of auto fire count in the volley. The chance stands only at a foreign target the slot reaches (arc,
  distance, legal). Missiles, torpedoes and bombs have no chance; missiles show the damage at the start (two kinds lose some on
  the way). Fighters and devices show nothing. 
- **A click in the list of ships** gives that ship the turn. With ship initiative the order is fixed: a notice says so (#1154).
- **Cloaked enemy ships** are left out of every window, whatever `battle_hide_cloaked` says; the list of ships has only the viewer's. When such a ship has its turn, the own side's tiles say "Cloaked"; its name,
  picture and speed are left out as well with `battle_hide_cloaked`, also in the panel without tiles (`hide_battle_turn`, #1154). The dot on the radar stays, as in the original (#470).
- **Look:** edges and rows are the columns of the original's systems window, its plain column repeated; the colours of the tabs are those of the original's two painted tabs.
- **Wider than the field:** the field has 81 cells, 1620 columns. On a wider canvas (up to 2560) it stands in the middle between two dotted lines, with stars beside it, and the panel goes on to both edges. A canvas higher than its 68 rows does the same ([`tall-screens.md`](tall-screens.md) "Step 10").

**While something is chosen.** The ship under the pointer stays in the target's tiles while BOARD or SCAN is lit, as its marines decide whom to board; no weapon line is lit for it then, and a
hidden ship is not told of (#1124). The lists of ships still to move and of special systems scroll with the wheel where they have more than eight entries: the last line says how many
follow, the first one how many stand above (#1125, #1126). With the next ship's turn both begin at the top again.

**The picture on the page (#1099).** Below the two lists the page shows the panel as a battle would draw it now: `BattlePanelPreview` (`ui/battle_panel_preview.hpp`) draws an
invented battle with `draw_battle_tiles` at the width the game's window gives a battle, and makes it smaller (every small pixel is the mean of those it stands for, in the
nearest colour of the page's palette). It is drawn anew when a list or the window changes. An orange frame marks a tab that would be a tile if there were room, in the colour of its
"own tile !" in the list; a light frame marks the tile and tab of the line under the pointer. Below 658 columns there are no tiles and no picture, and the page is the one without it.

## The landing scene and the ground combat

`ui::ScenePlaces` (`ui/wide_scenes.hpp`). Both stand on the colony screen's landscape, continued as there (`wide_colony_backdrop`), so the
colony screen that follows a landing shows the same hills. More rows of the canvas are sky ([`tall-screens.md`](tall-screens.md), "What step 6 built").

- **Landing**: the landers come down in the middle, where they do in the original, with the title above them. The planet's facts stand at the
  left edge of the window. The prompt for the star's name stands in the middle; it is drawn in a 640x480 frame as a popup is.
- **Ground combat**: the attackers stand at the left edge of the window, the defenders at the right edge, each with its own summary box
  above it. The colony's buildings and the title stand in the middle, the cut-off ends of the two outermost buildings included.
- The model of the fight (`GroundModel`) does not know how wide the window is: every soldier walks, fires and falls in the same pass at every width, and
  the defenders are drawn `extra` columns further to the right. New troops so come in at the edges of the window. With the armies in the middle they
  would appear out of nothing on open ground.
- **Shots** go over the longer way in the same five passes, so they fly faster. The part of a shot that is seen keeps its length.
  The original draws no level beam; with more columns parts of a shot are level more often, so there they are drawn.

## The ship design screen

`ui::DesignPlaces` (`ui/wide_design.hpp`). The name field, the ship's picture, the list of sizes and the count buttons keep their place; both
text panels become wider by half of `extra` each.

| Canvas | Weapon names | Each column of figures | Cost and space of all weapons of a row | Modifications |
|---|---|---|---|---|
| 640 | 155 | 48 to 62 | - | 161 |
| 704 | + 19 | + 6 | - | + 21 |
| 854 (16:9 at 1440p) | + 6 | + 1 | 97 each | + 10 |
| 960 (1080p) | + 38 | + 8 | 104 each | + 42 |
| 1280 | + 134 | + 29 | 125 each | + 140 |

- **Two added columns** from 840 columns on: what all weapons of a row cost and how much room they take. The original shows one weapon, rounded, so the sum
  of a stack could not be told from the list. The headings are our own words, English or German.
- The descriptions of the special systems get the width that is left: the longest one (French, 496 pixels) is cut at 640 columns and
  fits from 854 on. Modifications that the original cuts at both ends are seen in full.
- The small texts of the panels stand with the font's normal distance between the letters instead of the narrow one.
- **Bottom row**: cost and free space stand in wider plates at the left, the three buttons at the right edge with more room between them.
- **Background** (`make_wide_design_background`): the rails, the plate of the title and the panels are continued with their own columns. Beside the
  lettering of the title and between the buttons, where no column is plain, the gap is filled with bare metal of the same plate, row by row
  from another column. In the bottom row it goes from the upper edge to the rail, because the rows right below the plates show their lower edge (#2992).
- The boxes for shield, computer, weapon and special system, the warning and the notice stand in the middle in their own size (`in_middle`); the
  whole screen behind them is darkened. The window with the turning picture (#2990) uses the room right of them, see
  [`ui-screens.md`](ui-screens.md).

## The information screen and the race report

**CODEX beside RETURN** (#2480, S196, S197, `ui/info_codex.*`, Remake, while the encyclopedia is on): in every window. It does what H does; a right click
explains it, the tooltip names the key. The frame of RETURN reaches 74 columns farther to the left and holds its plate a second time, out of the player's own picture. Between the two plates
its pipes run through without a joint: the 31 plain columns between RETURN's joints are repeated there (owner's mockup), and the picture of RETURN held down leaves them alone. RETURN keeps the rim
at its left side, so both plates have the same one (#2622). The word is in our own letters,
drawn after the measures of RETURN's: 9 rows high, a letter every 9 columns, uprights of two and a half columns, level strokes of little more than one row.
Below 700 columns (4:3) the row of the history's four buttons would end below it (253 columns, 228 are free), so they stand in two rows there, and MORE of the race statistics moves three columns
to the left (`graph_button_at`, `more_button_at`). Classic, and the Remake without the encyclopedia, have them where the original has them. The button has no setting of its own.

**Held down** (#2621, Remake, every window, also without CODEX): RETURN and CODEX look pressed as RETURN of the leaders screen does. The plate goes one dot to the right and down, its upper
edge gets dark, and the word is orange (`pressed_plate`, made of the finished frame at run time). The original has a picture for RETURN held down, but it is the same as the released one, so nothing
is seen in Classic. A mod's own picture that shows something is used as it is (`shows_press`).

`ui/wide_info.hpp`: `TechnologyPlaces` for the technology lists, which both screens have, and `InfoPlaces` for the other pages. The plates at the
left (page buttons, finances; portrait and relations) keep their size, the green field becomes wider, RETURN stays at its right end. The pipes of the
frame are continued between their clamps (`make_wide_info_background`).

| Page | 640 | 854 (16:9 at 1440p) | 960 (1080p) | 1280 |
|---|---|---|---|---|
| Graph | 350 columns for the years shown | 564 | 670 | 990 |
| Technology lists, pages of the original side by side | 1 | 2 | 2 | 3 |
| Race statistics, empires at once | 4 | 6 | 6 | 8 |
| Turn summary, width of a message | 345 | 559 | 665 | 985 |
| Reference, width of a topic's text | 381 | 595 | 640 | 640 |
| Reference, width of an entry's text | 186 | 347 | 446 | 640 |

- **Technology lists**: the groups keep the pages of the original's layout; a page of the screen shows two or three of them side by side, as many as the
  longest tab needs. With a single page the description gets two thirds of the new columns instead. The picture keeps its size and
  stands in the middle of its box.
- **Race statistics**: more cards in a row, so from 1032 columns on all eight are seen and MORE is gone (with more than eight empires it stays). The order is the original's, row by row.
- **Turn summary**: the messages are broken into lines for the width, so more of them fit on a page.
- **Reference**: lines of a text get at most 640 pixels, longer ones are hard to read; such a text stands in the middle. A category with more than
  one page of entries shows them in two columns from 1060 on; else the list gets up to 60 pixels, so that no entry is squeezed.
- **Graph**: the same years as in the original over a longer axis.
- When the width changes, the technology lists show the page with the chosen entry; the other lists begin with their first page.

## The race relations

`ui::RacesPlaces` (`ui/wide_races.hpp`). The portraits with their mood bars stay at the two outer edges in their size. The plates between them become
wider by half of `extra` each: long lines of a treaty are not squeezed, and more spies stand side by side (6 at 640 columns before their pictures
overlap, 10 at 854, 12 at 960, 18 at 1280). The three spy mode buttons stand at the left, in the middle and at the right of their plate, the four buttons at the
bottom right stay together, RETURN stands at the right end; between them the plate above goes on.

## The main menu

The original's painting stands **whole in the middle** (#438, decided 2026-12-23), our own space goes on beside it, the frame goes round the canvas and the
monitor with the menu stands at the right edge, where its arm is fixed. `ui/menu_space.hpp`; e = canvas width - 640, m = e / 2:

| Part, from the back | From | Place |
|---|---|---|
| stars, nebula | own generator, colours measured at both edges of the player's painting at run time | beside the painting |
| planet, moon | own generator; radius min(74, 0.36 m), none below m = 48 | left of the painting |
| painting | columns 42-598; rows hidden by brackets and device show their neighbours | x + m |
| the station's long arm | its own columns 562-579, up and down again, to the right edge | the monitor hides its end; seen from about 1070 columns on and in the opening |
| frame: rails, sides, corner brackets | as on the screens of a new game | the edges of the canvas |
| device at the bottom | the painting | x + m |
| monitor | what the opening's picture shows other than the bare painting, with enclosed equal pixels, rows above 400; 69 rows higher for nine buttons ([`menus.md`](menus.md)) | x + e |
| buttons, version text, help areas | `MainMenuPlaces::menu_x()` | x + e |
| credits | `MainMenuPlaces::credits_x()`; how they come and go: below | x + m |

- **Generator:** whole numbers only (16.16) and a fixed start number, so the picture is the same every time and on every platform. The sky is addressed by the
  distance from the painting: a wider window shows more of the same one. It is computed once a run for 1280 columns on another thread, while the
  videos run; the 8-bit canvas gets the nearest colours the painting uses. Each width then only puts the parts together. A release build takes about 125 ms for the space (one core, 2026-12-23) and 4 to 12 ms for each new width.
- **The join** (#1846): grain and light must go on over it, or one sees an upright line. Three things do that. The small stars come in squares of 5 x 5 pixels, taken as
  differences to the painting's own black space or nebula at about the same height, so a star keeps its neighbours; single pixels drawn by lot were as many as the painting's but
  1.4 to 1.8 times as rough. The nebula has flat colours, as the painted one: its squares only
  make the colour that is there a little lighter or darker, or put a star on it. Every streak that reaches the edge goes on in its direction:
  the colours of the edge are read per row along the streak, and lose their details from 10 to 60 columns away. A test compares brightness and grain
  in 14 columns on both sides.
- **Scale:** the menu and its load list fill the whole height (`Screen::fills_height()`): 854x480 at 1920x1080, 768x480 at 1920x1200, a whole number
  where one fits exactly (2560x1440). The painted scenes do the same; every other screen keeps its scale. The scale follows the visible screen, so it changes while the fade
  is black; with fades switched off the jump is seen. The pointer keeps its place in the window.
- **Credits (#530), Remake only, at every size:** the original draws them only in the rows 298 to 422, so its lines are cut in empty
  space above the frame (row 445) and its device (row 432). The Remake lets each line rise from behind both: what the frame covers is
  found per column in the picture itself (three rows of grey metal, in at least five columns beside each other: a few stars close together are grey, too, and
  cut holes into the letters, #1848), so it holds for every width; the first line starts hidden at row 450. In
  the upper 28 rows a line fades into the picture. Pace and cycle are the original's. `MainMenuState::credits_behind`; Classic never sets it.
- The **load list** stands in the middle over the same picture.
- **Another painting** (a mod): `is_known_menu_painting` compares a hash of picture and colours; all editions we know have the same archive. An unknown one
  gets the plain wide layout, `make_wide_menu_painting` (`ui/wide_paintings.hpp`): title and ships at the left edge, station and
  monitor at the right one, cut along a fixed way through black space (`menu_painting_cut`), the space between filled with squares of 12 pixels
  from a piece of the painting that holds nothing but stars.
- 640 columns and Classic: the original's picture, neither function is called.

## The screens of a new game

Options, race, custom race, ruler's name, banner, additional picks, the Rules window and the multi-player screens stand on the same frame of pipes round a
green grid. `ui::FrameSides` (`ui/frame_sides.hpp`) gives the 640x480 screen the part of the wide background that lies behind
it to draw on, and puts the rest around it. More rows: [`tall-screens.md`](tall-screens.md) "What step 2 built". So texts, clicks, hover and help have the places of before. `make_wide_pipe_frame`
moves the corners to the edges of the canvas, continues the rails with their own ribs and the grid with its own lines (42 columns
from one bright line to the next, without a step). From row 432 down the device's cables stand above the rails, so in
these rows the new columns take the same grid lines from the one period left of the cables. The contents are not spread:
they are panels and lists of a fixed size.

**The Rules window of the Remake** (#1448) is the exception: it draws on the whole canvas (`wide()`), because its list is longer than any window. The presets stand at the left edge, the list goes on to
the right one with its scroll bar there, and from 942 columns on (`kRulesTwoColumns`) it has two columns of at least 320 pixels, so nearly every name fits. The reading order goes down the first column, then
the second one. A heading that would end the first column stands on top of the second. Left and Right lead to the entry beside the marked one; from the first column Left goes on to the presets (#1687). All four buttons stand
in the middle 640 columns, as in the Galaxy window (#1690). The box of a guide lies over the lower end of the list at the right; the scroll bar, the line at the bottom, the presets and the first column stay in sight. At 640 columns nothing changes, and Classic keeps its 640 in the middle.
**The Galaxy window** (#2464) does the same: the names stand at the left edge, the values with their arrows at the right one, dots lead from one to the other, and the text below is as wide as the rows.

## The score screen and the hall of fame

`ui::ScorePlaces`. Both statues stay at the edges of the canvas, and the field between them becomes wider (`make_wide_score_background`). The title's plate
grows at both sides of the lettering; its new columns show the metal of the strip below it.

- **Score**: the rows grow by up to 200 columns and stand in the middle; longer rows of dots are hard to follow. Boxes stand in the middle.
- **Hall of fame**: the columns of the table share the new width (leader 45 %, race 20 %, difficulty 20 %, points the rest), so in the other languages
  long words need no smaller font.

More rows than 480: [`tall-screens.md`](tall-screens.md) "What step 8 built".

## The painted scenes

Council, audience (also the answer of a second human), news studio and the invaders' room. Remake only.

**Height (#617, decision S74):** the painting is enlarged with its own proportions until it reaches the top and the bottom of the window
(`Screen::fills_height()`, as the main menu): by 2.25 instead of 2 at 1920x1080, 4.5 instead of 4 at 3840x2160; nothing changes
where the other screens have 480 rows too (2560x1440, 1280x720). It always has 480 rows, so texts, heads, banners, clicks and help keep their places.
Nothing is repeated above or below; only a window higher than 4:3 has rows left there, with the star field.

**Way in and out:** the scale changes with the screen, so it has to happen while the picture is black. Audience, answer and news fade out as in the
original; what follows stands there at once (the map after the news fades in). Council and invaders' room open and close with a hard cut in the original: where
the scale can differ (always with a picture size of the player's own, #1117), and only there, the Remake lets the old picture fade out first (0.3 s, `ScreenStack::set_scene_fades`). With fades switched off
the jump is seen together with the change of the picture. Boxes over a scene change no scale.

**Sides (#618, decision S115):** the painting stands in a frame before the calm, darkened star field that surrounds the other screens: at both sides, from the top
to the bottom of the window, the left rail of the galaxy map's frame, at the right mirrored (`Screen::framed`, `ui::Backdrop`). All scenes have the same frame. The rail
has its ornament once, in the middle; above and below it plain rows of the rail go to and fro, so there is no step (`ui::rail_row`). Frame and stars have the
colours of the map, so flickering light and colour changes of a painting leave them calm; they fade in and out together with the scene, as nothing bright may stay beside a
black picture. Where less room than a rail is left (22 columns), it is cut at the outside. Until then the painting's mirror image stood there.

**A picture of the player's own** (#904, #1021): each of these scenes can stand in a painting the player puts into a folder, in true colours over the whole window, 32:9 included.
It needs no wider canvas: [`own-pictures.md`](own-pictures.md).

Looked at in full size at 854 and 1280 columns and not taken:

| Way | Why not |
|---|---|
| council, audience, news: the landscapes' way (the same picture moved, joined by the cut of least difference) | a second throne, ambassador or news desk in full light |
| council, audience, news: mirror image in full light | the same on a very wide canvas |
| all scenes: mirror image that gets dark after 240 pixels (built until #618) | pillars, screens and claws are seen twice; it looks like a fault |
| all scenes: the room goes on, computed from pieces of the painting (#618, only tried) | good for council, audience and news, but much code for rooms that look invented at the joints; the owner chose the frame |
| dark metal instead of the star field at the sides (#618, only tried) | looks like a wall of boxes and is less calm than the stars |
| council, audience, news: the last column carried on into darkness | stripes |
| main menu: mirror image | a second title in mirror writing |
| main menu: the painting in a second, wider frame | the arm of the monitor ends in nothing |
| main menu: painting cut in two, monitor kept on the station | the way before #438: space made of repeated squares, most of the station hidden |
| main menu: station and monitor at the right edge | invented nebula behind the arm, an empty middle at 21:9 |
| hall of fame: mirror image | two windows side by side |

## Tools

`--snap`, `--snap-at` and `--input-script` work at 640x480 unless `--canvas-width` is given ([`../tools/input-script.md`](../tools/input-script.md)):

- `--canvas-width N` (even, 640 or more; not with `--classic`) fixes the canvas width. Snapshots are then N x 480 pictures of
  the canvas including the backdrop; script positions are pixels of that picture. Screens end at 1280 columns, the map at any width.
- `--canvas-height M` with it: M rows (480 or more).
- `--canvas-width window` takes the size from the window (`--window WxH`) and the setting, as an interactive run does.

Runs with `--headless`, `--snap`, `--snap-at` or `--input-script` ignore the setting without the option.

## Limits

- The painted scenes (council, audience, news, the invaders' room) keep the original's layout of 640 columns; what stands beside them says "The painted scenes".
- Nothing that is a rule depends on the visible area: the map is a view only.

With the comforts (#234): tooltips and messages are drawn over the whole picture; the question what lies under the
pointer is asked in the pixels of the screen on top. Shift + N centres a zoomed-in map on the fleet's star. The F1
list names the wheel and the arrow keys.

## Decided

Nothing is open here (2026-12-26). Where the reason matters:

- `fill` is the default for new players (Q86, #1055). No strips and no uneven dots: the screens fill the height at whole pixels (S49, [`tall-screens.md`](tall-screens.md)).
- **Kept as they are (S65):** the added columns of the colonies and the planets list, those of ship design, the building list in two columns, and the armies at the edges of
  ground combat. The added columns follow the widescreen setting and have no switch of their own.
- **Changed after the same decision:** the leaders screen has a wider star map with names and a card (S70, #469); the bottom panel of the battle has windows with more information, the tiles,
  with one switch, `battle_tiles` (S68, #468).
- The map scrolls when the pointer touches the window's edge: a setting, off at first (#437).
- The colonies list can also be sorted by morale, growth, distance and people (S64, #436). While these buttons take the place of the original's (below 852 columns), a right click on them gives the help of the whole screen (#2573).
- Council, audience, news and the invaders' room fill the height and stand in a frame, or in a picture of the player's own ("The painted scenes"; S74, S115; #617, #618, #904).
