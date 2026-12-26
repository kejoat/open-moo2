# Areas of the empires on the galaxy map: one layer, five styles (#698)

Status 2026-12-26: **built.** The owner chose six styles from a list (Q96, S134), saw real pictures of all of them and decided (Q105, S143): five
stay, the soft areas come first, and the layer is off until the player switches it on. The sixth, a grid of numbered squares, was taken out:
a whole square has one owner, so a star often stood in the colour of another empire. Its word `sectors` in a settings file counts as
unknown, like any other: the setting stays off and the log has a warning.

Remake only, never in Classic; off at first; off = every pixel as without the layer.

## The setting

One setting, `overlay_areas`, page Interface, Galaxy map, after the range of the ships.

| Value | English | German | What it shows |
|---|---|---|---|
| `off` | Off | Aus | nothing (preset) |
| `soft` | Soft areas | Weiche Gebiete | areas with rounded corners, a glow inside along the border, a dark shade |
| `hexagons` | Hexagons | Sechsecke | a grid of hexagons, each in the shade of its empire |
| `glow` | Glow | Lichtschein | a soft light round every star of an empire, no line |
| `corridors` | Corridors | Verbindungen | bands between neighbouring stars of the same empire |
| `dust` | Dust | Staub | coloured dust over the area |

The six stand in **one table** in `core` (value, word in the file, both names), as the kinds of colour sight do
(`kColourSights`). The settings file, the settings page and the tests read it; no second list. The value leaves the table of the overlay
switches, which are all yes or no.

## The frame all five share

```
finished map of the player ──> plan ──> field ──> painter ──> picture
      (GalaxyView)            what it   per pixel   colours,
                              is made   whose, how  the same
                              from      strong,     for all
                                        line
```

1. **Plan** (`AreaPlan`): everything a picture of the layer is made from: held stars with their exact places on the canvas and in the galaxy
   and their colours, the bands of the corridors, window, reach, width of the line, the style, the scale and the galaxy's corner on the canvas.
   The plan is compared as a whole; the same plan = the same field.
2. **Field** (`AreaField`): for every pixel whose it is, how much of it the line covers (0 to 8) and how **strong** the shade is (0 to 64 = the
   share of pixels that have it, up to 104 = some of them brighter). **A style is only this step:** one function from a plan to a field
   (`map_area_fields.cpp`: those that follow the distance to the stars; `map_area_shapes.cpp`: hexagons, corridors). It knows no
   colours and draws nothing.
3. **Painter** (`AreaPainter`, `AreaInk`): the only place that knows colours. Strength becomes the share of pixels that get the empire's
   shade, by a fixed 8 x 8 pattern that goes with the galaxy. The map's palette has no steps between a dark shade and black, so this is the
   only way to a soft edge without wrong colours. Green and the five new colours reach one pixel in four at most; in glow and
   dust, which have no line, three in eight.

What the frame gives to every style without its doing anything:

| Promise | Why it holds for all five |
|---|---|
| Only what the player knows | the plan takes its stars from `sim::held_stars(view)`, which sees only the finished map; no style gets the game |
| Lines, names, stars and fleets stay readable | the layer is drawn below them; the painter uses only `area_shade`, and a test compares each shade with each line of `ui/map_lines.hpp` |
| Colour blindness | every shade is compared with every line, also as red-green blind eyes see them; with `access_signs` on, the area is strewn with the empire's shape, the one that stands beside its names, so shades that look alike are told apart (corridors are too narrow for it: there the shapes beside the names say it) |
| Fast while nothing moves | the field is kept while the plan is the same |
| Every size and the seamless zoom | exact places, reach and scale come from the plan |
| Off and Classic | no plan is made, the drawing goes the old way |

## The rule, once for all

*A place belongs to the empire that owns the nearest star, up to 4 parsecs away* ([`overlays.md`](overlays.md), M10). Hexagons ask it for their
middles. Soft and dust round it: where stars of an empire stand close together, their area goes up to about 1.5 parsecs further and pushes a
border by up to half of that. Glow uses the same distance as the reach of the light. Corridors look at the stars themselves. No style uses
the range of ships, scanners or the size of colonies: that would tell what the player does not know.

