# Accessibility (#297, #463)

One choice for the kind of colour blindness and seven switches of the Remake on one page of the settings (F10,
"Accessibility"), all off by default, forced off in Classic. They change only what is drawn: no rule, no random draw, nothing
a save holds. The first start offers the same lines on the page after the import. For players: the website's page
"Colour blindness".

| Key in `openmoo2.ini` | Switch | Effect |
|---|---|---|
| `access_signs` | Signs beside the colours | a shape per empire colour, a letter per star class, dashed lines for foreign or refused |
| `access_line_colours` | Blue and orange lines | blue for own / possible, orange for foreign / refused (lines and map marks) |
| `access_large_boxes` | Larger boxes | small boxes, messages and tooltips at two or three times their size, clicks included |
| `access_messages_stay` | Messages wait for you | the program's own messages and the result of a boarding or raid stay until a key or a click; a battle on AUTO waits for it |
| `access_calm` | Calm pictures | no blinking and pulsing highlights; the pointers of the races stand still (#2426), unless "Moving pointers" says always (#2936); flashes in battles weaker (`CalmFlashes`); films and moving scenes go on |
| `access_no_fades` | No fades | screens change at once (wins over the fade speed, whose row is dimmed then, #1552) |
| `access_epilepsy` | Epilepsy friendly | nothing measured flashes more than twice a second over a large part of the picture; shields and webs flow instead of flickering; includes `access_calm` ("Epilepsy friendly" below) |

## One choice for colour sight (#463)

The first line of the group, key `access_colour_sight`:

| Choice | Value | `access_signs` | `access_line_colours` |
|---|---|---|---|
| no help (default) | `normal` | off | off |
| red-green | `red_green` | on | on |
| blue-yellow | `blue_yellow` | on | off (green and red stay far apart, 58) |
| no colours at all | `none` | on | off (blue and orange are equally bright, 4) |
| own choice (shown, not offered) | `own` | as set | as set |

- It only sets the two switches; both stay and can be changed afterwards. When they no longer fit the choice, the line says
  "own choice" (off / off is "no help", on / on "red-green"). The other four switches are not touched.
- In the file a kind of colour blindness wins over the two lines of the switches; with `normal` and `own` they count, so
  files from before the choice mean the same as ever.
- Both kinds of red-green blindness need the same help, so players need not know which one they have.
- The 13 colours are the same for every choice: one search covers all kinds, and players in one game speak of the same colours.

Code: `ColourSight`, `choose_colour_sight`, `fit_colour_sight`, `apply_colour_sight` in `core/access_settings.hpp`.

## Where only a colour told something

| Place | What the colour said | With `access_signs` |
|---|---|---|
| galaxy map: star names, shared names | the owner(s) | the owner's shape(s) left of the name |
| galaxy map: line under a name | whom the star is promised to | that shape at the end of the line |
| galaxy map: fleet icons | the owner | the shape on the side of the icon away from its star (in transit: lower left), so the star stays free at every size (#482) |
| galaxy map: stars | the star's class | a letter: B blue, W white, Y yellow (German G), O orange, R red, N brown |
| galaxy map: movement and trip lines | own / foreign, possible / refused | foreign and refused dashed |
| new game: the banners | which colour one takes | the shape on every banner and the colour's name under it |
| small star maps of the planets list, the colonies list, the fleets and the leaders screen, a monster's demand | the owner of a star | the shape in the star's colour instead of the cross |
| fleets and leaders screen: small map | owner of the icons, the same lines | shape at the icon, on the side away from its star; dashes |
| planets list | a colony of another empire | the shape in the upper left corner of the row |
| report on another race | a technology the viewer does not have | `(-)` behind the name |
| fleets screen and ship window: special systems | damaged | a cross before the name (orange with `line_colours`) |
| fleets screen: bar of a damaged ship | the lost part | a thin line |
| information screen: race statistics | the empire's colour on the map | the shape beside the heading |
| information screen: columns of the expenses | which column is which | the same number on the column and on its line of the legend |
| star box and leaders screen: ships in orbit | the owner | the shape at the ship |
| one-computer game: whose turn is next | the empire's colour | the shape beside the banner |
| star box: colony flags | the owner | the shape at the flag |
| colony screen: planet lines of the system panel | the owner | the shape left of the line |
| information screen: history curves and their legend | which empire | shape at the legend and at the curve's end, three dots from its white shape to the name and to the line, two from its black rim (`kSignRoom`, #2514); a name that would reach the sign on its right gets smaller letters; shapes that would cover each other stand four side by side (three where the page ends), the next rows in turn above and below, as far as the graph reaches; a lit curve's shape stands alone at its own end (#2301) |
| races screen: portrait frames | the empire's colour on the map | the shape in the portrait's corner |
| audience: star map dots | the owner | the shape on the dot |
| colony screen: list of the targets of colonists | a blockaded colony or one with the plague | "! " before the name (orange with `line_colours`, #1598) |
| ship window: rounds a torpedo tube loads | which are still to wait for | an empty frame instead of a full square (#1599) |

The shapes: filled square, triangle up, diamond, ring, plus, cross, triangle down, two bars, for the colour numbers 0 to 7,
white with a black rim (on the small maps in the star's colour). Five more for the empires 9 to 13 (#434, #616):
triangle left, triangle right, hourglass, letter H, four dots. Monsters and stars without an owner have none:
their picture numbers are 8 to 15, those of the new colours 16 to 20 (`sim::picture_colour`).

Not changed, because something else says it too: negative figures (a minus sign), the overlay marks of the map (an arrow
up, an arrow down, two lines, "!"), blockade and plague (a word), leader states (a text), what a leader brings
("(known)"), the planets list's answers (a text), why a ship cannot be refitted (a text), the figures of the colonies list (a sign), the colonies list's shipped-in food (a ring round the icon). The monsters and invaders have icons of their own.
Only brighter or darker, which every eye tells apart: the row under the pointer, the chosen heading, items a colony cannot build, systems
that do not fit into a design, locked settings.

## In the battles

The space battle, its boxes, the ground battle and the popup over a beaten colony. No switch of its own.

| Place | What the colour said | What the switches add |
|---|---|---|
| battle map: ships, the colony | the side they fight for | `signs`: the empire's shape in the lower left corner of their cells; none for monsters, none for a hidden ship the player may not see; a captured ship takes its new side's |
| battle map: fighter stacks | the side | `signs`: the shape at the stack |
| portraits of the panel | the side of the ship shown | `signs`: the shape in the lower right corner of the window |
| radar: ship blobs | the side (ramp of the pictures) | `signs`: ships that are not the viewer's are diagonal crosses, the viewer's stay squares |
| weapon and systems lists | brighter green: reaches the target; red: out of order; the third shade: spent or switched off | `signs`: a triangle, a cross or a ring left of the line; `line_colours`: blue, and orange for out of order |
| word over a ship that cannot move | red | `line_colours`: orange |
| damage bars | how much is lost (grey instead of colour) | `signs`: the lost part is a thin line |
| ground battle: headings of the two boxes | the empire | `signs`: its shape left of the heading |

With `calm`: the picture of a technology in the encyclopedia stands still (#2471), the current ship's blob on the radar no longer pulses (four white corners say which one it is), the ring
round the selected ship and the missile warning stand still, the lights of the warning box before a battle are held.
Explosions, beams, shields and reflecting fields (and in the ground battle the rifle beams and explosions, over a
colony the bomb hits) are drawn at 55 percent over what lies under them: all of them are still there, and the damage
numbers, sounds and timing are as ever. The palette entry for such a pixel keeps the flash's hue, is not brighter and
not much paler; where the palette has none near the mix, the flash's own colour stays. It is chosen from the colours
the picture ends up with (a volley sets the beams' colours after the effects are drawn).

With `large_boxes`: the options panel, the boarding box, the report of a boarding or raid, the questions and messages of
a battle, each where it fits (the options panel also at 640 columns, the others on a wide canvas).

Left as they are, because shape, place or words say it too: the two boxes of the ground battle and its troops (attack
left, defence right; each side stays in its half), the troop icons and names, the damage numbers (what the shield took
stands 20 pixels to the left), missiles and torpedoes (the same pictures for both sides, their direction says where they
go), the radar's dots for stacks (one colour for all), the move boxes and the grid, the shield arcs (letters), the
outlines of a shield in the portrait (a side that is gone has none), pressed buttons and tabs (brightness), the pointer
(its own pictures), the landing scene (one side only) and the target window before a battle. Engines, planets and
portraits go on moving.

Code: `ui/battle_access.*`; one call at each place in the battle's drawing.

## Colours

Green and red of the original are hard to tell apart for red-green blindness; blue and orange stay apart for all three
common kinds. `tests/ui/access_test.cpp` computes it: the colours as simulated for protan, deutan and tritan sight
(Machado et al. 2009, full severity), then their distance in CIELAB. A saturated green and red: far above 80 for normal
sight, under 30 for deutan; every step of the blue and orange pattern: above 40 for all four.

The eight empire colours themselves cannot all be kept apart by colour for such eyes; that is what the shapes are for.

[`original/tools/colour_sight.py`](../../original/tools/colour_sight.py) shows any picture as seen with red-green (both kinds),
blue-yellow and total colour blindness and measures distances. Same simulation (total blindness: luminance of BT.709), but
the newer distance CIEDE2000, whose numbers are smaller than those of the test: under 10 small things are easily confused,
above 20 they are far apart. All numbers below are CIEDE2000. The line colours on the map:

| Pair | normal | red weak | green weak | blue-yellow | no colours |
|---|---|---|---|---|---|
| green and red of the original | 60 | 26 | 12 | 58 | 16 |
| blue and orange (`line_colours`) | 50 | 53 | 57 | 53 | **4** |

So blue and orange are the right help for red-green blindness only. Without any colour sight they are equally bright and
worse than the original's; the dashes of `signs` help there.

## Review of all screens (#463, 2026-12-23)

Captures of the program at 960 columns with all map overlays, with and without `signs` + `line_colours`, seen through the
tool, and the drawing code. The ten places it found are solved and stand in the table above. Judged by the code: the voting
room (leaders by picture and name, votes in words, no empire colours) and the box of a ship refit (a ship that cannot be
refitted says why in words). For green-weak eyes red, brown and green become nearly the same olive, and blue and purple the
same blue.

Looked at and fine, because a word, sign, place or number says it too: negative numbers everywhere (minus), the message log
(a letter and a number per kind), the technology tree (`+ > - x`), the overlays (arrows, `!`, `?`; own scan range solid,
ship range dotted), the mood bar of the races screen (place of the knob), leaders for hire (words), the notes of the
planets list and the fleet box (words), replay (the map with its shapes), encyclopedia, search, notes, key list, settings,
research, turn summary, build lists, colony, game menu, news, score, ground battle and landing.

## Colours of the empires 9 to 13 (#434, decision S62)

New colours only; the shapes stay an option. Search: `colour_sight.py`, the largest smallest distance (not by eye) to the
eight colours of the names on the map, to the grey of names without an owner and to each other, for normal, red-weak,
green-weak and blue-yellow sight. For normal sight also to the stronger tones the eight empires have on the information
screen, the races screen and the small maps, else a new blue or violet looks like an old empire there. Lightness L* 48 and
more (the old eight: 37 to 74). Candidates: a grid of colours, for d the map's palette; a, b and d weigh normal sight more.
Without any colour sight 13 colours cannot be told apart (distance under 1): only the shapes help.

| Set | Colours 9 to 13 | normal | red weak | green weak | blue-yellow | other screens |
|---|---|---|---|---|---|---|
| the old eight among themselves | | 13.5 | 5.7 | 4.3 | 8.7 | |
| a, light and clear | `68FFFF` cyan, `98FF38` lime, `CC98FF` lilac, `FF9898` salmon, `FFFFCC` cream | **21.4** | 12.7 | 13.3 | 11.6 | **18.5** |
| b, full colours | `00FFC0` turquoise, `20C0FF` sky blue, `8060FF` violet, `FF8080` salmon, `FFC060` apricot | 15.5 | **14.8** | 13.1 | 11.0 | 15.7 |
| c, first for colour-blind eyes | `00C080` sea green, `80FF00` lime, `E0FFFF` ice, `FFA0FF` pink, `FFFFC0` cream | 16.5 | **14.8** | **14.8** | **14.0** | 14.1 |
| d, only colours the map has | `00FF00` green, `B2E3FF` light blue, `D396D3` mauve, `DB867D` salmon, `FFEFB2` cream | 17.8 | 7.7 | 10.7 | 11.3 | 15.5 |

Each number is the smallest distance of a new colour to any other. In every set the new colours are farther from everything
than the old eight are from each other. **Decided (S71): a.** The table is `ui/empire_colours.hpp`;
`tests/ui/empire_colours_test.cpp` measures it against the numbers above.

**Reaching them (#616).** Every screen has palette entries that no picture, pointer or text of it uses, enough for exact main
tones; only the colony screen has just two. Which, how near the others come and the distances measured on each screen stand in
[`more-empires.md`](more-empires.md) section 4.3. For red-weak eyes lime equals the bright yellow of the races and report
screens: there the frame's portrait and name, and the shapes, tell who it is.

## Larger boxes

A box over a screen is drawn as ever, its painted pixels are found and shown at a whole-number zoom (2 or 3) round its
middle (not the see-through corners outside its outline, there the screen below stays at its own size), when that fits into the picture (640x480, wider on a wide canvas). Clicks and the pointer are mapped back. Only
boxes that have their own clicks: help, question, notice and warning boxes, messages with a title, the key list, tax and
freighter box, planet choice, summaries over the map, leader notice and offer, research help, the reports of a combat, a
bombing and a scrapping, garrison, a monster's demand, battle question, the box while turns run (#1602), a leader who speaks in a campaign, the question before a save is deleted (#2976), the note behind the orders of a mod (#3042; its list, which is higher, where twice its size has room). The words in the rooms of a campaign (#1937) have letters of double size instead, on every canvas. The goals of a campaign (#2927), beside the map
and in their window, have larger letters in the same room instead. The page after a map of a campaign (#2929) is enlarged from 1032 columns on, where twice its size has room; else it has larger letters, too. The card at
the end of a campaign stays as it is: it is a table that fills the picture. Windows with lists
(notes, search, build lists, settings), the star box, the fleet panel and the boxes of the ship design (weapons, special systems, shields, computers, the picture beside them) stay. A help text of the usual width has room for this
only on a wide canvas. A smaller picture size (#454, [`tall-screens.md`](tall-screens.md) "Step 10") gives more room: a large map, and boxes that
stay as large as before. Code: `ui/box_zoom.*`, `ui/screen_stack.cpp`.

**A message inside a screen** (#1603): the planets list, the ship design, the two race sheets and the score screen draw their
warnings themselves. `Screen::inner_box` hands the open one to the stack, which lays it enlarged over the small one. Any click
closes these and does nothing else: the stack takes the whole screen for one field while such a box is open, so what lies
under it is not clicked. The same holds for the box after a boarding, with this switch or with waiting messages. Without the
switches, and in Classic, the click on the planets list's warning goes on to the list, as in the original.

**Messages and tooltips** (#893) are as many times larger as the question boxes: twice at 640 columns, three times from about 940 columns
and 680 rows on. A tooltip stands below, above or beside the thing it explains, never on it (the thing = the points with the same
text). A message stands at the upper edge, or above the button bar when it would cover the fleet panel or the star it names.
Without such a place both keep their small size. Code: `tooltip_place`, `message_place` in `ui/comfort_layer.*`.

## Calm pictures

Held still: the pulse of red figures, of the chosen entry in lists, of research and refit, the glow of marked star
names, the brackets and boxes that flash, the blinking fleets of the galaxy map, the small maps and the star box, the star of the chosen
row on a small map, the letter of the ship to send, the blinking of colonists and buildings under the pointer, the red colony
title, the arrow at the own planet, the row just entered in the hall of fame, the lights of every red warning box, the cursor
of a name (#1596, #1597). Animations that are pictures (planets, portraits, videos, scenes, battles) go on, also the lines of
movement (their direction is the course), the roll of names in the main menu and a box that opens.

**Held still must not mean lost.** Something held is held at a step that stands out. Where a blink alone says which one is
meant (fleets, the star of a row), four white corners stand round it: `draw_held_mark`. The star a step of the tutorial speaks of has a steady ring of light
(`draw_star_ring`, #2463), for the map neither moves to it nor lets it blink. Light round every marked place is a switch of its own
(`tutorial_light`, #2501, [`tutorial.md`](tutorial.md)); it stands still here.

`tests/app/calm_data_test.cpp` opens screens with the player's data, goes over each with the pointer and compares the pictures
of a second. Only the places its table names may change: turning planets, a black hole. It covers the map, star box, fleet
panel, research box, game menu, the lists, colony, building, leaders, races, information, report, ship design with and without
a warning, the window of a ship, the hall of fame and the pages of a new game. **Not covered, so a new blink there is not
found:** the main menu, battles and what belongs to them, council, audience, news, films, score, several players, settings and
the program's own lists. Someone who adds a screen adds it to that table.

## Epilepsy friendly

A switch of its own (#2498, #2641), off by default, never in Classic. Shields and burning webs keep the original's pictures, but these flow into each other instead of
being switched. No rule, random draw or sound changes, and no length of a battle up to 200 percent animation speed (more counts as 200, see below). Its text promises no
medical safety, and nothing here or on the website may.

The measure is the guideline WCAG 2.3.1: at most three flashes a second over a quarter of a view (`tests/flash_check.hpp`). A second, smaller view stands for a
large monitor close by. The goal of the switch is stricter: at most two, in both views. Three places were over the guideline; everything else that was measured (films,
scenes, talks, ground battles, bombs, all other weapons, replay, quick changes of the screen) is under it and stays as it is.

| Place | As the original has it | With the switch |
|---|---|---|
| shield of a planet under fire | ten pictures; 5, 6 and 7 repeat while shots arrive, and with each return to 5 the white spot jumps back to its full light, six times a second | the same pictures, each flowing into the next in 12 ticks of the 60 a second |
| burning web round a caught ship | four balls of flames with nothing in common: as bright as a whole, but in every change a quarter to a third of the places go from light to dark or back | the same four, flowing in the same way |
| the web when it opens | twenty pictures, the last six whole balls of flames | followed softly; the first whole one stays until the web round the ship has taken its place (all six mixed are one brown) |
| game menu closed and opened again within a second | rolls, its bright rows pass the same place | rolls as well, but rests 55 ticks between two ways (`kGameMenuRest`) |

Code: `ui/soft_effects.*` (mixing and following), `SoftWays` there holds all numbers in one place; the drawing asks `soft_effects()` first, so without the switch nothing of it runs.

- **Mixed by light:** the pictures are drawn one by one as ever, added up in linear light and put back as the nearest colours of the palette, the hue before the light (else dark orange turns grey). The
  beams' colours (144 to 175) are never taken, for they change with every volley.
- **Each place keeps its light:** in a row that repeats, the light round a place (4 pixels) is brought 60 percent of the way to its mean over the row, so what moves is the shape.
- **A clock of its own** (`access_clock`, 60 ticks a second), not the battle's, which runs faster on AUTO and with faster animations.
- **A shield knows its end:** the plan of a volley says how many pictures it lasts (`TacticalBeamOp::left`), so it begins with its last pictures early enough. The battle never waits for it.
  The shields of ships and the field that throws a beam back follow the same rule.
- **Not dimmed any more:** shields and webs have their full light. All other flashes of a battle stand at 80 percent (`access_flash_percent`), 55 with "Calm pictures", also when both are on.
- **The menu's rest costs no input that counts without it:** a click counts for what is seen. Before the panel has come it goes to the screen below; while the panel waits to go, one on it is its own, and it
  stays open, and one beside it goes to the screen below at once. Letters and clicks for a panel that is still coming wait until it is open. Of G and Escape the last one counts. While the panel moves without a
  rest before it nothing counts, as without the switch. Left: a button that is pressed during the rest and let go after it has ended can be lost.
- `access_look().calm` is true with this switch; the player's own `access_calm` stays as it was set.
- The speed of the animations counts as 200 percent at most: only the settings file takes more, and there a shield comes and goes too often.

**Measured on 2027-01-01** with the player's data, a picture for each of 60 ticks a second: flashes a second over more than a quarter of a view (the worse of the two views) /
the largest part of a view that flashed more than three times (limit 0.25) / the same for the near view. The worst of all cases.

| What | Without, 100 % | Without, 200 % | With, 100 % | With, 200 % |
|---|---|---|---|---|
| shield, ten kinds of planets in five sizes, volleys of 1, 3 and 8 shots (70 cases) | 5 / 0.29 / 0.55 | 9 / 0.31 / 0.57 | 1 / 0.01 / 0.02 | 2 / 0.04 / 0.07 |
| ten large ships in webs, 640 columns and 21:9 | 13 / 0.31 / 0.27 | 5 / 0.26 / 0.23 | 1 / 0.00 / 0.01 | 2 / 0.02 / 0.03 |
| four ships in webs beside a shield under fire, on AUTO, 21:9 | 13 / 0.16 / 0.32 | 10 / 0.17 / 0.32 | 1 / 0.00 / 0.00 | 1 / 0.00 / 0.01 |
| game menu opened and closed eight times as fast as the keys come | 7 / 0.68 / 0.68 | 5 / 0.26 / 0.32 | 2 / 0.00 / 0.01 | 2 / 0.00 / 0.00 |

- **Single small places flash more often, up to seven times a second:** in the shield test these are the beams and their hits, on 6 percent of the near view; with a shield that cannot be seen they are the
  same. In the web test the ball of a new web flies through; it belongs to the battle's own pictures.
- **Jumps of the view (#2876, #2924):** on AUTO the view goes to a ship that shoots and back to its target after 3 pictures of 60 a second (at 200 percent 1 or 2), as the original does in two whole pictures. Three of them in a second were the third
  flash over a quarter of a view. With the switch each place is seen for 20 ticks, a third of a second, at the least (`TacticalScreen::view_rests`); without it nothing changes.
- **How long a shield is seen:** at 100 percent it goes with the original's, only a faint rest fades for up to a fifth of a second. With faster animations it is seen as long as at 100 percent (33 ticks), so up
  to about a quarter of a second longer than the battle's picture and the faint rest; gone with it, single shots at 200 percent would flash three times a second.
- **Time:** ten webs in a hidden window of 5120x2160 with the real clock: as many pictures in the same time with and without, and one turn of the monitor in about 4100 missed in both.

`tests/app/flash_data_test.cpp` measures the three places with the switch on, at 100 and 200 percent and in a wide picture, and that each is over the limit
without it. `tests/ui/soft_effects_test.cpp`: without the switch every dot is the original's, at any time. `tests/app/flash_measure_test.cpp` measures by hand, also with other numbers.

## One mouse button

Ctrl + left click is a right click everywhere in the Remake (#1601, `app/one_button.hpp`): turning a ship in a battle, the
window of a ship, the facts of a planet and every explanation. The press decides, its release belongs to it. No switch: the
left button had no other meaning with Ctrl. Classic keeps the original's buttons.

## Code

`core/access_settings.hpp` (the choice and the table of switches), `ui/access.*` (what the drawing asks), one call at each place.
