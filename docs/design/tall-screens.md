# Filling the height (issue #438)

Status 2026-12-23: **plan, nothing is written yet.** The Remake fills the whole height of the window at a whole-number scale, without
strips and without softened pixels. It continues [`widescreen.md`](widescreen.md), whose words are used here. **Remake only: Classic keeps
640x480 and its pixels.** Everything shown comes from the player's own data at run time.

The method was tried on pictures of the running program (640, 854, 960 and 1280 columns; 45, 60, 120 and 240 more rows; some at 1706x720
and 1920x1080). "Looks good" below is a judgement of these pictures by eye; the program itself has not drawn them.

## Rules

1. No menu, frame or picture is scaled. A frame becomes longer where its pattern repeats; a background goes on in its own pattern.
2. One method for every number of rows and columns. No table per monitor.
3. The first version only fills. Lists, the map and the battle show more by themselves, because their pattern is the row, the star field or the cell.
4. Every kind of screen has a largest good size. Beyond it the screen stands in the middle and the background goes on around it, never black.
5. With 0 more rows every pixel is the one of today.

## Size of the canvas

`render::widescreen_canvas_width` gets a partner for the height. At scale `k` the stage is the window divided by `k`; the canvas is the stage,
at least 640x480. The step `k` is automatic or chosen by the player (#454).

| Window | Automatic step | Canvas | More rows | One step smaller |
|---|---|---|---|---|
| 1680x1050 | 2 | 840x525 | 45 | 1680x1050 |
| 1920x1080 | 2 | 960x540 | 60 | 1920x1080 |
| 1920x1200 | 2 (today 2.5, softened) | 960x600 | 120 | 1920x1200 |
| 2560x1080 | 2 | 1280x540 | 60 | 2560x1080 |
| 2560x1440 | 3 | 853x480 | 0 | 1280x720 |
| 2560x1600 | 3 | 853x533 | 53 | 1280x800 |
| 2880x1800 | 3 | 960x600 | 120 | 1440x900 |
| 3440x1440 | 3 | 1146x480 | 0 | 1720x720 |
| 3840x1600 | 3 | 1280x533 | 53 | 1920x800 |
| 3840x2160 | 4 | 960x540 | 60 | 1280x720 |
| 5120x2160 | 4 | 1280x540 | 60 | 1706x720 |
| 1280x720 | 1.5, softened as today | 853x480 | 0 | 1280x720 (240 more) |
| 1366x768 | 1.6, softened as today | 853x480 | 0 | 1366x768 (288 more) |
| 1600x900 | 1.87, softened as today | 853x480 | 0 | 1600x900 (420 more) |

- **Automatic rule:** the largest whole number at which 640x480 fits, if at most 120 rows are added; otherwise today's filling. The three small
  windows would need 240 to 420 rows at step 1, with letters half as large as today. The player can choose that step, it is not the default.
- An odd height is allowed (525, 533): cuts work with any number. The width stays even; what is left of a window pixel stays at the edge as today.
- The setting value `fill` stays as it is: 480 rows, softened.

## The method

A cut is `{before, first, last}`: new rows come in before row `before` and repeat the rows `first`..`last - 1`. A picture is divided into zones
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
| Galaxy map | left border 390 <- 350-389; rail 299 <- 287-298; right border 430 <- 405-429; panel 44 <- 43 and 420 <- 420 | the map window; the five boxes of the panel stand in the middle, the dark space above and below them grows |
| Colonies list | 311 <- 280-310 (a row of 31); rest 437 <- 435-436 | one more line per 31 rows; rest in the lower boxes, small map centred |
| Planets list | 421 <- 366-420 (a row of 55); rest over the 8 rows, 45+55i <- 43+55i, 44+55i; panel 130 <- 118-129; bar 440 <- 400-439; rails 290 <- 260-289 | one more planet per 55 rows, else rows up to 7 higher; the small map |
| Fleets | cells 292 <- 232-291 (a row of 60); rest: plate laid at 372; data panel 440 <- 380-439; divider 300 <- 284-298; rails 330 <- 300-329 | one more row of ships per 60 rows; the data panel |
| Leaders | the four gaps 143+109i <- 240-251; system 170 <- 150-169; map 380 <- 360-379; ship page 135 <- 75-134; rails 300 <- 260-299 | space between the four, both pictures on the right, ship rows |
| Race relations | 147 <- 144-146, 254 <- 251-253, 360 <- 357-359 | the three spaces between the plates |
| Race report | left border 400 <- 370-399; left box 310 <- 300-309; field 380 <- 350-379 | the green field |
| Information | rail 330 <- 310-329; finance plate 341 <- 335-340; field 385 <- 364-384 | the green field; the bars keep their size |
| Ship design | 272 <- 262-271 and 415 <- 403-414 | both lists |
| Build | sides 14 <- 10-13; middle 180 <- 160-179 | all new rows are sky; the names keep their distance from the top |
| Colony | sky at 161, below the panel | sky; panel and title stay at the top, buttons and troops at the bottom |
| Battle | none: more cells | the field, 3 cells for 60 rows; the panel stays at the bottom |
| Pipe frame and grid | left 250 <- 226-249; right 236 <- 212-235; grid in its period of 42 | the grid; contents move down by half, title and buttons stay on the frame |
| Hall of fame | table: before each of the ten lines, 1 row repeated; wall 432 <- 420-431; pipes 330 <- 306-329; corners 384 <- 360-383 | lines of the table become higher; the wall below the feet of the statues |
| Score | frame as hall of fame; field before the sum | the space before the sum |
| Encyclopedia, tree, replay, settings, key list | none: the program builds these frames itself from parts | lines of text; the replay's map |

## Painted scenes

They have no pattern. Tried and looked at:

| Scene | Way | Not taken |
|---|---|---|
| Main menu | the painting stands at the bottom, title and menu move down with it; above, the space goes on with stars from the same painting, the cables of the station and the nebula fade out within 90 rows | mirror image (a second station) |
| Landing, ground combat, colony, build | the ground stays at the bottom, the sky gets the rows and the program draws its stars there; titles and boxes stay at the top | more ground: its pattern gets smaller with the distance |
| Audience, invaders' room | mirror image above and below, half of the rows each, dark after 240 rows as at the sides: the ceiling closes like a vault, the floor shines | all rows at one side |
| News, council | mirror image below only: it reads as a polished floor. The studio's screen and the ceiling of the hall end at the upper edge and must not come twice | half above |
| Videos | unchanged: the largest whole number that fits the window, black around | anything continued |

The mirror image is taken from `Screen::side_picture()`, without texts and heads. `draw_mirror` can already do rows; only the place of the
picture (middle or top) is new. The council was judged on older pictures of the program and the invaders' room not at all: no script reaches them yet.
No taller pictures were made of the score screen, encyclopedia, tree, replay and popups either; their entries follow from the parts they share with others.

## Largest good size

| Kind | More rows | Columns | Beyond it |
|---|---|---|---|
| Galaxy map, replay | any (tried 600) | any (tried 1920) | - . The whole galaxy looks small on a very large canvas: the whole view then starts one zoom step nearer |
| Pipe frame with grid | any (tried 600) | any (tried 1920) | - . The frame stays at the edges, contents in the middle |
| Battle | 1000 (the field has 68 rows of cells) | 1620 (81 columns of cells) | field in the middle, space goes on; the panel fills the width |
| Main menu | 240 | 1706 | at 1920x1080 it looks empty: painting and frame in the middle, stars around |
| Colonies, planets, fleets | 240, by whole rows also more | 1280 | in the middle on the darkened star field |
| Information, report, ship design, encyclopedia, tree | 240 (much empty field) | 1280 | the same |
| Colony, landing, ground combat, build | 240 | 1280; the continued picture has 1520 | the same |
| Leaders, hall of fame, score | 120 (at 240 the spaces are larger than what they part) | 1280 | the same |
| Race relations | 60 good, 120 airy, 240 falls apart | 1280 | the same |
| Audience, council, news, invaders | 240 above or below | 240 at each side | the mirror image fades into the darkened star field instead of into black (not tried yet) |
| Popups | keep their size | keep their size | - |

A layout says its limit itself: `Screen::largest_canvas()` returns columns and rows; the stack gives the screen the smaller of canvas and limit.
The surface is then smaller than the stage, and `ui::Backdrop` draws the star field around it. This is today's code for 4:3 screens on a wide window,
so nothing new is needed for "beyond the limit". A step at which every screen is at its limit is still allowed; the setting's text
says that menus do not grow any further.

Rows can be **used** later, as options: more space for the detail boxes of the colonies list, larger portraits with skills of the leaders, more races
than seven plates without scrolling (#163), a longer build queue, texts of the fleet's ships in the empty data panel, the message log beside the map.

## Popups, mouse, help, scripts

- **Popups** get a 640x480 frame as today, now with a top as well: `frame_y()` = half of the new rows. `ScreenStack` subtracts both parts from the
  mouse position in all places that use `frame_x()`; `map_frame_shift` also gets rows, so a star's box follows a star at the new top or
  bottom. Boxes that belong to a place on the screen (build choice, colony menus) take their shift from the layout of the screen below.
- **Click and help areas:** each `*Layout`/`*Places` gets a function for rows beside the one for columns, from the same cuts as the picture. A
  rectangle that spans a cut grows. Drawing, clicking, hovering and `ScreenHelp` use the same function, so they cannot differ.
- **Pointer, tooltips, messages, larger boxes:** read the size of the surface instead of 480. 480 or 1280 stands in about 70 files (not
  each one is a screen height); step 1 replaces the ones that mean the height of the canvas by `kScreenSize.h` or the canvas height.
- **Tools:** `--canvas-height N` (480 or more, needs `--canvas-width`, not with `--classic`); `--canvas-width window` takes both from the window. The limit
  of 1280 for `--canvas-width` goes. Without these options scripts and `--snap` stay at 640x480; with `--canvas-width` alone at 480 rows.
- **Change while running:** the stack lays out again as it does today for the width; screens keep their list position and the map its centre.

## What stays equal

- The 420 comparisons and all snapshots run without the new option: 640x480, code path of today. `make_tall_picture` with 0 rows returns its input;
  a test for every layout checks "0 rows = same pixels, same rectangles, same help areas".
- Classic: `uses_wide_stage` is false, so canvas and stage are 640x480 whatever the settings say. A test sets every value of the setting in Classic
  and compares the picture byte by byte.
- The rules' own view in a battle (32 x 18 cells) stays; only `TacticalCamera` gets rows, as it has columns.
- New tests per screen: at 0, 45, 53, 60, 120, 240 rows each new row equals its source row; every button is hit in its middle and at its corners.

**Main menu, decided 2026-12-23 (S67):** not the taller wide menu of step 8, but the original picture in the middle, enlarged to the full height of the
window; the frame goes round the window; stars, nebula, a planet and a moon by our own generator, in the colours measured at the edge of the player's
picture, fill the sides; the menu comes in from the right edge with its original arm. Remake only.

## Steps

Each step can be merged alone. Until step 9 the height is used only with `--canvas-height`; a screen without its own cuts reports 480 rows as its
limit and stands in the middle, so no half-finished screen is ever seen.

| Step | Content | Effort |
|---|---|---|
| 1 | Height in canvas, surface, stack (`frame_y`), stage, pointer; `--canvas-height`; `largest_canvas()`; `RowInsert` and `make_tall_picture` with tests | L |
| 2 | Pipe frame and grid (all screens of a new game, rules, multi-player) | M |
| 3 | Galaxy map with panel, map boxes, replay | M |
| 4 | Colonies list, planets list, fleets | M |
| 5 | Leaders, races, report, information, ship design, encyclopedia, tree | L |
| 6 | Landscapes: colony, build, landing, ground combat | M |
| 7 | Battle: rows in the camera, panel at the bottom | M |
| 8 | Main menu, score, hall of fame, mirrored scenes | M |
| 9 | Automatic rule on, 1920x1200 at a whole number; test by a separate agent at every window of the table | S |
| 10 | Chosen step (#454): columns beyond 1280 for map, grid, battle, main menu; setting with the steps that fit | M |

Order: 1, then 2 to 8 in any order or side by side, 9, 10. Step 10 needs the map, grid and limits, not all the others.

## Running work in the same files

| Issues | Touches | Advice |
|---|---|---|
| #437 scroll the map at the edge, #435 #432 galaxy size and shape | `galaxy_map`, `map_zoom`, `map_layout`, options screen | merge them before step 3; the edge of the window must come from the canvas height, not 480 |
| #436 sorting the colonies list | `colonies_list_screen`, `wide_lists` | before step 4; its new buttons lie in the sort bar at the bottom and move with it |
| #347 #348 #374 battle | `tactical_screen`, `tactical_panel` | before step 7 |
| #409 planets list, #412 save names | one place each | any time |
| #413 corners of larger boxes | `box_zoom` | before step 1, which changes the same frame code |
| #454 size of the display | `scaling`, settings | the setting may come first with today's 480 rows; its smaller steps need steps 1 to 8 |
