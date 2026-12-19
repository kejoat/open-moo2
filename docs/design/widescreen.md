# Widescreen (issue #164, first step)

Status 2026-12-19. Presentation level 2 of [ADR 0004](../decisions/0004-engine-and-presentation.md): screens with a
scrollable view use the extra width, every other screen stays as it is and is centred on a filled background. **No new
or redrawn graphics**: everything shown comes from the player's own data at run time. A high-resolution interface stays
out of scope (open-decisions D1). Remake only; Classic keeps 640x480 and its pixels.

## Words

| Word | Meaning |
|---|---|
| surface | what the screens draw into (`ui::Surface`): 480 rows; 640 columns, or the canvas width while the map is shown |
| canvas width | how many columns the window has room for, 640..1280, always even (`render::widescreen_canvas_width`) |
| stage | everything the window shows, in canvas pixels: the surface in the middle, the backdrop around it |
| backdrop | the picture around a surface that does not fill the stage |
| frame | the 640x480 area of the surface a popup over the wide map works in |

## Size and scale

The window decides; nothing about the size is stored. With the setting on, `render::AspectMode::wide` gives:

1. `fit` = the largest scale at which 640x480 fits into the window.
2. **Whole-number scale** (nearest neighbour, every game pixel is a square block) when the largest whole number that fits
   covers at least 7/8 of the height (or of the width, when the window is narrower than 4:3).
3. Otherwise the picture **fills** the window at `fit`, with sharp scaling: enlarged to the next whole number first,
   then reduced smoothly. Only the edges between game pixels are softened, by less than one window pixel.
4. The stage is as many canvas pixels as the window holds at that scale; the canvas width is the stage width, limited to
   640..1280.

| Window | Scale | Stage | Canvas | Remark |
|---|---|---|---|---|
| 1920x1080 | 2 (89 %) | 960x540 | 960x480 | crisp; backdrop strips of 30 game pixels above and below |
| 2560x1440 | 3 (100 %) | 854x480 | 854x480 | crisp, fills the screen (one window pixel is cut off at each side) |
| 3840x2160 | 4 (89 %) | 960x540 | 960x480 | crisp, strips as for 1080p |
| 3440x1440 | 3 | 1148x480 | 1148x480 | 21:9 |
| 2560x1080 | 2 (89 %) | 1280x540 | 1280x480 | 21:9 |
| 1920x1200 | 2.5 | 768x480 | 768x480 | whole number would cover only 80 %: filled |
| 1366x768 | 1.6 | 854x480 | 854x480 | filled |
| 1280x960 | 2 | 640x480 | 640x480 | 4:3: as before |

The maximum of 1280 covers 21:9 at both common heights. 32:9 gets backdrop at the sides.

The setting value `fill` always uses rule 3 (no strips at 1080p, softer edges).

## The setting

`widescreen = off | crisp | fill` in the comfort settings ([`settings.md`](settings.md)), default `crisp`; `off` is the
presentation of before this change (the canvas follows the window at a whole-number zoom, the 640x480 screen centred, black
bars). Forced to `off` in Classic. It is a view preference: never in a save, never a rule, and it takes effect at once.

With the setting on, the automatic window size is a multiple of 854x480 instead of 640x480.

## Screens

- A screen says with `Screen::wide()` that it can use the extra width; only the galaxy map does. The screen stack sets
  `Screen::canvas_width()` before any input or drawing and calls `canvas_changed()` when it changes.
- The **bottom visible screen** decides: if it is wide, the surface has the canvas width; if not, the surface is the
  640x480 one, drawn by exactly the code of before.
- A **popup over the wide map** is not changed: the screen stack gives it a 640x480 frame of the surface (copied out, drawn
  by the popup, copied back), so its coordinates, clip rectangles and blending stay the original's. The stack
  subtracts the frame's position from the mouse position. Frames are centred, unless the popup belongs to a point of
  the map: then the frame is moved so that the box comes to lie beside the star (`map_frame_shift`,
  `Screen::set_frame_shift`).
- **Backdrop**: the star field of the map, darkened, with a shadow towards the screen. It is converted to RGB with its own
  palette, so it never takes colours from the screen's 256. It fades together with the screen. Around videos, and
  without game data, the surround stays black. `ui::Backdrop` makes the picture, `app::WideStage` puts everything
  together, mouse pointer included.

## The galaxy map

`ui::MapLayout` (`ui/map_layout.hpp`) holds every position that depends on the width. With `extra` = width - 640:

- The **map window** is (22, 22) to (527 + extra, 421); the right panel moves by `extra`.
- The **frame** is continued with its own parts. A row band is cut at plain places and the gap is filled from columns next to
  the cut, so no ornament is stretched:
  - top rail: cut left and right of the centre ornament, which stays in the middle;
  - button bar: each of the six buttons becomes wider by a sixth of `extra`. The plate grows equally on both sides of the
    lettering, the ribbed lower part is tiled; ZOOM keeps its size;
  - the corners, the left border and the right panel are copied unchanged.
- The **buttons'** mouse rectangles come from the same cuts.
- **Whole galaxy view**: at the whole-galaxy scale the galaxy fills the original's window, so a wider one shows it centred
  with more space around it. The extra width pays off when zoomed in.
- **Zoom and scroll** (new, Remake at every width; the remake's map had neither): the scales are the original's (10, 15,
  20, 30 below the whole-galaxy scale, and that one). ZOOM + / - zoom about the middle, the mouse wheel about the pointer;
  dragging on empty space (any button) and the arrow keys scroll. The view never leaves the galaxy; an axis on which
  everything fits is centred. The view survives a turn end (`ui::MapCamera` in the session) and starts as the whole
  galaxy for every loaded or new game. The keys + and - do the same as the
  two buttons. Classic has the original's zoom with its frame instead ([`../re/galaxy-map.md`](../re/galaxy-map.md), "Zoom, keys and clicks").
- With the fleet panel open the wheel, the arrow keys and dragging outside the box still move the map, so a
  destination outside the view can be reached.

At width 640 in the whole-galaxy view every pixel is the one of before (tested against the old drawing path and by the
comparison with the original's captures).

## Tools

`--snap`, `--snap-at` and `--input-script` work at 640x480 unless `--canvas-width` is given ([`../tools/input-script.md`](../tools/input-script.md)):

- `--canvas-width N` (even, 640..1280; not with `--classic`) fixes the canvas width. Snapshots are then N x 480 pictures of
  the canvas including the backdrop; script positions are pixels of that picture.
- `--canvas-width window` takes the width from the window (`--window WxH`) and the setting, as an interactive run does.

Runs with `--headless`, `--snap`, `--snap-at` or `--input-script` ignore the setting without the option.

## Limits

- Lists, the colony screen, combat and all others do not use the extra width. Each would need a layout of its own.
- The original's panel readouts are not drawn on the map yet; they will use `MapLayout` positions.
- Nothing that is a rule depends on the visible area: the map is a view only.

With the comforts (#234): tooltips and messages are drawn over the whole picture; the question what lies under the
pointer is asked in the pixels of the screen on top. Shift + Tab centres a zoomed-in map on the fleet's star. The F1
list names the wheel and the arrow keys.

## Open questions for the owner

1. Is `crisp` the right default, or should the program start with `off`?
2. 1920x1080: strips above and below with square pixels (`crisp`, chosen) or a filled height (`fill`)?
3. Scrolling when the pointer touches the window's edge: wanted? (Not built: it disturbs in a window.)
4. Which screen next: the colonies and planets lists (more columns) are the candidates with the most gain.
