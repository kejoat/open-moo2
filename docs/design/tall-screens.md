# Filling the height (issue #438)

Status 2026-12-24: **steps 1 to 9 are built** ("What step 1 built" and so on): every screen fills the height of the player's window. The main menu and the painted scenes do it in their own way ("The main menu and the scenes beside the other screens"). Step 10 is built too: a size chosen by the player for the map, battles and long lists ("Step 10"). It applies to the setting `crisp`; new players start with `fill` (#1055). The Remake fills the whole height of the window at a whole-number scale, without
strips and without softened pixels. It continues [`widescreen.md`](widescreen.md), whose words are used here. **Remake only: Classic keeps
640x480 and its pixels.** Everything shown comes from the player's own data at run time.

The method was tried on pictures of the running program (640, 854, 960 and 1280 columns; 45, 60, 120 and 240 more rows; some at 1706x720
and 1920x1080). "Looks good" below is a judgement of these pictures by eye, made before the program could draw them.

## Rules

1. No menu, frame or picture is scaled. A frame becomes longer where its pattern repeats; a background goes on in its own pattern.
2. One method for every number of rows and columns. No table per monitor.
3. The first version only fills. Lists, the map and the battle show more by themselves, because their pattern is the row, the star field or the cell.
4. Every kind of screen has a largest good size. Beyond it the screen stands in the middle and the background goes on around it, never black.
5. With 0 more rows every pixel is the one of today.

## Size of the canvas

