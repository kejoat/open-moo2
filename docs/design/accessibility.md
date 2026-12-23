# Accessibility (#297, #463)

Six switches of the Remake in one group of the settings (F10, "Accessibility"), all off by default, forced off in
Classic. They change only what is drawn: no rule, no random draw, nothing a save holds. The first start offers the same
switches on the page after the import.

| Key in `openmoo2.ini` | Switch | Effect |
|---|---|---|
| `access_signs` | Signs beside the colours | a shape per empire colour, a letter per star class, dashed lines for foreign or refused |
| `access_line_colours` | Blue and orange lines | blue for own / possible, orange for foreign / refused (lines and map marks) |
| `access_large_boxes` | Larger boxes | small boxes at two or three times their size, clicks included |
| `access_messages_stay` | Messages wait for you | the program's own messages stay until a key or a click |
| `access_calm` | Calm pictures | no blinking and pulsing highlights |
| `access_no_fades` | No fades | screens change at once (wins over the fade speed) |

## Where only a colour told something

| Place | What the colour said | With `access_signs` |
|---|---|---|
| galaxy map: star names, shared names | the owner(s) | the owner's shape(s) left of the name |
| galaxy map: line under a name | whom the star is promised to | that shape at the end of the line |
| galaxy map: fleet icons | the owner | the shape on the side of the icon away from its star (in transit: lower left), so the star stays free at every size (#482) |
| galaxy map: stars | the star's class | a letter: B blue, W white, Y yellow (German G), O orange, R red, N brown |
| galaxy map: movement and trip lines | own / foreign, possible / refused | foreign and refused dashed |
| fleets screen: small map | owner of the icons, the same lines | shape under the icon, dashes |
| star box: colony flags | the owner | the shape at the flag |
| colony screen: planet lines of the system panel | the owner | the shape left of the line |
| information screen: history curves and their legend | which empire | shape at the legend and at the curve's end |
| races screen: portrait frames | the empire's colour on the map | the shape in the portrait's corner |
| audience: star map dots | the owner | the shape on the dot |

Places that have no help yet stand in "Review of all screens" below.

The shapes: filled square, triangle up, diamond, ring, plus, cross, triangle down, two bars, for the colour numbers 0 to 7,
white with a black rim.

Not changed, because something else says it too: negative figures (a minus sign), the overlay marks of the map (an arrow
up, an arrow down, two lines, "!"), blockade and plague (a word), leader states (a text), the planets list's answers (a
text), the colonies list's shipped-in food (a ring round the icon). The monsters and invaders have icons of their own.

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

With `calm`: the current ship's blob on the radar no longer pulses (four white corners say which one it is), the ring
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
tool, and the drawing code. Not captured, judged by the code only or open: the order of players in one-computer games, the
voting room, a damaged ship, the box of a ship refit. Places where a colour still stands alone:

| No. | Place | What only the colour says | Help today | Missing |
|---|---|---|---|---|
| 1 | new game: choice of the banner | which colour one takes; nothing names it | none | the shape on each banner, the colour's name under the pointer |
| 2 | small star maps of the planets list, the colonies list, the fleets and the leaders screen | the owner of a star (a cross of 5 pixels) | fleets screen: only the fleet icons | the shape instead of the cross for owned stars, or the owner's name under the pointer |
| 3 | planets list, 640 columns | a colony of another empire (row in its colour) | the wide list has a column with the owner | the shape left of the planet's name |
| 4 | report on another race: list of technologies | brighter = the viewer does not have it | none | a sign before the line, as in the technology tree (`+`, `-`) |
| 5 | fleets screen and ship window: special systems | red = damaged | none (the battle panel has a cross) | the same cross, and `line_colours` |
| 6 | fleets screen: bar of a damaged ship | green left, red lost | none | the lost part as a thin line, as in the battle |
| 7 | information screen: names on the race statistics | the empire's colour on the map | shape only on the history page | the shape beside the heading |
| 8 | information screen: stack of the expenses | which part is which | the percentages stand in the legend | thin lines between the parts, in the order of the legend |
| 9 | leaders screen and star box: ships in orbit | the owner | the shape at colony flags, not at ships | the shape at the ship |
| 10 | all places with shapes | empires 9 to 13 (#434) | eight shapes | five more shapes |

Worst are 1, 2 and 4: nothing else on the screen says it. For green-weak eyes red, brown and green become nearly the same
olive, and blue and purple the same blue.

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
than the old eight are from each other. **Recommended: a** (the owner chooses).

**Reaching them.** Set d is made of entries of the map's palette. The others need exact entries: rounded to what the map
has, a falls to 18 / 8 / 11 / 9, b to 14 / 9 / 7 / 10 and c to 8 / 7 / 4 / 8. The entries 131, 132, 133, 170, 174, 175, 176,
179 and 190 are used by no picture of the two map archives, enough for the five main tones; the darker and lighter steps of
the icons take the nearest entries. *Hypothesis* until a check over all texts, lines and boxes that open over the map. The
other screens have palettes of their own and need the same check; rounded there, every set is weaker (a on the races
screen 17 / 9 / 7 / 9).

## Proposal: one choice for colour sight (#463)

One line on top of the group "Accessibility" and on the page of the first start, key `access_colour_sight`:

| Choice | Value | `access_signs` | `access_line_colours` |
|---|---|---|---|
| no help (default) | `normal` | off | off |
| red-green | `red_green` | on | on |
| blue-yellow | `blue_yellow` | on | off (green and red stay far apart, 58) |
| no colours at all | `none` | on | off (blue and orange are equally bright, 4) |

- It only sets the two switches; both stay and can be changed afterwards. When they no longer fit the choice, the line says
  "own choice". The other four switches have nothing to do with colours and are not touched.
- Both kinds of red-green blindness need the same help, so players need not know which one they have.
- The 13 colours are the same for every choice: one search covers all kinds, and players in one game speak of the same colours.
- Classic: forced to `normal`, as all switches.

Five more shapes, different in outline from the eight: triangle to the left, triangle to the right, hourglass, letter H,
four dots.

**Steps:** (1) the places 1 to 9 and the five shapes; (2) the choice with settings file, first start, texts in English and
German and the wiki page; (3) the new colours with #434, and a test that measures them as `tests/ui/access_test.cpp` does.

## Larger boxes

A box over a screen is drawn as ever, its painted pixels are found and shown at a whole-number zoom (2 or 3) round its
middle (not the see-through corners outside its outline, there the screen below stays at its own size), when that fits into the picture (640x480, wider on a wide canvas). Clicks and the pointer are mapped back. Only
boxes that have their own clicks: help, question, notice and warning boxes, the key list, tax and freighter box, planet
choice, leader notice, research help, combat report, battle question. A help text of the usual width has room for this
only on a wide canvas. Code: `ui/box_zoom.*`, `ui/screen_stack.cpp`.

## Calm pictures

Held still: the pulse of red figures, of the chosen entry in lists, of research and refit, the glow of marked star
names, the brackets and boxes that flash, the blinking fleet of the small maps, the blinking of colonists and buildings
under the pointer, the red colony title. Animations that are pictures (planets, portraits, videos, battles) go on.

## Code

`core/access_settings.hpp` (the table of switches), `ui/access.*` (what the drawing asks), one call at each place.
