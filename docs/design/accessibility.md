# Accessibility (#297)

Six switches of the Remake in one group of the settings (F10, "Accessibility"), all off by default, forced off in
Classic. They change only what is drawn: no rule, no random draw, nothing a save holds. The first start offers the same
switches on the page after the import.

| Key in `settings.ini` | Switch | Effect |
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
| galaxy map: fleet icons | the owner | the shape at the icon's lower left |
| galaxy map: stars | the star's class | a letter: B blue, W white, Y yellow (German G), O orange, R red, N brown |
| galaxy map: movement and trip lines | own / foreign, possible / refused | foreign and refused dashed |
| fleets screen: small map | owner of the icons, the same lines | shape under the icon, dashes |
| star box: colony flags | the owner | the shape at the flag |
| colony screen: planet lines of the system panel | the owner | the shape left of the line |
| information screen: history curves and their legend | which empire | shape at the legend and at the curve's end |
| races screen: portrait frames | the empire's colour on the map | the shape in the portrait's corner |
| audience: star map dots | the owner | the shape on the dot |

The shapes: filled square, triangle up, diamond, ring, plus, cross, triangle down, two bars, for the colour numbers 0 to 7,
white with a black rim.

Not changed, because something else says it too: negative figures (a minus sign), the overlay marks of the map (an arrow
up, an arrow down, two lines, "!"), blockade and plague (a word), leader states (a text), the planets list's answers (a
text), the colonies list's shipped-in food (a ring round the icon). The monsters and invaders have icons of their own.

Open: in tactical and ground combat the two sides are told apart by place and facing; their drawing is unchanged.

## Colours

Green and red of the original are hard to tell apart for red-green blindness; blue and orange stay apart for all three
common kinds. `tests/ui/access_test.cpp` computes it: the colours as simulated for protan, deutan and tritan sight
(Machado et al. 2009, full severity), then their distance in CIELAB. A saturated green and red: far above 80 for normal
sight, under 30 for deutan; every step of the blue and orange pattern: above 40 for all four.

The eight empire colours themselves cannot all be kept apart by colour for such eyes; that is what the shapes are for.

## Larger boxes

A box over a screen is drawn as ever, its painted pixels are found and shown at a whole-number zoom (2 or 3) round its
middle, when that fits into the picture (640x480, wider on a wide canvas). Clicks and the pointer are mapped back. Only
boxes that have their own clicks: help, question, notice and warning boxes, the key list, tax and freighter box, planet
choice, leader notice, research help, combat report, battle question. A help text of the usual width has room for this
only on a wide canvas. Code: `ui/box_zoom.*`, `ui/screen_stack.cpp`.

## Calm pictures

Held still: the pulse of red figures, of the chosen entry in lists, of research and refit, the glow of marked star
names, the brackets and boxes that flash, the blinking fleet of the small maps, the blinking of colonists and buildings
under the pointer, the red colony title. Animations that are pictures (planets, portraits, videos, battles) go on.

## Code

`core/access_settings.hpp` (the table of switches), `ui/access.*` (what the drawing asks), one call at each place.