`render::widescreen_canvas_width` gets a partner for the height. At scale `k` the stage is the window divided by `k`; the canvas is the stage,
at least 640x480. The step `k` is automatic or chosen by the player (#454).
The stage is at most 8192 long (`kLongestStage`): a window more than about seventeen times as wide as high keeps black beside it (#1272).

| Window | Automatic step | Canvas | More rows | One step smaller |
|---|---|---|---|---|
| 1680x1050 | 2 | 840x526 | 46 | 1680x1050 |
| 1920x1080 | 2 | 960x540 | 60 | 1920x1080 |
| 1920x1200 | 2 (before step 9: 2.5, softened) | 960x600 | 120 | 1920x1200 |
| 2560x1080 | 2 | 1280x540 | 60 | 2560x1080 |
| 2560x1440 | 3 | 854x480 | 0 | 1280x720 |
| 2560x1600 | 3 | 854x534 | 54 | 1280x800 |
| 2880x1800 | 3 | 960x600 | 120 | 1440x900 |
| 3440x1440 | 3 | 1148x480 | 0 | 1720x720 |
| 3840x1600 | 3 | 1280x534 | 54 | 1920x800 |
| 3840x2160 | 4 | 960x540 | 60 | 1280x720 |
| 5120x2160 | 4 | 1280x540 | 60 | 1708x720 |
| 1280x720 | 1.5, softened | 854x480 | 0 | 1280x720 (240 more) |
| 1366x768 | 1.6, softened | 854x480 | 0 | 1366x768 (288 more) |
| 1600x900 | 1.87, softened | 854x480 | 0 | 1600x900 (420 more) |

- **Automatic rule:** the largest whole number at which 640x480 fits, if at most 120 rows are added; otherwise 480 rows are
  enlarged to the height of the window (or, in a window narrower than 4:3, 640 columns to its width). The three small
  windows would need 240 to 420 rows at step 1, with letters half as large as today. The player can choose that step, it is not the default.
- Columns and rows are rounded up to an even number, so the stage covers the window and at most one dot is cut off, half at each edge. Cuts work with
  any number, also an odd one (`--canvas-height`).
- The setting value `fill` stays as it is: 480 rows, softened (a size the player chooses comes before it, "Step 10").

## The method

A cut is `{before, first, last}` and the number of new rows: they come in before row `before` and repeat the rows `first`..`last - 1`. A picture is divided into zones
of columns (left border, content, right border), each with its own cuts; every zone gets the same number of new rows. This is `ColumnInsert` and
`PictureBand` with rows and columns exchanged: `RowInsert`, `PictureZone`, `make_tall_picture`. The tall picture is made from the wide one.

- **Pattern with a period** (pipe ribs, grid, stripes): the new rows are counted back from the cut, so its lower edge fits without a step for every
  number. At the upper edge up to one period can be broken; there the cut lies on a plain row, or the pattern is continued from above and what
  stands below moves (the grid).
- **Whole cells first** (list rows, ship cells): as many as fit; the rest goes to a second, plain place, or evenly between the cells.
- **Textures without a period** (metal plate, star field): not by a cut. A plain piece of the same picture is laid in columns, each beginning at
  another row, so its repetition is not seen. A cut of 16 rows of the plate showed stripes at 45 rows.
- **Empty pictures as a source:** cuts read the bare background, never the finished screen. In the test pictures texts of the screen
  were repeated where the cut lay in a text field; the program does not have this problem.

## Cuts per screen

Rows of the original's 480. "Left", "middle", "right" are the zones at 960 columns; the code takes their edges from the wide layouts.

| Screen | Cuts (before <- repeated rows) | What becomes taller |
|---|---|---|
| Galaxy map (built) | left border 403 <- 402; rail 299 <- 287-298; right border 394 <- 393 (the pipes widen downwards: longer pieces showed a joint every 40 or 25 rows); panel 420 <- 420 | the map window; the five boxes of the panel stay at the top below the stardate, the dark space below them grows (#1055) |
| Colonies list (built) | 311 <- 280-310 (a row of 31); rest 437 <- 435-436, in the small map other stars of its own field | one more line per 31 rows; rest in the lower boxes, small map centred |
| Planets list (built) | 421 <- 366-420 (a row of 55); rest over all rows, 10 rows below each border <- the 2 above; map stripes 133 <- 118-120, going on from above; their frame 105 <- 90-104; bar 440 <- 425-439; rails 290 <- 260-289 | one more planet per 55 rows, else rows up to 7 higher; the small map |
| Fleets (built) | cells 292 <- 232-291 (a row of 60); rest: plate laid at 372; data panel with rail and divider 440 <- 380-439 | one more row of ships per 60 rows; the data panel |
| Leaders (built) | the four gaps 140+109i <- the 5 rows above; the pipe beside them 131+109i <- 320-335; system 170 <- 45-169; map 380 <- 360-379; ship page 135 <- 75-134; rails 300 <- 260-299 | the places of the four, both pictures on the right, ship rows |
| Race relations (built) | 147, 254, 360 <- 144-146; left pipe 290 <- 270-289, right pipe 207 <- 185-206 | the three spaces between the plates |
| Race report (built) | pipes: left 393 <- 381-392, middle 241 <- 229-240, right 102 <- 97-101; left box 317 <- 309-316; field 385 <- 364-384 | the green field; the box with alliances and wars |
| Information (built) | pipes: left 317 <- 301-316, middle 239 <- 227-238, right 221 <- 213-220; finance plate 338 <- 334-337; field 385 <- 364-384 | the green field; the bars keep their size |
| Ship design (built) | 272 <- 262-271 (the frame at the left 222 <- 178-221) and 415 <- 403-414 | both lists |
| Build (built) | 260 <- 240-259 in every column: the rails of all three panels are plain there | both lists and the description; queue and buttons stay at the bottom |
| Colony (built) | 200 <- 199, below the panel: the frame is empty there | sky; panel and title stay at the top, buttons, officer and troops at the bottom |
| Battle (built) | none: more cells | the field, 3 cells for 60 rows; the panel stays at the bottom |
| Pipe frame and grid | left pipe (columns 0-38) 250 <- 227-249; right pipe (the last 37) 236 <- 198-235; grid in its period of 42 | the grid; contents move down by half, name plate and buttons stay on the frame; the Rules window's list gets a line per 16 rows |
| Hall of fame (built) | table: in each of the ten lines one plain row above and one below the number; outer pipes left 257 <- 221-256, right 260 <- 220-259; inner pipes left 277 <- 260-276, right 280 <- 254-279; edges left 373 <- 349-372, right 372 <- 351-371; wall below the feet at 420 laid from another piece | lines of the table become higher, their texts stay in the middle; the wall below the feet of the statues |
| Score (built) | frame as hall of fame; field 300 <- 299 | the spaces between the lines, evenly |
| Encyclopedia, tree (built), replay, settings, key list | none: the program builds these frames itself from parts | lines of text; the replay's map |

## Painted scenes

They have no pattern. Tried and looked at:

| Scene | Way | Not taken |
|---|---|---|
| Landing, ground combat, colony, build (built) | the ground stays at the bottom, the sky gets the rows and the program draws its stars there; titles and boxes stay at the top. Two of the 30 landscapes have a painted sky, see "What step 6 built" | more ground: its pattern gets smaller with the distance |
| Audience, answer of a second human, invaders' room, news, council (built) | by their own scale, like the main menu ("The main menu and the scenes beside the other screens"; decision S74, #617) | mirror image above and below or only below: built with step 8, taken out again, because patterns, claws and the news desk are seen twice |
| Videos | unchanged: the largest whole number that fits the window, black around | anything continued |

At the sides the scenes have a frame before the star field: [`widescreen.md`](widescreen.md) "The painted scenes".
No taller pictures were made of the encyclopedia, tree, replay and popups before they were built; their entries follow from the parts they share with others.

## Largest good size

| Kind | More rows | Columns | Beyond it |
|---|---|---|---|
| Galaxy map, replay | any (tried 600) | any (tried 1920) | - . The whole galaxy looks small on a very large canvas: the whole view then starts one zoom step nearer |
| Pipe frame with grid | any (tried 600) | any (tried 1920) | - . The frame stays at the edges, contents in the middle |
| Battle | 1000 (the field has 68 rows of cells) | 2560; the field has 81 cells, 1620 columns | the field stands in the middle with stars beside it, the panel goes on to both edges |
| Colonies, planets, fleets | 240, by whole rows also more | 1280 | in the middle on the darkened star field |
| Information, report, ship design, encyclopedia, tree | 240 (much empty field) | 1280 | the same |
| Colony, landing, ground combat, build | 240 | 1280; the continued picture has 1520 | the same |
| Leaders, hall of fame, score | 120 (at 240 the spaces are larger than what they part) | 1280 | the same |
| Race relations | 60 good, 120 airy, 240 falls apart | 1280 | the same |
| Audience, council, news, invaders | none: enlarged | 240 at each side | a frame, then the star field |
| Popups | keep their size | keep their size | - |

A layout says its limit itself: `Screen::largest_canvas()` returns columns and rows (without an own answer 1280x480); the stack gives the screen the smaller of canvas and limit.
The surface is then smaller than the stage, and `ui::Backdrop` draws the star field around it. This is today's code for 4:3 screens on a wide window,
so nothing new is needed for "beyond the limit". The limits are those of the
automatic size; at a size chosen by the player a screen that shows more fills the window, and the others do not take it ("Step 10").

Rows can be **used** later, as options: more space for the detail boxes of the colonies list, larger portraits with skills of the leaders, more races
than seven plates without scrolling (#163), a longer build queue, texts of the fleet's ships in the empty data panel, the message log beside the map.

## Popups, mouse, help, scripts

- **Popups** get a 640x480 frame as today, now with a top as well: `frame_y()` = half of the new rows. `ScreenStack` subtracts both parts from the
  mouse position (`Screen::in_frame`); `map_frame_shift` also gets rows (step 3), so a star's box follows a star at the new top or
  bottom. Boxes that belong to a place on the screen (build choice, colony menus) take their shift from the layout of the screen below.
- **Click and help areas:** each `*Layout`/`*Places` gets a function for rows beside the one for columns, from the same cuts as the picture. A
  rectangle that spans a cut grows. Drawing, clicking, hovering and `ScreenHelp` use the same function, so they cannot differ.
- **Pointer, tooltips, messages, larger boxes:** read the size of the surface instead of 480. What is drawn over
  every screen does so since step 1; the 480 that belong to one screen are named in "What each step had to do".
- **Tools:** `--canvas-height N` (480 or more, needs `--canvas-width N`, not with `--classic`); `--canvas-width window` takes both from the window.
  `--canvas-width` has no limit of 1280. Without these options scripts and `--snap` stay at 640x480; with `--canvas-width` alone at 480 rows.
- **Change while running:** the stack lays out again as it does today for the width; screens keep their list position and the map its centre.

## What stays equal

- The 420 comparisons and all snapshots run without the new option: 640x480, code path of today. `make_tall_picture` with 0 rows returns its input;
  a test for every layout checks "0 rows = same pixels, same rectangles, same help areas".
- Classic: `uses_wide_stage` is false, so canvas and stage are 640x480 whatever the settings say. A test sets every value of the setting in Classic
  and compares the picture byte by byte.
- The rules' own view in a battle (32 x 18 cells) stays; only `TacticalCamera` has more rows and columns.
- New tests per screen: at 0, 45, 53, 60, 120, 240 rows each new row equals its source row; every button is hit in its middle and at its corners.

**Main menu, made 2026-12-23 (S67):** not a taller wide menu, but the original picture whole in the middle at the full height of the window, own space beside it
([`widescreen.md`](widescreen.md) "The main menu"). It has 480 rows at every window, so it needs none of the steps below. Remake only.

## The main menu and the scenes beside the other screens

There are two ways to fill the height, and a screen has exactly one of them:

| Way | Who | Says so with | Picture | Scale |
|---|---|---|---|---|
| by its own scale | the main menu and its load list, council, audience, answer of a second human, news, invaders' room: paintings without patterns that could go on | `Screen::fills_height()` = true, `largest_canvas()` stays at 480 rows | always 480 rows | what makes 480 rows as high as the window, softened where that is no whole number |
| by rows | all others | `largest_canvas()` with more than 480 rows | 480 rows and more | whole numbers |

- The lowest visible screen decides both: `ScreenStack::fills_height()` goes into `run_scaling`, `ScreenStack::picture_size()` gives the rows. The scale then changes
  between such a screen and the next one while the fade is black; the pointer keeps its place in the window.
- With `--canvas-height` the canvas is fixed and has no scale of its own: the menu and the scenes stand in the middle of the rows, stars above and below.
- No screen may answer both: more rows at a scale made for 480 would never be seen.

## What step 1 built

| Part | Now |
|---|---|
| `render::widescreen_canvas_height`, `app::wide_canvas` | the size of the canvas |
| `ui::Surface` | `set_size`, `height()`; `take_frame` / `give_frame` take a corner and a size |
| `Screen` | `canvas_height()`, `largest_canvas()`, `frame_y()`, `in_frame()` (a point of the picture in the screen's own pixels), `set_frame_shift(columns, rows)` |
| `ScreenStack` | `set_canvas`, `picture_size()`. The lowest visible screen decides: the smaller of canvas and its limit |
| boxes over a tall screen | 640x480 in the middle. A box that is `wide()` gets all columns and at most its own limit of rows, in the middle too |
| stage, star field, frame of the scenes, pointer, tooltips, messages, enlarged boxes | take the size of the picture |
| `ui/tall_picture.hpp` | `RowInsert`, `PictureZone`, `make_tall_picture`, `inserted_rows`; `row_shift` and `tall_rect` move buttons and help areas by the same cuts |

A screen without cuts of its own stands in the middle with `--canvas-height 540`, pixel for pixel as at 480 rows.

## What step 2 built

All screens on the frame of pipes: options, race, race picture, custom race, ruler's name, banner, Rules, galaxy settings, race picks chosen
again, multi-player set-up, human players, next player, hand-over. They take any number of rows and columns.

- **Frame:** `make_tall_pipe_frame` makes it from the wide one. The three frames of the game have the same measures. The pipes' cuts lie between
  their rings; 23 and 38 rows fit the ribs better than the 24 of the plan (mean difference at the seam 2.8 and 3.3 of 255, less than between two
  neighbouring rows). The grid is counted on from above by its period; only what stands on it below (corner braces, the cables of
  the device) moves down, so no line is broken for any number of rows.
- **Rows of a screen:** `Screen::frame_rows()` (`ui/frame_rows.hpp`) says where they go, and `in_frame` turns the same rule round for clicks,
  hover, help and tooltips. A screen needs no second set of places.

| `FrameRows` | Screens | Rows |
|---|---|---|
| nothing set | options, race, name, banner, multi-player set-up, human players, hand-over | all in the middle |
| `kNamePlateRows` | custom race, race picks chosen again | 0-45 stay at the top, 440-479 at the bottom, the others in the middle |
| `all` | Rules, next player | the screen draws every row itself (Rules in the Remake also every column) |

- **Rules:** one more line per 16 rows; at 480, 525, 540 and 600 rows Classic has 18, 20, 21 and 25 lines, the Remake 22, 25, 26 and 30. The bar, paging and End follow. Explanation and buttons stay at the bottom.
- **Next player:** the box is centred in all rows, so more humans than fit into 480 rows have a place.
- **Background:** the stack tells `FrameSides` the size (`fit`), the screen draws on the part of the larger background behind it
  (`paint`), then its rows go to their places (`put_around`). Before, pixels equal to the bare 640x480 background were replaced afterwards;
  with a shifted grid that would have made holes in dark pictures.

### What each step had to do

For every screen: answer `largest_canvas()` from the table "Largest good size", make the picture with `make_tall_picture` from the wide one, give
the layout the rows beside the columns (`for_width` becomes a function of both), move clicks and help areas with `tall_rect`, and test 0 rows = today.
`canvas_changed()` is called for a new height too.

| Step | Files with a 480 or a fixed bottom of their own | Also |
|---|---|---|
| 4 | `wide_lists`, `colonies_list_screen`, `planets_list_screen`, `wide_fleets`, `fleets_actions` | `tutorial_layer` (sort bar of the colonies list) |
| 5 | `wide_leaders`, `leaders_screen`, `wide_races`, `wide_info`, `report_screen`, `wide_design`, `ship_design_edit`, `encyclopedia_screen`, `tech_tree_screen` | the leaders' system display uses a frame at the top (`take_frame(surface, column)`) |
| 6 | `wide_colony`, `colony_screen`, `colony_panel`, `wide_build`, `build_screen`, `wide_landscape`, `wide_scenes`, `ground_model`, `landing_screen` | the box with the colonies is a wide box: it needs the colony screen's limit |
| 8 | `wide_paintings`, `score_screen` | the score screen's frame at the top, as for the leaders; the main menu needs nothing |
| 9 | `app::wide_canvas`, `render::compute_presentation` | the stage's rows are rounded up to an even number, so 1680x1050 gives 526 instead of 525. **`fills_height`:** the new automatic rule is for the screens that fill by rows only. For the others `run_scaling` goes on asking for today's filling (`ScalingSettings::fill`), so that branch of `compute_presentation` stays, and 480 rows. Test every window of the table with the menu and a scene, the way to the map and back. A step chosen by the player (step 10) does not change the menu either |

## What step 4 built

The three layouts have `for_canvas(size)` beside `for_width`, and `down()` beside `extra()`. All three screens take up to 1280x720 (`kLargestListCanvas`).

| Screen | Lines at 480, 525, 540, 600, 720 rows | What is left over |
|---|---|---|
| Colonies list | 10, 11, 11, 13, 17 | the boxes below; the stars of the small map stay in the middle |
| Planets list | 8, 8, 9, 10, 12 | every line a little higher, its content in the middle |
| Fleets | 5, 5, 6, 7, 9 rows of ships | the metal plate between the grid and the buttons |

- New lines are used, not only shown: scrolling, page keys, the bar's length and arithmetic, clicks, hovering, held buttons, help areas, tooltips, overlays
  and the tutorial ask the layout for the number of lines.
- The small map of the planets list grows until it has the proportions of the galaxy (142 rows), then it stands in the middle of its box.
- The data panel of the fleets gets all new rows; the text of a support ship stands in its middle.
- Pictures of a scroll track are lengthened while drawn (`draw_tall_sprite`); a pattern that must go on from above uses `add_continued_rows`; help areas
  use `tall_area` (all in `ui/tall_picture.hpp`).
- The list opens where it was left, counted from its end, for every number of lines.

## What step 6 built

Colony, build screen, landing and ground combat take up to 1280x720 (`kLandscapeLargest`, `ui/wide_landscape.hpp`). `ColonyPlaces`, `BuildLayout` and `ScenePlaces`
have `for_canvas(size)` beside `for_width`; drawing, clicks, held buttons, help areas and the tutorial read the same one.

- **Landscape:** `draw_landscape_pictures` and `draw_landscape_stars` draw it for all four screens. Ground, roads, plants, buildings, satellites and soldiers move down
  together. The star picture begins again above itself; with 240 rows or less no star is seen twice.
- **Painted sky:** 28 landscapes have a hole for the stars. One has a sky of a single colour, one shows slanted rays of light under water. `continue_sky` measures how much the
  rays lean from column to column (they come from one far point) and lets every new pixel follow its ray down into the first 40 rows, so the rays go on straight with their own
  grain. On a wide canvas the copies at the sides meet along such a ray.
- **Landers:** the original's pictures cut them off at the upper edge. Until both are in the picture (frame 16) they fly the new rows higher and so come in at the edge of the
  window; until frame 36 this fades to nothing (`lander_lift`). Their shadows stay on the ground. Speed and sounds are the original's.
- **Build screen:** a long list needs less squeezing: 42 lines at 640 columns stand 10 rows apart at 480 rows, 12 at 540, 13 at 600, 16 at 720. The font is chosen as on a wide canvas.
- **Boxes:** the garrison box stands above the garrison at the bottom, the box with the colonies at the top over the panel. It has the limit of the colony screen, so both
  share one frame in every picture.

## What step 7 built

The battle takes up to 2560x1480 (`kTacticalLargestCanvas`: with more rows the field of 68 cells would end above the panel). Cells stay 20 pixels.

| Rows of the canvas | 480 | 525 | 540 | 600 | 720 | 1480 |
|---|---|---|---|---|---|---|
| Rows of cells (the last one is cut by the panel, as in the original) | 18 | 20 | 21 | 24 | 30 | 68 |

- **Camera:** `TacticalCamera` has a way of its own in each direction that has more cells than the battle's view, with the rules of
  [`widescreen.md`](widescreen.md) "The battle's view and the screen's view" for both: it moves only for what is not in sight, only in the direction
  that needs it, and to the place with the most ships in sight. A direction without more cells follows the battle's view as in the original. Up and
  down a ship is kept 4 cells off the edge.
- **Rules:** they know their 32 x 18 cells only. A test plays the same orders on five sizes of the canvas and compares the whole state after each.
- **Panel:** `draw_in_panel_rows` gives the lowest 480 rows as a picture in which the panel and its windows (#468) have the original's rows, so no number
  of the panel changed. `TacticalPanelPlaces::for_canvas` moves clicks, held buttons and help areas; the options panel stands on the panel, the box after
  a boarding in the middle of the window.
- **Animations** are planned in the battle's view and moved by `TacticalSetup::shift`, now with rows. Each frame of the recorded animations is also drawn with
  45, 60, 120 or 240 more rows and compared with the one at 480.
- **Saved battles** (#439): the line `camera` has six more numbers when the window has more than 480 rows ([`battle-save.md`](battle-save.md)).

**Side by side:** steps 2 to 8 share no layout, picture or screen file. Common are only `help_areas.cpp` (3 to 7) and `tutorial_layer.cpp` (3, 4, 5, 6), where each screen
has functions of its own: small diffs, no waiting.

## What step 3 built

| Part | Now |
|---|---|
| `ui::MapLayout` | `for_canvas(size)`; `zones()` = the cuts; `place`, `moved` and `area` take buttons, value boxes, stardate and map window from them. `make_wide_frame` and `make_wide_part` (pressed buttons) make the picture wide, then tall |
| `kMapLargestCanvas` | the limit of the map, of the three wide boxes over it (zoom, distance, note between two turns), of the turn's background and of the replay: any window |
| whole galaxy | in the middle, the extra rows above and below. At a canvas on which it fits at the original's next closer scale it is shown at that one (from 1.33 or 1.5 times the original's map window in both directions, e.g. a huge galaxy at 1280x720). The scale of the save is kept, so a smaller window shows the old one again. A wide galaxy (#432) uses the height as it does the width, never closer than scale 10 because of the rows |
| scales between the original's four | the star and fleet pictures of the next scale further away (at a scale below 20 they were too small in a large window; at 480 rows nothing changes) |
| boxes of a star or a fleet | `map_frame_shift(canvas, point)` gives columns and rows: the frame moves up or down so that the star has the free rows of its frame |
| help areas, tooltips, tutorial | get the size of the canvas instead of its width |
| replay | its bar stands in the place of the map's own (`ReplayBarPlaces::for_map`), the map uses the rows |
| scrolling at the window's edge (#437) | needed nothing: it looks at the window, and the view ends at the galaxy's last row |

## What step 5 built

The layouts have `for_canvas(size)` beside `for_width`, and `down()` beside `extra()`; cuts, drawing, clicks, held buttons, help areas and the tutorial read them.

| Screen | Largest | What new rows give |
|---|---|---|
| Leaders | 1280x600 | the place of each leader is a quarter of them higher and answers down to the next one. Ship page: one more row of ships per 60, the rest for the map. Colony page: half for the system display (in the middle of its box) and the list of posts, half for the map. The stars of the map go apart, as from left to right. The card about a leader has all of them |
| Race relations | 1280x600 | a third each between the plates |
| Race report, information | 1280x720 | longer pages of the technology lists, the turn summary and the reference; a higher graph (curves, axis and its marks); higher race cards, three rows of them from 183 new rows on |
| Ship design | 1280x720 | half each for the weapons and the special systems, which have eight lines at most; the boxes over the screen stand in the middle |
| Encyclopedia, tree | 1280x720 | more lines of the list, the page and the branches; a larger picture on more pages (#2411) |

- Pipes and plates have cuts of their own, where they are plain: a common cut would show a ring or a joint twice.
- The two pages of the leaders screen share the rows in different ways, so `LeadersLayout` knows its page; bars and names on the map follow when it changes.
- The tabs of the technology lists show the lines of the field between their letters: their pictures are made again for another number of rows.

## What step 8 built

| Part | Now |
|---|---|
| Score, hall of fame | up to 1280x600 (`kScoreLargestCanvas`). `ScorePlaces::for_canvas(size)`, `down()`; the cuts are in `make_large_score_background` (`ui/wide_paintings.cpp`) |
| table | every line gets a tenth of the rows, half above and half below its number, dividers' knob and text (`line_y`). The statues' hands reach into the first line, so its upper cut lies elsewhere in every zone of columns |
| score | the seven or eight spaces between the lines grow evenly; pictures stay below their line. All rows before the sum, as planned, would leave a hole of 120 rows. The box with the message stands in the middle |
| wall below the feet | repeated rows would show stripes there. The strip of the same wall below the title's plate is laid upright, in lanes of 14 columns, every second one mirrored so that they join, each begun at another place |
| main menu, painted scenes | nothing here: they fill the height by their scale (#617) |

A scene has 480 rows, so its texts, choices and clicks need no new places.

## What step 9 built

| Part | Now |
|---|---|
| `render::compute_presentation`, mode `wide` | the rule of "Size of the canvas" with `kMaxAddedRows` = 120. A window narrower than 4:3 has rows left at every scale: there the older rule (a whole number that covers 7/8 of the width) still counts too, so no window became softer |
| `app::wide_canvas` | columns and rows of the window for every run that follows it, a player's as well as `--canvas-width window` |
| main menu, painted scenes | unchanged: `fills_height` asks for the filling. Their scale now differs at 1920x1200 too, so the way in and out of a scene is black there |
| setting `fill` | unchanged: 480 rows as high as the window. `off` and Classic: unchanged, 640x480 with bars |
| test runs | a window nobody sees has the size it is given, and the script command `window` changes it while a screen is open (#625, [`../tools/input-script.md`](../tools/input-script.md)) |

Changing the window needs nothing new: size, full screen, monitor, the setting and the resolution all come through `lay_out()` in `app::run` once
per picture, and every screen keeps its place in `canvas_changed()` (the map its middle and scale, lists their first line).

**Speed,** measured 2026-12-24 on the graphics card in windows that are never shown, a release build with checks, everything from the screen's drawing to the
finished picture (1 ms or more of it is a pause of test runs): the map of the largest galaxy takes 2.7 ms at 3840x2160 and 3.1 ms at 5120x2160, a battle 4.2 and 5.1 ms.
A picture may take 16.7 ms at 60 a second. At 1920x1200, where the canvas grew most (768x480 to 960x600), the map went from 2.3 to 2.8 ms and the battle from 3.2 to 4.7 ms.

## Step 10: the size chosen by the player (#454)

One line on the page Graphics, *Picture size*: "Automatic" and the whole-number steps that make sense in this window. A step is how many window pixels a dot of
the game has, in both directions. Remake only.

**Decided by the owner (Q80, 2026-12-24): all steps are offered, also the smallest, but a chosen size counts only where one sees more by it.** The galaxy map, a battle and
long lists show more. A screen with a fixed picture, such as the colony, has nothing to gain: it keeps the automatic size and fills the window as always. Nothing stands
small in the middle with empty space around it.

### Which steps

- **Largest: the largest whole number at which 640x480 dots fit.** Every screen of the game has buttons at its lower and right edge and needs all
  480 rows and 640 columns; one step more would leave 360 rows at 1920x1080 and hide them. So no larger step is offered. Who wants it a little
  larger at 1920x1080 has it already: *Widescreen: Fill* (480 rows, 2.25 instead of 2, softened).
- **Smallest: the picture has at most 2560 x 1200 = 3,072,000 dots.** Beyond that the letters are too small to
  read, the whole galaxy is an island in the middle, and drawing takes longer than a picture may. One rule for every monitor, no table.
- **Automatic** is what it was: the largest step, or 480 rows softened where whole pixels would add more than 120 rows. It is no other picture than before, to the pixel.

| Window | Automatic | The player can choose instead, for map, battles and lists |
|---|---|---|
| 1280x720 | 1.5, softened: 854x480 | 1: 1280x720 |
| 1366x768 | 1.6, softened: 854x480 | 1: 1366x768 |
| 1920x1080 | 2: 960x540 | 1: 1920x1080 |
| 1920x1200 | 2: 960x600 | 1: 1920x1200 |
| 2560x1080 | 2: 1280x540 | 1: 2560x1080 |
| 2560x1440 | 3: 854x480 | 2: 1280x720 |
| 3440x1440 | 3: 1148x480 | 2: 1720x720 |
| 3840x2160 | 4: 960x540 | 3: 1280x720; 2: 1920x1080 |
| 5120x2160 | 4: 1280x540 | 3: 1708x720; 2: 2560x1080 |
| 5120x2880 | 6: 854x480 | 5: 1024x576; 4: 1280x720; 3: 1708x960 |

### Every screen, and which size it takes

A screen says so itself: `Screen::shows_more(canvas, than)`: does it show more on this larger canvas than on that smaller one, and fill it? The game goes from the
automatic size down to the chosen step, one step after the other, as long as the answer is yes (`app::picture_step`). A screen that says nothing is a fixed picture.

| Screen | More to see at a smaller step? | Size | Why |
|---|---|---|---|
| Galaxy map | yes | chosen | more sky between the stars, or more stars in sight, in every galaxy |
| The map behind the messages of a turn | yes | chosen | it is the map; another size would jump |
| Battle | yes | chosen, until the whole field is in sight | more cells of the field, and the panel shows both ships side by side |
| Colonies list, planets list | with many entries | chosen, but see below | more lines at once; with a few entries it would be an empty grid |
| Fleets | with a large fleet | the same | more ships of a fleet at once |
| Colony, build, landing, ground combat | no | automatic | one landscape and its buttons; smaller only means a smaller picture |
| Leaders, races, report on a race | no | automatic | a fixed number of portraits and bars |
| Information (history, tech review, statistics, turn summary, reference) | no | automatic | pages with a fixed text; a smaller letter shows nothing new |
| Encyclopedia, technology tree | no | automatic | one article or one field of the tree fills the window already |
| Ship design | no | automatic | eight weapon lines and the specials all have room |
| Score, hall of fame, replay | no | automatic | ten lines; the replay always shows the whole galaxy |
| Main menu, new game (options, race, own race, ruler, banner, rules, galaxy, race picks chosen again), multi-player set-up, next player, hand-over | no | automatic | fixed pages in a frame |
| Council, audience, answer to another player, news, new technology, the invaders' room, films, import | no | automatic, or the full height as before | painted scenes in their frame, also with a picture of the player's own ([`own-pictures.md`](own-pictures.md)) |
| Every box over another screen (star, fleet, tax, freighters, research, game menu, settings, messages, help, questions, find, notes, windows of a battle, note between two turns) | no | that of today, see "Boxes" | the message log has 17 lines at every size. Only the line and the number of a measured distance (F9) belong to the map, as the names of the stars do |

**Lists.** A list goes one step smaller only if it has more entries than lines, and enough to fill at least three quarters of the new lines. So with a few colonies the list stays as
it is, with many it shows more of them at once. The number of entries counts that the list had when it was opened: a restriction, another fleet or a scrapped ship never changes the size
while the player works with the list. For the fleets the largest fleet counts, because one goes from one to the other.

### Boxes over the map, a battle or a list

**Decided by the owner (Q95, S125, 2026-12-25): boxes stay as large as possible, they do not follow the map.**

A box is a fixed picture too: at a smaller size one sees no more of it, only smaller letters. So a box **keeps the automatic size**, as far as that is a whole multiple of the chosen
one, and is never larger: at 1920x1080 (1 instead of 2) and 3840x2160 (2 instead of 4) it is the box of today in every pixel. In
all other cases whole dots do not allow that, and a box has the dots of the map: a quarter smaller at 3840x2160 and 5120x2160 with 3, a third smaller at 2560x1440, 2560x1600, 3440x1440, 5120x1440
(2 instead of 3) and 1280x720 (1 instead of 1.5), three eighths at 1366x768 (1 instead of 1.6). Boxes of today's size there would need a second picture over the first one with dots of its own. A box that follows the map would be a stamp of a sixth of the window's height in the middle of it. The same holds for the original's pointer, tooltips, short messages and the box of the tutorial.

- `ui::BoxScale`: the boxes have a picture of their own with larger dots over the finer one, in the middle of it. On it they are laid out as at the automatic size,
  also beside their star, and `draw_over` puts what they paint over the map. The setting "Larger boxes" (accessibility) works on that picture as ever.
  A change to the map size alone also moves an open star box or fleet panel, as a change of the window does ([`widescreen.md`](widescreen.md) "Screens"
  says where to): it stays on its side of the star or fleet while there is room (#2835).
- **The page of the settings** is a box too, and one of its lines changes its size under the pointer. The page moves so that this line stays under it (`SettingsScreen::resized`), so clicks at one place go through
  the sizes and change nothing else. Where it would leave the window for that (a page opened at a small size that becomes large) it stays inside, and a click counts again when the pointer has moved. The line chosen with the keys stays.
- `Screen::in_frame` and `Screen::in_picture` lead from the pointer to the box and from the box to the map below it (stars and buttons beside an open box, the way of a fleet).

### From one size to the other

Map and colony have different sizes, as the main menu and the map have had since step 9. The change comes with the change of the whole picture, so nothing is seen to jump; where the
original fades, it is black in between. The pointer stays where the hand has it, and the new screen hears where that is in its own dots, after a fade when the fade has ended. A screen that is hidden meanwhile keeps its canvas:
a list keeps its line, the map its place. A screen that opens gets the canvas it will keep from the first moment on (`ScreenStack::Chosen::automatic`).

### How it goes with the rest

- **Widescreen:** the steps count with *Crisp* and with *Fill* (#1117). *Fill* is what it was at the automatic size (always 480 rows, softened), and there every other screen stays, also with a step
  chosen (Q80). A chosen step is the same picture with both: whole dots, every column and row of the window. So with *Fill* the largest whole step can be chosen as well, where *Crisp* has it by itself:
  1920x1080 offers 2 (960x540) and 1 beside the automatic 2.25. Boxes have the largest whole step that is a multiple of the chosen one. With *Off* (640x480 with bars) the line is dimmed and says why.
- **The window changes** (dragged, F11, another monitor or resolution): the step stays chosen. Where it does not fit, the nearest one that does is
  used, and comes back with the larger window. The line on the page then says what is shown.
- **Two monitors:** one choice for both, because a step is a size in pixels. A 3 chosen on a 3840x2160 monitor has no room on a
  1920x1080 one: there the game shows the automatic size, 2, and 3 again when it is back. A choice per monitor would have to be explained and is not planned.
- **The system's own scaling** (150 %) does not count: the program draws in real pixels. Who set 150 % because the monitor is fine gets the largest whole step anyway.
- **A chosen resolution** ([`display.md`](display.md)): the steps are those of a screen of that size, as everything else there.
- **Seamless zoom** changes the distances on the map, the step the size of everything. They do not touch each other.
- **Editors** (#288 and later ones): they draw in the full resolution with letters of any size, so they get a setting of their own in finer steps, which starts with the size
  chosen in the system. Nothing of it is built here.

### The setting

`picture_size = auto` or a number from 1 to 16 in `openmoo2.ini`, section `[graphics]`, after `widescreen`. It is a comfort setting: it counts at once, *Defaults* sets it back to automatic, and the page's
Cancel (#902) takes it back with all the others, because it is part of the same values. Classic ignores it.

### What step 10 built

| Part | Now |
|---|---|
| `render::picture_steps(window)` | the smallest and the largest step of a window; none for a window of a very odd shape |
| `render::compute_presentation`, mode `wide` | `ScalingSettings::zoom` = the chosen step: raised to the smallest one, and without room for it the automatic size; `Presentation::chosen`: it became another size than the automatic one |
| `app::picture_step`, `app::run_scaling`, `app::box_factor` | the step of one screen, by its answer `shows_more`; with `crisp` and `fill`. A chosen step gives all columns of the window; the automatic size still ends at 1280, so on a 32:9 monitor it has stars beside the screens as before |
| `ScreenStack` | the lowest visible screen decides on the size, as on `fills_height` |
| battle | any canvas: one wider than the field was built with the tiles of the panel ([`widescreen.md`](widescreen.md) "Wider than the field"), one higher than its 68 rows (an upright monitor) does the same above and below. Nothing can be hit there, the grid ends with the field, the radar frames all of it |
| lists | any number of lines and columns; `OpeningCount` keeps the number of entries they were opened with |
| `app::PictureRow` | the row: its choices are made anew at every drawing, since the window may change while the page is open. The first click takes the next smaller step. A step of another window is shown as it is, with a sentence on what this window shows instead |
| `picture_size_lock` | why the row is dimmed with *Off*; *Defaults* on the row "Widescreen" sets back both |

**Speed.** Processor time for a picture (all threads together, measured 2026-12-25 on the PC of the project, with other work beside it):

| | 3840x2160: automatic, 3, 2 | 5120x1440: automatic, 2 |
|---|---|---|
| the whole map of a large galaxy | 3.2, 3.8, 8.4 ms | 3.7, 6.9 ms |
| the closest zoom with depth (#1005) | 2.3, 5.0, 10.0 ms | 4.8, 5.1 ms |
| a large battle | 4.6, 7.3, 12.8 ms | 9.9, 10.9 ms |

A picture may take 16 ms, so the smallest step is also the limit of what makes sense.

**Tests.** Every kind of screen (map, battle, list, colony, leaders, 640x480, frame of pipes, box, enlarged box) in twelve windows at every step: it fills the window, and
from window pixels to the screen's own as the program does it, the window shows there what the screen drew. A box over the map equals the box of the automatic size in every pixel of the window. From a list to the colony and back. When each
list and the battle ask for a smaller step. The line on the page with Accept, Default and Cancel, with a real configuration file.

## Steps

Each step could be merged alone: until step 9 the height was used only with `--canvas-height`. A screen without its own cuts reports 480 rows as its
limit and stands in the middle.

| Step | Content | Effort |
|---|---|---|
| 1 (built) | Height in canvas, surface, stack (`frame_y`), stage, pointer; `--canvas-height`; `largest_canvas()`; `RowInsert` and `make_tall_picture` with tests | L |
| 2 (built) | Pipe frame and grid (all screens of a new game, rules, multi-player) | M |
| 3 (built) | Galaxy map with panel, map boxes, replay | M |
| 4 (built) | Colonies list, planets list, fleets: "What step 4 built" | M |
| 5 (built) | Leaders, races, report, information, ship design, encyclopedia, tree: "What step 5 built" | L |
| 6 (built) | Landscapes: colony, build, landing, ground combat: "What step 6 built" | M |
| 7 (built) | Battle: rows in the camera, panel at the bottom: "What step 7 built" | M |
| 8 (built) | Score, hall of fame: "What step 8 built"; painted scenes: [`widescreen.md`](widescreen.md) "The painted scenes" | M |
| 9 (built) | Automatic rule on, 1920x1200 at a whole number: "What step 9 built"; test by a separate agent at every window of the table | S |
| 10 (built) | Chosen step (#454): columns beyond 1280 for map, grid and battle (the main menu has 480 rows and never needs them); setting with the steps that fit: "What step 10 built" | M |

Order: 1, then 2 to 8 in any order or side by side, 9, 10. Step 10 needs the map, grid and limits, not all the others.

## A size of its own (#1726)

The large page of the campaign editor needs room, not large dots. `Screen::own_size` names the smallest canvas it likes (960 x 540) and how many steps finer or larger the player wants it. `app::own_step` then takes the largest whole step
that gives such a canvas, and the page gets **the whole window** at that step, without the end at 1280 columns. A size chosen by the player ("Step 10") comes before the automatic one. The screens below keep their canvas until they are
seen again; Classic and a canvas from the command line have none of it.

| Window | All other screens | The page |
|---|---|---|
| 1280x720 | 854x480, softened | 1: 1280x720 |
| 1920x1080 | 2: 960x540, or 854x480 with "Fill" | 2: 960x540 |
| 2560x1440 | 3: 854x480 | 2: 1280x720 |
| 3440x1440 | 3: 1148x480 | 2: 1720x720 |
| 3840x1080 | 2: 1280x540, or 480 rows with "Fill" | 2: 1920x540 |
| 3840x2160 | 4: 960x540 | 4: 960x540 |

## Running work in the same files

| Issues | Touches | Advice |
|---|---|---|
| #437 scroll the map at the edge, #435 #432 galaxy size and shape | `galaxy_map`, `map_zoom`, `map_layout`, options screen | merge them before step 3; the edge of the window must come from the canvas height, not 480 |
| #436 sorting the colonies list | `colonies_list_screen`, `wide_lists` | before step 4; its new buttons lie in the sort bar at the bottom and move with it |
| #347 #348 #374 battle | `tactical_screen`, `tactical_panel` | before step 7 |
| #409 planets list, #412 save names | one place each | any time |
| #413 corners of larger boxes | `box_zoom` | before step 1, which changes the same frame code |
