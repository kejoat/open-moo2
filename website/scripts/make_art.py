# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Generates the site's own art data (issue #64): the home page star map and the starfield.

Writes `src/data/starmap.json` (region outlines, focus rings, label spots per language) and `src/styles/sky.css`
(three star layers as box-shadow lists). Both are committed; run this after changing a section title in
`src/data/sections.json` (the map component refuses titles that were not placed here):

    py -3 -I scripts/make_art.py [--verbose]

The map is a hand-drawn galaxy of irregular regions on one tilted plane (true isometric, K = tan 30 deg). Every
region is an outline in plan view made of polar steps: two corners with the same radius are joined by an arc around
the core, any other pair by a straight line. The outlines tile the disc (checked here by sampling), each region is
shrunk by half the gutter and then projected. A region's star system and label go to the spot with the largest
clearance from its border, checked against the label boxes estimated from the text length.
"""

from __future__ import annotations

import argparse
import functools
import json
import logging
import math
import random
from pathlib import Path

log = logging.getLogger("make_art")

ROOT = Path(__file__).resolve().parents[1]
SECTIONS = ROOT / "src" / "data" / "sections.json"
OUT_MAP = ROOT / "src" / "data" / "starmap.json"
OUT_SKY = ROOT / "src" / "styles" / "sky.css"

K = math.tan(math.radians(30))  # true isometric: a circle of radius r becomes an ellipse r x r*K
GUTTER = 10.0  # plane units between two regions
FOCUS_INSET = 6.0  # focus ring, plane units inside the drawn border
CORE_R = 62.0  # home disc
RIM = 496.0  # the rim wanders between 470 and 524; the tiling check samples inside this radius
FRAME_R = 536.0  # faint dashed frame around the map
NAME_FS, COUNT_FS = 19.0, 12.0  # label font sizes (viewBox units), also used by the CSS
SIZE_CLASS_PAGES = (5, 12)  # room reserved per size class: one orbit (up to 5 pages) or two orbits (6-12 pages)
GRID = 3.0  # clearance grid step (viewBox units)

# Region outlines on the plane as (radius, angle in degrees) corners; 0 deg = right, 90 deg = towards the viewer.
# 501 vs 500 forces a straight facet on the rim. Angles may run past 360 to keep an arc in one piece.
REGION = {
    # inner ring
    "gs": [(62, 105), (62, 205), (200, 212), (270, 212), (270, 150), (240, 150), (240, 95), (170, 95), (170, 105)],
    "pl": [(62, 205), (62, 345), (140, 345), (140, 355), (235, 355), (235, 300), (260, 300), (260, 212), (200, 212)],
    "gm": [(62, 345), (62, 465), (170, 465), (170, 455), (280, 455), (280, 380), (330, 380), (330, 360), (255, 360),
           (255, 355), (140, 355), (140, 345)],
    # middle ring
    "rm": [(260, 240), (260, 300), (235, 300), (235, 355), (255, 355), (255, 360), (330, 360), (330, 380), (385, 374),
           (385, 340), (360, 340), (360, 290), (385, 290), (385, 240)],
    "mp": [(280, 20), (280, 95), (410, 95), (410, 48), (385, 48), (385, 14), (330, 20)],
    "ft": [(240, 95), (240, 150), (270, 150), (270, 172), (360, 172), (385, 130), (410, 130), (410, 95)],
    # outer ring
    "md": [(410, 130), (385, 130), (360, 172), (270, 172), (270, 212), (260, 212), (260, 240), (385, 240), (385, 250),
           (440, 250), (440, 240), (496, 240), (496, 205), (524, 205), (524, 165), (506, 165), (506, 130)],
    "dv": [(385, 250), (385, 290), (360, 290), (360, 340), (385, 340), (385, 408), (410, 408), (512, 420), (512, 395),
           (500, 395), (501, 345), (500, 332), (470, 332), (470, 304), (496, 304), (496, 240), (440, 240), (440, 250)],
    "ab": [(410, 48), (410, 130), (506, 130), (506, 117), (522, 117), (522, 88), (500, 88), (500, 72), (512, 72),
           (512, 60)],
}
RIM_NOTCH = [((304, 332), 470), ((345, 360), 450), ((0, 35), 450)]  # rim notches that stay empty on purpose
# very light tint per region (transparent fill, the stars show through): (colour token, percent); neighbours differ
TINT = {"gs": ("a1", 7), "pl": ("a1", 10), "gm": ("a1", 5), "rm": ("text", 4), "mp": ("text", 7), "ft": ("text", 2.5),
        "md": ("a1", 0), "dv": ("a1", 3), "ab": ("text", 5)}
COUNT_TEXT = {"en": ("12 PAGES", "PLANNED"), "de": ("12 SEITEN", "GEPLANT")}  # longest count line per language

# starfield: three layers (far = many small stars), field repeats every FIELD_H px vertically
FIELD_W, FIELD_H = 3600, 2200
STARS = ((280, 11), (90, 12), (26, 13))  # (count, random seed) per layer


# --------------------------------------------------------------------------- geometry (plane units)
def pol(r: float, deg: float) -> tuple[float, float]:
    t = math.radians(deg)
    return r * math.cos(t), r * math.sin(t)


def scr(x: float, y: float) -> tuple[float, float]:
    """Plane point -> screen (viewBox) point; the one projection used for everything."""
    return x, y * K


def plane(sx: float, sy: float) -> tuple[float, float]:
    return sx, sy / K


def outline(verts) -> list[tuple[float, float]]:
    pts = []
    n = len(verts)
    for i in range(n):
        (r0, a0), (r1, a1) = verts[i], verts[(i + 1) % n]
        pts.append(pol(r0, a0))
        if r0 == r1 and a0 != a1:
            steps = max(1, math.ceil(abs(a1 - a0) / 2.5))
            pts.extend(pol(r0, a0 + (a1 - a0) * k / steps) for k in range(1, steps))
    return pts


def circle(r: float, n: int = 144) -> list[tuple[float, float]]:
    return [pol(r, 360 * k / n) for k in range(n)]


def _area(pts) -> float:
    return sum(pts[i - 1][0] * pts[i][1] - pts[i][0] * pts[i - 1][1] for i in range(len(pts))) / 2


def inset(pts, d: float) -> list[tuple[float, float]]:
    """Shrinks a simple polygon by d (mitre corners). An edge that would turn round is dropped and its neighbours
    are intersected directly, so the result never folds."""
    if _area(pts) < 0:
        pts = pts[::-1]
    lines = []  # moved edges: (point, direction)
    for i in range(len(pts)):
        p, q = pts[i - 1], pts[i]
        dx, dy = q[0] - p[0], q[1] - p[1]
        ln = math.hypot(dx, dy)
        if ln < 1e-9:
            continue
        nx, ny = -dy / ln, dx / ln  # left normal = inward for positive area
        lines.append(((p[0] + d * nx, p[1] + d * ny), (dx, dy)))

    def meet(l1, l2):
        (a1, d1), (a2, d2) = l1, l2
        den = d1[0] * d2[1] - d1[1] * d2[0]
        if abs(den) < 1e-9 * math.hypot(*d1) * math.hypot(*d2):
            return a2
        t = ((a2[0] - a1[0]) * d2[1] - (a2[1] - a1[1]) * d2[0]) / den
        return a1[0] + t * d1[0], a1[1] + t * d1[1]

    while True:
        n = len(lines)
        corners = [meet(lines[i], lines[(i + 1) % n]) for i in range(n)]
        drop = None
        for i in range(n):
            a, b = corners[i - 1], corners[i]
            dx, dy = lines[i][1]
            if (b[0] - a[0]) * dx + (b[1] - a[1]) * dy < 0:
                drop = i
                break
        if drop is None:
            return corners
        del lines[drop]


def _segs(pts):
    return [(pts[i - 1][0], pts[i - 1][1], pts[i][0], pts[i][1]) for i in range(len(pts))]


def clearance(x: float, y: float, segs) -> float:
    """Signed distance (plane units) from the polygon border: positive inside."""
    inside = False
    best = math.inf
    for x0, y0, x1, y1 in segs:
        if (y0 > y) != (y1 > y) and x < x0 + (y - y0) * (x1 - x0) / (y1 - y0):
            inside = not inside
        dx, dy = x1 - x0, y1 - y0
        ll = dx * dx + dy * dy
        t = 0.0 if ll == 0 else max(0.0, min(1.0, ((x - x0) * dx + (y - y0) * dy) / ll))
        ex, ey = x0 + t * dx - x, y0 + t * dy - y
        best = min(best, ex * ex + ey * ey)
    return math.sqrt(best) if inside else -math.sqrt(best)


@functools.cache
def shape(sid: str) -> list[tuple[float, float]]:
    return outline(REGION[sid])


@functools.cache
def drawn(sid: str) -> list[tuple[float, float]]:
    return inset(shape(sid), GUTTER / 2)


def check_tiling() -> None:
    """Samples the plane: no point in two regions, no hole inside the rim apart from the notches."""
    rnd = random.Random(7)
    polys = {sid: _segs(shape(sid)) for sid in REGION}
    polys["core"] = _segs(circle(CORE_R, 360))
    holes, overlaps = [], []
    for _ in range(40000):
        r = math.sqrt(rnd.random()) * (RIM - 2)
        a = rnd.uniform(0, 360)
        x, y = pol(r, a)
        hits = [sid for sid, s in polys.items() if clearance(x, y, s) > 0.05]
        if len(hits) > 1:
            overlaps.append((round(r), round(a), hits))
        elif not hits:
            on_edge = any(abs(clearance(x, y, s)) < 0.1 for s in polys.values())
            notch = any(lo <= a <= hi and r > rr - .1 for (lo, hi), rr in RIM_NOTCH)
            if not on_edge and not notch:
                holes.append((round(r), round(a)))
    if holes or overlaps:
        raise SystemExit(f"region outlines do not tile the plane: holes {holes[:8]} overlaps {overlaps[:8]}")


# --------------------------------------------------------------------------- label placement
def system_size(pages: int) -> tuple[float, float, float]:
    """Core radius and the two orbit radii of a system with this many pages (also used by StarMap.astro)."""
    r = 4.0 + min(pages, 12) * .45
    o1 = r + 11
    o2 = r + 21 if pages > 5 else o1
    return r, o1, o2


def perimeter(box, step=2.5):
    x0, y0, x1, y1 = box
    n = max(2, int((x1 - x0) / step))
    m = max(2, int((y1 - y0) / step))
    for i in range(n + 1):
        x = x0 + (x1 - x0) * i / n
        yield x, y0
        yield x, y1
    for j in range(m + 1):
        y = y0 + (y1 - y0) * j / m
        yield x0, y
        yield x1, y


def size_class(pages: int) -> int:
    """0 = one orbit, 1 = two orbits; a label spot holds for every page count of its class."""
    return 0 if pages <= SIZE_CLASS_PAGES[0] else 1


def boxes(layout: str, ax: float, ay: float, name: str, count: str, cls: int):
    """Boxes (system, name, count) of a region's contents plus the text anchors. Text widths are estimates
    (uppercase heading font with .07em tracking, mono count)."""
    _r, _o1, o2 = system_size(SIZE_CLASS_PAGES[cls])
    hw, hh = o2 + 3, o2 * K + 3
    nw = len(name) * NAME_FS * .78
    cw = len(count) * COUNT_FS * .68
    sysb = (ax - hw, ay - hh, ax + hw, ay + hh)
    if layout == "stack":
        nb_y = ay + hh + 6 + NAME_FS * .74
        cb_y = nb_y + 15
        nameb = (ax - nw / 2, nb_y - NAME_FS * .78, ax + nw / 2, nb_y + 2)
        countb = (ax - cw / 2, cb_y - COUNT_FS * .78, ax + cw / 2, cb_y + 2)
        return sysb, nameb, countb, (ax, nb_y, "middle"), (ax, cb_y)
    tx = ax + hw + 10  # side: system left, text left-aligned to its right
    nb_y, cb_y = ay - 1, ay + 14
    nameb = (tx, nb_y - NAME_FS * .78, tx + nw, nb_y + 2)
    countb = (tx, cb_y - COUNT_FS * .78, tx + cw, cb_y + 2)
    return sysb, nameb, countb, (tx, nb_y, "start"), (tx, cb_y)


@functools.cache
def cgrid(sid: str):
    pts = [scr(*p) for p in drawn(sid)]
    x0 = math.floor(min(p[0] for p in pts)) - 3
    y0 = math.floor(min(p[1] for p in pts)) - 3
    x1 = math.ceil(max(p[0] for p in pts)) + 3
    y1 = math.ceil(max(p[1] for p in pts)) + 3
    segs = _segs(drawn(sid))
    nx, ny = int((x1 - x0) / GRID) + 1, int((y1 - y0) / GRID) + 1
    g = [[clearance(*plane(x0 + i * GRID, y0 + j * GRID), segs) for i in range(nx)] for j in range(ny)]
    return x0, y0, nx, ny, g


def clear_at(sid: str, sx: float, sy: float) -> float:
    x0, y0, nx, ny, g = cgrid(sid)
    i, j = round((sx - x0) / GRID), round((sy - y0) / GRID)
    if not (0 <= i < nx and 0 <= j < ny):
        return -1e9
    return g[j][i] - 3.0  # grid error margin


def pole(sid: str) -> tuple[float, float]:
    x0, y0, nx, ny, g = cgrid(sid)
    best = max((g[j][i], i, j) for j in range(ny) for i in range(nx))
    return x0 + best[1] * GRID, y0 + best[2] * GRID


def place(sid: str, name: str, count: str, cls: int) -> dict:
    x0, y0, nx, ny, _g = cgrid(sid)
    px, py = pole(sid)
    for clear in (26, 22, 18, 15, 12):
        best = None
        for layout in ("stack", "side"):
            for j in range(0, ny, 2):
                for i in range(0, nx, 2):
                    ax, ay = x0 + i * GRID, y0 + j * GRID
                    if clear_at(sid, ax, ay) < clear:
                        continue
                    bx = boxes(layout, ax, ay, name, count, cls)[:3]
                    if not all(clear_at(sid, x, y) >= clear for b in bx for x, y in perimeter(b, 3)):
                        continue
                    cx = (min(b[0] for b in bx) + max(b[2] for b in bx)) / 2
                    cy = (min(b[1] for b in bx) + max(b[3] for b in bx)) / 2
                    score = math.hypot(cx - px, (cy - py) / K) + (0 if layout == "stack" else 30)
                    if best is None or score < best[0]:
                        best = (score, layout, ax, ay, clear)
        if best:
            _s, layout, ax, ay, clear = best
            *_b, (nx_, ny_, anchor), (cx_, cy_) = boxes(layout, ax, ay, name, count, cls)
            log.debug("  %s %-20s %-5s at (%.0f,%.0f) clearance %d", sid, name, layout, ax, ay, clear)
            return {"title": name, "sizeClass": cls, "x": r1(ax), "y": r1(ay), "name": [r1(nx_), r1(ny_)], "anchor": anchor,
                    "count": [r1(cx_), r1(cy_)], "clear": clear}
    raise SystemExit(f"no room for the label of region {sid} ({name!r}, {count!r}): use a shorter title")


# --------------------------------------------------------------------------- output
def r1(x: float) -> float:
    return round(x, 1)


def f(x: float) -> str:
    return f"{x:.1f}".rstrip("0").rstrip(".")


def path(pts) -> str:
    return "M" + "L".join(f"{f(x)} {f(y)}" for x, y in (scr(*p) for p in pts)) + "Z"


def view_box() -> list[float]:
    m = 4
    w = FRAME_R + m
    return [-w, r1(-FRAME_R * K - m), 2 * w, r1(2 * (FRAME_R * K + m))]


def make_map() -> dict:
    check_tiling()
    data = json.loads(SECTIONS.read_text(encoding="utf-8"))
    regions = {}
    for sec in data["sections"]:
        sid = sec["slot"]
        if sid not in REGION:
            raise SystemExit(f"sections.json: unknown map slot {sid!r} (known: {', '.join(REGION)})")
        labels = {}
        for lang, (live, planned) in COUNT_TEXT.items():
            labels[lang] = place(sid, sec[lang]["title"].upper(), live if sec["pages"] else planned,
                                 size_class(len(sec["pages"])))
        regions[sid] = {"cell": path(drawn(sid)), "focus": path(inset(drawn(sid), FOCUS_INSET)),
                        "tint": list(TINT[sid]), "labels": labels}
    x0, y0, w, _h = view_box()
    return {
        "_comment": "Generated by scripts/make_art.py from src/data/sections.json; do not edit by hand.",
        "viewBox": view_box(), "k": round(K, 6), "frame": [FRAME_R, r1(FRAME_R * K)],
        "hub": path(inset(circle(CORE_R), GUTTER / 2)), "legend": [r1(x0 + w - 12), r1(y0 + 20)],
        "nameSize": NAME_FS, "countSize": COUNT_FS, "regions": regions,
    }


def make_sky() -> str:
    out = ["/* SPDX-License-Identifier: AGPL-3.0-only */",
           "/* SPDX-FileCopyrightText: 2026 kejo.at */",
           "/* Generated by scripts/make_art.py: three star layers (box-shadow lists), the field repeats every "
           f"{FIELD_H}px. */"]
    for n, (count, seed) in enumerate(STARS, 1):
        rnd = random.Random(seed)
        stars = ",".join(f"{rnd.randrange(FIELD_W)}px {rnd.randrange(FIELD_H)}px currentColor" for _ in range(count))
        out.append(f".sky .l{n} i{{box-shadow:{stars}}}")
    return "\n".join(out) + "\n"


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--verbose", action="store_true", help="log every label spot")
    args = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")
    OUT_MAP.write_text(json.dumps(make_map(), indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    OUT_SKY.write_text(make_sky(), encoding="utf-8")
    log.info("wrote %s and %s", OUT_MAP.relative_to(ROOT), OUT_SKY.relative_to(ROOT))


if __name__ == "__main__":
    main()
