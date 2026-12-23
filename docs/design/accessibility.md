# Accessibility (#297)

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
