# Areas of the empires on the galaxy map: one layer, six styles (#698)

Status 2026-12-26: **built, all six styles.** The owner decided (Q96, S134) that the player chooses between six styles or none, and sees
real pictures of all six before anything is merged. Which one is the first to be offered and whether one goes is asked with these pictures.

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
| `sectors` | Sectors | Sektoren | a coarse grid of numbered squares |

The seven stand in **one table** in `core` (value, word in the file, both names), as the kinds of colour sight do
(`kColourSights`). The settings file, the settings page and the tests read it; no second list. The value leaves the table of the overlay
switches, which are all yes or no.

## The frame all six share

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
   (`map_area_fields.cpp`: those that follow the distance to the stars; `map_area_shapes.cpp`: hexagons, sectors, corridors). It knows no
   colours and draws nothing.
3. **Painter** (`AreaPainter`, `AreaInk`): the only place that knows colours. Strength becomes the share of pixels that get the empire's
   shade, by a fixed 8 x 8 pattern that goes with the galaxy. The map's palette has no steps between a dark shade and black, so this is the
   only way to a soft edge without wrong colours. Green and the five new colours reach one pixel in four at most; in glow and
   dust, which have no line, three in eight.

What the frame gives to every style without its doing anything:

| Promise | Why it holds for all six |
|---|---|
| Only what the player knows | the plan takes its stars from `sim::held_stars(view)`, which sees only the finished map; no style gets the game |
| Lines, names, stars and fleets stay readable | the layer is drawn below them; the painter uses only `area_shade`, and a test compares each shade with each line of `ui/map_lines.hpp` |
| Colour blindness | every shade is compared with every line, also as red-green blind eyes see them; with `access_signs` on, the area is strewn with the empire's shape, the one that stands beside its names, so shades that look alike are told apart (corridors are too narrow for it: there the shapes beside the names say it) |
| Fast while nothing moves | the field is kept while the plan is the same |
| Every size and the seamless zoom | exact places, reach and scale come from the plan |
| Off and Classic | no plan is made, the drawing goes the old way |

## The rule, once for all

*A place belongs to the empire that owns the nearest star, up to 4 parsecs away* ([`overlays.md`](overlays.md), M10). Soft, hexagons and dust
use it as it is. Glow uses the same distance as the reach of the light. Corridors and sectors look at the stars themselves. No style uses the
range of ships, scanners or the size of colonies: that would tell what the player does not know.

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

**Sectors.** The galaxy is cut into equal parts of about 6 parsecs, numbered from the top left, the number small in the corner in a grey no
empire has. A sector belongs to the empire with most stars in it. A tie is split into upright strips of equal width, from left to right as
the stars of these empires are. Sectors without a held star show only the grid.

## Speed

Hardest case: 13 empires known to the player, 213 stars, a map of 1588 x 402 dots (a window of 5120x1440). `make_area_field`, best of 12,
optimised build, 2026-12-26, places of the stars by chance: at most 3.7 ms soft, 3.3 hexagons, 2.5 glow, 1.4 corridors, 3.2 dust, 0.8 sectors,
whatever the zoom. Nothing is worked out while the map stands still; then only the painting is left. What helps: heights and shades are
asked at the corners of cells of 4 to 16 pixels, larger the closer the map is, and change evenly between them; pixels are asked one by one
only where a line runs or two empires share a cell; owners are asked per hexagon or sector; the memory is kept.

## Tests, once for all styles

A loop over the table, so that a new style cannot be forgotten: two games that differ only in hidden things give the same picture; off and
Classic change no pixel; the kept field is the fresh one after every change (owner, first contact, scroll, zoom, player, palette, signs); every
line of the map stays visible; after a move everything stands at the same place of the galaxy; no area ends without its line. Beside that
each style has a test of its own rule (`tests/ui/map_areas_test.cpp`, `tests/sim/map_areas_test.cpp`).