## The styles

**Soft.** Every empire has a height at every place: the reach minus the distance to its nearest star, with the notches between its stars
filled by a smooth maximum. A place belongs to the highest. How deep it is inside is the smaller one of its height and of half the
difference to any other empire, joined by a *smooth* minimum, which rounds every corner; divided by how fast it changes it is the exact
distance to the border, so the line is as wide everywhere. In the straight middle between two empires they meet in one clear line; where
three meet, or two at a rim, a small dark gap opens. The strength falls from the border inwards to an even, dark shade: that is the glow.

**Hexagons.** One is 2 parsecs across and stands still in the galaxy, so nothing swims. It belongs to the empire its middle belongs to; one with
stars in it to the empire that has most of them, so no star stands in the area of another (as many each: the star nearest to the middle). The
edge to another owner, or to nobody, is a full line; edges inside one empire are weak.

**Glow.** The light falls smoothly from the star to nothing at 4 parsecs. Where two empires meet, each light is weakened by the other's and both
end in the middle. There is no line, so a border between two empires is only a dark seam: the quietest style, and the least exact one.

**Corridors.** The original has no lanes, a ship flies anywhere in its range. The bands say "these stars belong together" and nothing about
flying; the help text says so. Two stars of an empire are neighbours when none of its other stars is nearer to both and they are at most 8
parsecs apart (`sim::star_links`, whole numbers only). Such a net is sparse and does not cross itself. Of two bands of two empires that would
cross the shorter one stays, and no band goes within a parsec of another empire's star. A wormhole between two own stars has a band as far as
the map shows that wormhole; that one lies below all others. Every held star has a ring, so one without a neighbour shows its owner, too.

**Dust.** The soft area without a line, its rim torn and its strength changed by a cloud of our own (noise from numbers, fixed to the
galaxy; its finest layers fade out before they are too small for the screen). Round a star there is always some. A real nebula slows ships
down, dust does not, so it must not be taken for one: only the empire's one dark colour, no bright core, no second colour. In the pictures the
real nebulae lie visibly brighter over it. The one weak spot is a purple empire beside a purple nebula.

## Speed

`AreaPainter::draw` with 213 stars and 13 known empires, optimised build with checks, 2026-12-26, best of 40, the slowest of three zooms, in ms:
working out and painting / painting alone, which is all that is left while the map stands still.

| Picture | Soft | Hexagons | Glow | Corridors | Dust |
|---|---|---|---|---|---|
| 1708 x 480 | 5.0 / 1.8 | 3.2 / 1.6 | 3.5 / 1.2 | 2.0 / 0.7 | 5.1 / 1.7 |
| 1920 x 1080 | 9.6 / 3.5 | 9.1 / 4.0 | 7.4 / 3.6 | 4.7 / 1.0 | 7.9 / 3.3 |
| 2560 x 1200, the largest there is ([`tall-screens.md`](tall-screens.md), step 10) | 15.8 / 6.2 | 12.9 / 6.2 | 11.1 / 6.1 | 7.1 / 1.5 | 12.6 / 5.2 |

A picture may take 16.7 ms at 60 a second, and the map without the layer needs a part of that. So in the largest galaxy the two large pictures can
run below 60 a second **while the map moves**; they exist only when the player chooses the smallest dots (`picture_size`) on a large
monitor. What helps: heights and shades are asked at the corners of cells of 4 to 16 pixels, larger the closer the map and the larger the
picture is, and change evenly between them; pixels are asked one by one only where a line runs or two empires share a cell; owners are
asked per hexagon; empty parts are passed over eight pixels at a time; the memory is kept; the painter looks everything up. The next step
would be to share the rows among several threads.

## Tests, once for all styles

A loop over the table, so that a new style cannot be forgotten: two games that differ only in hidden things give the same picture; off and
Classic change no pixel; the kept field is the fresh one after every change (owner, first contact, scroll, zoom, player, palette, signs); every
line of the map stays visible; after a move everything stands at the same place of the galaxy; no area ends without its line. Beside that
each style has a test of its own rule (`tests/ui/map_areas_test.cpp`, `tests/sim/map_areas_test.cpp`).
