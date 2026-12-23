#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Shows a picture as colour-blind eyes see it and measures how far apart colours look (#463, stdlib only).

Methods: red-green (protan, deutan) and blue-yellow (tritan) blindness by the matrices of Machado, Oliveira and Fernandes
(2009) at full severity on linear light, as tests/ui/access_test.cpp; total colour blindness (mono) by the luminance of
BT.709. Distance: CIEDE2000 (CIE 142-2001). Under 10 two small things are easily confused, above 20 they are far apart.

    colour_sight.py picture IN.png OUT.png [--eyes normal,deutan]    the views below each other
    colour_sight.py confused IN.png [--eyes ...] [--least 12]        colours of a picture that only some eyes tell apart
    colour_sight.py distance RRGGBB RRGGBB...                        smallest distances between colours, for every eye
    colour_sight.py search --fixed FILE --from FILE [--count 5]      the colours of one list farthest from the other list
FILE: one RRGGBB per line, text after it is ignored. --json prints data instead of a table. Pictures of the game are
game data: write them below local/ only.
"""
from __future__ import annotations

import argparse
import json
import logging
import math
import sys
from collections import Counter
from functools import lru_cache
from itertools import combinations
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / "turncmp")]

log = logging.getLogger("colour_sight")

Colour = tuple[int, int, int]  # 0..255 each

EYES = ("normal", "protan", "deutan", "tritan", "mono")
COLOUR_EYES = EYES[:4]  # the eyes that see colours at all: the search looks at these

MATRICES = {
    "protan": ((0.152286, 1.052583, -0.204868), (0.114503, 0.786281, 0.099216), (-0.003882, -0.048116, 1.051998)),
    "deutan": ((0.367322, 0.860646, -0.227968), (0.280085, 0.672501, 0.047413), (-0.011820, 0.042940, 0.968881)),
    "tritan": ((1.255528, -0.076749, -0.178779), (-0.078411, 0.930809, 0.147602), (0.004733, 0.691367, 0.303900)),
    "mono": ((0.2126, 0.7152, 0.0722),) * 3,
}


def parse_colour(text: str) -> Colour:
    """RRGGBB (with or without #) as three bytes."""
    digits = text.lstrip("#")
    try:
        if len(digits) != 6:
            raise ValueError
        value = int(digits, 16)
    except ValueError:
        raise ValueError(f"'{text}' is not a colour: six hexadecimal digits RRGGBB are needed") from None
    return value >> 16, value >> 8 & 255, value & 255


def from_vga(c: tuple[int, int, int]) -> Colour:
    """A six-bit palette colour as the program shows it."""
    return tuple((v * 255 + 31) // 63 for v in c)  # type: ignore[return-value]


def _linear(v: float) -> float:
    """sRGB 0..1 to linear light."""
    return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4


def _byte(v: float) -> int:
    """Linear light to an sRGB byte."""
    v = min(max(v, 0.0), 1.0)
    return round(255 * (v * 12.92 if v <= 0.0031308 else 1.055 * v ** (1 / 2.4) - 0.055))


@lru_cache(maxsize=None)
def seen_linear(c: Colour, eye: str) -> tuple[float, float, float]:
    """A colour as that eye sees it, in linear light."""
    rgb = [_linear(v / 255) for v in c]
    if eye == "normal":
        return tuple(rgb)  # type: ignore[return-value]
    return tuple(min(max(sum(m * v for m, v in zip(row, rgb)), 0.0), 1.0) for row in MATRICES[eye])  # type: ignore


@lru_cache(maxsize=None)
def seen(c: Colour, eye: str) -> Colour:
    """A colour as that eye sees it."""
    return c if eye == "normal" else tuple(_byte(v) for v in seen_linear(c, eye))  # type: ignore[return-value]


@lru_cache(maxsize=None)
def lab(c: Colour, eye: str = "normal") -> tuple[float, float, float]:
    """CIE L*a*b* (D65) of a colour as that eye sees it."""
    r, g, b = seen_linear(c, eye)
    xyz = ((0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047, 0.2126 * r + 0.7152 * g + 0.0722 * b,
           (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883)
    x, y, z = (t ** (1 / 3) if t > 0.008856 else 7.787 * t + 16 / 116 for t in xyz)
    return 116 * y - 16, 500 * (x - y), 200 * (y - z)


def ciede2000(p: tuple[float, float, float], q: tuple[float, float, float]) -> float:
    """The colour difference CIEDE2000 of two L*a*b* values."""
    (l1, a1, b1), (l2, a2, b2) = p, q
    mean = ((math.hypot(a1, b1) + math.hypot(a2, b2)) / 2) ** 7
    g = 0.5 * (1 - math.sqrt(mean / (mean + 25.0**7)))
    a1, a2 = a1 * (1 + g), a2 * (1 + g)
    c1, c2 = math.hypot(a1, b1), math.hypot(a2, b2)
    h1, h2 = math.degrees(math.atan2(b1, a1)) % 360, math.degrees(math.atan2(b2, a2)) % 360
    turn = 0.0 if c1 * c2 == 0 else (h2 - h1 + 180) % 360 - 180
    dl, dc, dh = l2 - l1, c2 - c1, 2 * math.sqrt(c1 * c2) * math.sin(math.radians(turn / 2))
    lm, cm = (l1 + l2) / 2, (c1 + c2) / 2
    hm = h1 + h2 if c1 * c2 == 0 else (h1 + turn / 2) % 360
    t = (1 - 0.17 * math.cos(math.radians(hm - 30)) + 0.24 * math.cos(math.radians(2 * hm))
         + 0.32 * math.cos(math.radians(3 * hm + 6)) - 0.20 * math.cos(math.radians(4 * hm - 63)))
    sl = 1 + 0.015 * (lm - 50) ** 2 / math.sqrt(20 + (lm - 50) ** 2)
    sc, sh = 1 + 0.045 * cm, 1 + 0.015 * cm * t
    rc = 2 * math.sqrt(cm**7 / (cm**7 + 25.0**7))
    rt = -math.sin(math.radians(60 * math.exp(-(((hm - 275) / 25) ** 2)))) * rc
    return math.sqrt(max(0.0, (dl / sl) ** 2 + (dc / sc) ** 2 + (dh / sh) ** 2 + rt * dc / sc * dh / sh))


@lru_cache(maxsize=None)
def distance(a: Colour, b: Colour, eye: str = "normal") -> float:
    """How far apart two colours look to that eye."""
    return ciede2000(lab(a, eye), lab(b, eye))


def farthest(fixed: list[Colour], candidates: list[Colour], count: int, weights: dict[str, float],
             also: list[Colour] = (), groups: int = 2000) -> tuple[float, list[Colour]]:
    """The `count` candidates whose smallest distance to `fixed` and to each other is the largest one possible.

    A distance for an eye counts divided by its weight, so 0.5 asks that eye for half as much. Exact: the threshold is
    halved until it is known to 0.05. `also`: more given colours, kept apart for normal sight only. Among up to `groups`
    equal groups the one with the largest sum wins.
    """
    def score(a: Colour, b: Colour) -> float:
        return min(distance(a, b, eye) / w for eye, w in weights.items())

    pool = sorted(set(candidates) - set(fixed))
    normal = weights.get("normal", 1.0)
    alone = {c: min([score(c, f) for f in fixed] + [distance(c, f) / normal for f in also], default=math.inf) for c in pool}
    pairs = {p: score(*p) for p in combinations(pool, 2)}

    def cliques(least: float, most: int) -> list[list[Colour]]:
        """Groups in which every distance is at least `least`."""
        good = [c for c in pool if alone[c] >= least]
        near = {c: {d for d in good if d > c and pairs[c, d] >= least} for c in good}
        found: list[list[Colour]] = []

        def grow(group: list[Colour], rest: list[Colour]) -> None:
            if len(group) == count:
                found.append(group)
                return
            for i, c in enumerate(rest):
                if len(found) >= most or len(group) + len(rest) - i < count:
                    return
                grow([*group, c], [d for d in rest[i + 1:] if d in near[c]])

        grow([], good)
        return found

    if not cliques(0.0, 1):
        raise ValueError(f"{len(pool)} candidates are too few for {count} colours")
    low, high = 0.0, 200.0
    while high - low > 0.05:
        middle = (low + high) / 2
        low, high = (middle, high) if cliques(middle, 1) else (low, middle)

    def total(group: list[Colour]) -> float:
        return sum(alone[c] for c in group if alone[c] < math.inf) + sum(pairs[p] for p in combinations(group, 2))

    best = max(cliques(low, groups), key=total)
    log.debug("smallest distance %.2f from %d candidates", low, len(pool))
    return low, best


def confused(counts: Counter[Colour], eye: str, least: float,
             clear: float = 25.0) -> list[tuple[float, float, Colour, Colour]]:
    """Pairs that a normal eye tells apart clearly and this eye does not: (distance, normal distance, colours)."""
    out = [(distance(a, b, eye), distance(a, b), a, b) for a, b in combinations(sorted(counts), 2)]
    return sorted(p for p in out if p[0] < least and p[1] >= clear)


def hexed(c: Colour) -> str:
    """RRGGBB of a colour."""
    return "%02X%02X%02X" % c


def _read_list(path: Path) -> list[Colour]:
    """The colours of a list file."""
    lines = path.read_text(encoding="utf-8").splitlines()
    return [parse_colour(line.split()[0]) for line in lines if line.strip()]


def _eyes(text: str) -> list[str]:
    """The names of eyes in a comma list."""
    names = text.split(",")
    if bad := [n for n in names if n not in EYES]:
        raise argparse.ArgumentTypeError(f"unknown eye '{bad[0]}'; known: {', '.join(EYES)}")
    return names


def read_picture(path: Path) -> tuple[int, int, list[Colour]]:
    """Width, height and pixels of a PNG."""
    import turncmp

    try:
        w, h, rgb = turncmp.read_png(path)
    except turncmp.HarnessError as e:
        raise ValueError(str(e)) from None
    return w, h, list(zip(rgb[::3], rgb[1::3], rgb[2::3]))


def show_picture(source: Path, target: Path, eyes: list[str]) -> None:
    """Writes the picture as every eye sees it, below each other."""
    from lbxgfx import write_png

    w, h, pixels = read_picture(source)
    out = bytearray()
    for eye in eyes:
        as_seen = {c: bytes((*seen(c, eye), 255)) for c in set(pixels)}
        out += b"".join(as_seen[c] for c in pixels)
    write_png(target, w, h * len(eyes), bytes(out))
    log.info("%s: %s, %d x %d", target, ", ".join(eyes), w, h * len(eyes))


def main(argv: list[str] | None = None) -> int:
    """Runs one command; 0 = done, 2 = wrong input."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--verbose", action="store_true", help="log the steps")
    sub = ap.add_subparsers(dest="command", required=True)
    p = sub.add_parser("picture", help="a picture as the eyes see it")
    p.add_argument("source", type=Path)
    p.add_argument("target", type=Path)
    p.add_argument("--eyes", type=_eyes, default=list(EYES))
    p = sub.add_parser("confused", help="colours of a picture that only some eyes tell apart")
    p.add_argument("source", type=Path)
    p.add_argument("--eyes", type=_eyes, default=list(EYES[1:]))
    p.add_argument("--least", type=float, default=12.0, help="pairs below this distance are listed (default 12)")
    p.add_argument("--pixels", type=int, default=30, help="colours with fewer pixels are left out (default 30)")
    p.add_argument("--json", action="store_true")
    p = sub.add_parser("distance", help="smallest distances between colours")
    p.add_argument("colours", nargs="+", type=parse_colour)
    p.add_argument("--json", action="store_true")
    p = sub.add_parser("search", help="colours farthest from given ones")
    p.add_argument("--fixed", type=Path, required=True)
    p.add_argument("--also", type=Path, help="more given colours, kept apart for normal sight only")
    p.add_argument("--from", dest="source", type=Path, required=True)
    p.add_argument("--count", type=int, default=5)
    p.add_argument("--json", action="store_true")
    args = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    try:
        if args.command == "picture":
            show_picture(args.source, args.target, args.eyes)
        elif args.command == "confused":
            pixels = Counter(read_picture(args.source)[2])
            counts = Counter({c: n for c, n in pixels.items() if n >= args.pixels})
            rows = [{"eye": eye, "distance": round(d, 1), "normal": round(n, 1), "colours": [hexed(a), hexed(b)]}
                    for eye in args.eyes for d, n, a, b in confused(counts, eye, args.least)]
            _print(rows, args.json)
        elif args.command == "distance":
            rows = []
            for eye in EYES:
                pairs = [(distance(a, b, eye), a, b) for a, b in combinations(args.colours, 2)]
                if pairs:
                    d, a, b = min(pairs)
                    rows.append({"eye": eye, "distance": round(d, 1), "colours": [hexed(a), hexed(b)]})
            _print(rows, args.json)
        else:
            least, group = farthest(_read_list(args.fixed), _read_list(args.source), args.count,
                                    dict.fromkeys(COLOUR_EYES, 1.0), _read_list(args.also) if args.also else [])
            _print([{"distance": round(least, 1), "colours": [hexed(c) for c in group]}], args.json)
    except (OSError, ValueError) as e:
        print(f"colour_sight: {e}", file=sys.stderr)
        return 2
    return 0


def _print(rows: list[dict], as_json: bool) -> None:
    """Rows as JSON or as lines."""
    if as_json:
        print(json.dumps(rows, indent=1))
        return
    for row in rows:
        print("  ".join(" ".join(v) if isinstance(v, list) else f"{v}" for v in row.values()))


if __name__ == "__main__":
    sys.exit(main())
