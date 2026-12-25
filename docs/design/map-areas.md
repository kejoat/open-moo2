# Areas of the empires on the galaxy map: one layer, six styles (#698)

Status 2026-12-25: **design.** Built is the ground all styles stand on: the rule, the kept result, and one look with a sharp border and a
dark shade. The owner decided (Q96) that the player chooses between six styles or none. The styles are built one after the other, "soft"
first. Nothing is merged before the owner has seen real pictures of each. What is marked *proposal* is open until then.

Remake only, never in Classic; off at first; off = every pixel as without the layer.

## The setting

One setting, `overlay_areas`, page Interface, Galaxy map, after the range of the ships. It was a switch on this branch only and was never
released, so no old value has to be understood.

| Value | English | German | What it shows |
|---|---|---|---|
| `off` | Off | Aus | nothing (preset) |
| `soft` | Soft areas | Weiche Gebiete | areas with rounded corners, a glow inside along the border, a dark shade |
| `hexagons` | Hexagons | Sechsecke | a grid of hexagons, each in the shade of its empire |
| `glow` | Glow | Lichtschein | a soft light round every star of an empire, no line |
| `corridors` | Corridors | Verbindungen | bands between neighbouring stars of the same empire |
| `dust` | Dust | Staub | coloured dust over the area |
| `sectors` | Sectors | Sektoren | a coarse grid of numbered squares |

The seven stand in **one table** in `core` (value, word in the file, both names, both help texts), as the kinds of colour sight do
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

1. **Plan** (`AreaPlan`, built): everything a picture of the layer is made from: held stars with their exact places and colours, window,
   reach, width of the line. New in it: the style, the scale and the galaxy's corner on the canvas (for grids and dust that are fixed to the
   galaxy), the wormholes between held stars, the switch for signs. The plan is compared as a whole; the same plan = the same picture.
2. **Field** (`AreaField`): for every pixel whose it is, how much of it the line covers (0 to 8, built) and, new, how **strong** the shade is
   (0 to 16). **A style is only this step:** one function from a plan to a field. It knows no colours and draws nothing.
3. **Painter** (`AreaPainter`, `AreaInk`, built): the only place that knows colours. Strength becomes the share of pixels that get the
   empire's shade, by a fixed 4 x 4 pattern: 16 = all of them, 0 = none. The map's palette has no steps between a dark shade and black, so
   this is the only way to a soft edge without wrong colours. Green and the five new colours reach one pixel in four at most, as now.

What the frame gives to every style without its doing anything:

| Promise | Why it holds for all six |
|---|---|
| Only what the player knows | the plan takes its stars from `sim::held_stars(view)`, which sees only the finished map; no style gets the game |
| Lines, names, stars and fleets stay readable | the layer is drawn below them; the painter uses only `area_shade`, and a test compares each shade with each line of `ui/map_lines.hpp` |
| Red-green blindness | shade and line tests as now; with `access_signs` on, the 4 x 4 pattern differs by empire (dots, slants, bars ...), so close shades differ in texture (*proposal*) |
| Fast while nothing moves | the field is kept while the plan is the same |
| Every size and the seamless zoom | exact places, reach and scale come from the plan |
| Off and Classic | no plan is made, the drawing goes the old way |

## The rule, once for all

*A place belongs to the empire that owns the nearest star, up to 4 parsecs away* ([`overlays.md`](overlays.md), M10). Soft, hexagons and dust
use it as it is. Glow uses the same distance as the reach of the light. Corridors and sectors look at the stars themselves. No style uses the
range of ships, scanners or the size of colonies: that would tell what the player does not know.

## The styles

**Soft (first).** Today's distance to the border comes from two parts: the rim of the disc and the line in the middle between two empires. Both
are joined by a *smooth* minimum instead of a sharp one, which rounds every corner; stars of one empire are joined by a smooth maximum, which
fills the notch where two discs meet. In the straight middle between two empires nothing changes, so they still meet in one clear line; only
where three meet a small dark gap opens. The strength falls from the border inwards to an even, dark shade: that is the glow. Star places
outside the neighbourhood of a border are skipped as now.

**Hexagons.** Fixed to the galaxy: the grid starts at its corner and is as large in parsecs at every zoom, so nothing swims. A hexagon belongs
to the empire its middle belongs to. *Proposal:* 2 parsecs across, so a lone star has about a dozen. The edge between two owners, or to nobody,
is a full line; edges inside one empire are weak. Only the middles are asked for their owner, which makes this the cheapest style.
*To be looked at:* a star close to another empire's can stand in a hexagon of that empire. *Proposal:* a hexagon in which only one empire has
stars belongs to that one.

**Glow.** The strength falls smoothly from the star to nothing at 4 parsecs. Stars of one empire take the stronger light, not the sum, so that a
cluster does not become a lamp. Where two empires meet, each light is weakened by the other's and both end at the middle. The strongest
point stays below a full shade.

**Corridors.** The original has no lanes, a ship flies anywhere in its range. The bands say "these stars belong together" and nothing about
flying; the help text says so. Two stars of an empire are neighbours when no third of its stars is nearer to both and they are at most 8
parsecs apart (two reaches). Such a net is sparse and does not cross itself. Bands of two empires can cross: the shorter one stays
(*proposal*). A wormhole between two own stars gets a band when the map shows that wormhole; that one may cross others. A star without a
neighbour gets a small ring, or it would show no owner.

**Dust.** The soft area, its strength multiplied with a cloud pattern of our own (computed once, fixed to the galaxy) and no line. It must not be
taken for a real nebula, because that one slows ships down. So: at most half a shade, only the empire's one colour, no bright core, and the
real nebula lies visibly brighter. *Risk:* the purple empire beside a purple nebula. If they cannot be told apart in a picture, the page and
the question to the owner say so.

**Sectors.** Squares fixed to the galaxy, *proposal:* 6 parsecs wide, numbered from the top left, the number small in the corner and in the grey of
nobody's names. A square belongs to the empire with most known stars in it. *Proposal for a tie:* the square is split into upright strips of
equal width, in the order of the colours, so that no empire vanishes. Squares without a held star show only the grid.

## Speed

Hardest case, for every style: 13 empires known to the player, 213 stars, window 5120x1440, while scrolling and while zooming; release build.
The sharp look costs about 2 to 2.5 ms per drawing there on a loaded computer (without the layer 3.5 to 4.6). **Goal for each style:** at most
4 ms more, and no drawing over 16.7 ms because of the layer. What helps: rows cut into parts, work only near a border, owners asked per hexagon
or square and not per pixel, one cloud pattern made once.

## Tests, once for all seven values

A loop over the table, so that a new style cannot be forgotten: two games that differ only in hidden things give the same picture; off and
Classic change no pixel; the kept field is the fresh one after every change (owner, first contact, scroll, zoom, player, palette, style); every
line of the map stays visible; after a move or a zoom step grids and dust stand at the same place of the galaxy. Beside that one test of its
own for each style's rule (corner is round, hexagon's owner, light ends in the middle, no crossing bands, tie).

## Order of work

1. The frame (setting with seven values, strength, table, tests) together with **soft**; pictures.
2. Hexagons, 3. sectors (both are grids fixed to the galaxy and share that part), 4. glow, 5. dust (needs soft and the fixed place),
6. corridors.

Pictures of every style show the same map: 640 columns and wide, zoomed out and in, at least two neighbours and a nebula in them.
