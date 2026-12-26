# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the pictures of the fuzz target `picture` and of tests/formats/picture_file_test.cpp (#1177) into
tests/fuzz/picture-seeds: one made-up picture (four squares, FLAG) in every format the game reads, broken headers, and a
grey wall as large as a hall. Nothing comes from a real picture or from the game.

Run: py -3 -I tests/fuzz/make_picture_seeds.py [--ffmpeg PROGRAM]
The files written here by hand are always made again. Those named in FFMPEG need an encoder of their own (WebP, and a JPEG
as programs usually write it); they are made from the same picture and only when --ffmpeg names the program."""
import argparse
import math
import struct
import subprocess
import tempfile
from pathlib import Path

OUT = Path(__file__).resolve().parent / "picture-seeds"
W, H = 48, 32
RED, GREEN, BLUE, GREY = (200, 40, 40), (40, 170, 60), (40, 60, 190), (128, 128, 128)


def flag(x, y):
    """The colour of a pixel: red, green above, blue, grey below."""
    return ((RED, GREEN), (BLUE, GREY))[y >= H // 2][x >= W // 2]


# --- JPEG -----------------------------------------------------------------------------------------------------------

ZIGZAG = sorted(range(64), key=lambda i: (i // 8 + i % 8, i // 8 if (i // 8 + i % 8) % 2 else i % 8))
STEP = 2  # every value is divided by it


class Bits:
    """The bit stream of a JPEG: after a byte FF comes 00."""

    def __init__(self):
        self.out, self.value, self.count = bytearray(), 0, 0

    def put(self, value, count):
        """The lowest `count` bits of a value."""
        self.value, self.count = (self.value << count) | (value & ((1 << count) - 1)), self.count + count
        while self.count >= 8:
            byte = (self.value >> (self.count - 8)) & 0xFF
            self.out += bytes([byte]) + (b"\0" if byte == 0xFF else b"")
            self.count -= 8

    def end(self):
        """All bytes, the last one filled with ones."""
        if self.count:
            self.put(0x7F, 8 - self.count)
        return bytes(self.out)


def huffman(groups):
    """A table of codes, [(length, symbols)]: its bytes in the file and symbol -> (code, length)."""
    counts, symbols, codes, code, last = [0] * 16, b"", {}, 0, 0
    for length, group in groups:
        code <<= length - last
        last = length
        for symbol in group:
            codes[symbol] = (code, length)
            code += 1
        counts[length - 1] = len(group)
        symbols += bytes(group)
    return bytes(counts) + symbols, codes


DC_TABLE, DC = huffman([(2, [0]), (4, list(range(1, 12)))])
AC_TABLE, AC = huffman([(2, [0]), (8, [0xF0] + [run << 4 | size for run in range(16) for size in range(1, 11)])])


def segment(mark, body):
    """A part of the file with its mark and length."""
    return struct.pack(">BBH", 0xFF, mark, len(body) + 2) + body


def number(bits, value):
    """A value with as many bits as it needs, as JPEG writes it."""
    size = abs(value).bit_length()
    bits.put(value if value >= 0 else value + (1 << size) - 1, size)


def block(plane, width, height, bx, by):
    """The 64 divided frequencies of a square of 8 x 8, in the order of the file."""
    s = [[plane[min(by * 8 + y, height - 1) * width + min(bx * 8 + x, width - 1)] - 128 for x in range(8)] for y in range(8)]
    cos = [[math.cos((2 * a + 1) * b * math.pi / 16) for b in range(8)] for a in range(8)]
    rows = [[sum(s[y][x] * cos[x][u] for x in range(8)) for u in range(8)] for y in range(8)]
    out = []
    for i in ZIGZAG:
        v, u = divmod(i, 8)
        scale = (math.sqrt(0.5) if u == 0 else 1) * (math.sqrt(0.5) if v == 0 else 1) / 4
        out.append(round(scale * sum(rows[y][u] * cos[y][v] for y in range(8)) / STEP))
    return out


def put_ac(bits, values):
    """The frequencies 1 to 63 of a square."""
    run = 0
    for value in values[1:]:
        if value == 0:
            run += 1
            continue
        while run > 15:
            bits.put(*AC[0xF0])
            run -= 16
        bits.put(*AC[run << 4 | abs(value).bit_length()])
        number(bits, value)
        run = 0
    if run:
        bits.put(*AC[0])


def jpeg(width, height, planes, progressive=False, extra=b"", restart=0):
    """A JPEG with these planes, none of them made smaller. Progressive: first the averages, then each plane."""
    wide, high, count = (width + 7) // 8, (height + 7) // 8, len(planes)
    flat = {id(p): block(p, width, height, 0, 0) for p in planes if len(set(p)) == 1}
    blocks = [[flat.get(id(p)) or block(p, width, height, x, y) for y in range(high) for x in range(wide)] for p in planes]
    head = b"\xff\xd8" + extra + segment(0xDB, b"\0" + bytes([STEP] * 64))
    head += segment(0xC2 if progressive else 0xC0, struct.pack(">BHHB", 8, height, width, count)
                    + b"".join(bytes([c + 1, 0x11, 0]) for c in range(count)))
    head += segment(0xC4, b"\0" + DC_TABLE) + segment(0xC4, b"\x10" + AC_TABLE)
    if restart:
        head += segment(0xDD, struct.pack(">H", restart))
    bits, last, body = Bits(), [0] * count, b""
    for n in range(wide * high):
        if restart and n and n % restart == 0:
            body += bits.end() + bytes([0xFF, 0xD0 + (n // restart - 1) % 8])
            bits, last = Bits(), [0] * count
        for c in range(count):
            step = blocks[c][n][0] - last[c]
            last[c] = blocks[c][n][0]
            bits.put(*DC[abs(step).bit_length()])
            number(bits, step)
            if not progressive:
                put_ac(bits, blocks[c][n])
    ids = b"".join(bytes([c + 1, 0]) for c in range(count))
    out = head + segment(0xDA, bytes([count]) + ids + (b"\0\0\0" if progressive else b"\0\x3f\0")) + body + bits.end()
    for c in range(count if progressive else 0):
        bits = Bits()
        for values in blocks[c]:
            put_ac(bits, values)
        out += segment(0xDA, bytes([1, c + 1, 0, 1, 63, 0])) + bits.end()
    return out + b"\xff\xd9"


def ycc():
    """The picture as brightness and two colour differences."""
    pixels = [flag(x, y) for y in range(H) for x in range(W)]
    return ([round(0.299 * r + 0.587 * g + 0.114 * b) for r, g, b in pixels],
            [round(128 - 0.168736 * r - 0.331264 * g + 0.5 * b) for r, g, b in pixels],
            [round(128 + 0.5 * r - 0.418688 * g - 0.081312 * b) for r, g, b in pixels])


def patched(data, mark, at, value):
    """A JPEG with other bytes `at` places behind the first such mark."""
    start = data.index(bytes([0xFF, mark])) + at
    return data[:start] + value + data[start + len(value):]


# --- GIF, BMP, TGA --------------------------------------------------------------------------------------------------

def lzw(pixels):
    """Packed picture data of a GIF with four colours; the table never grows, because it is emptied again and again."""
    value, count, out = 0, 0, bytearray()
    codes = []
    for n, pixel in enumerate(pixels):
        codes += ([4] if n % 2 == 0 else []) + [pixel]
    for code in codes + [5]:
        value, count = value | code << count, count + 3
        while count >= 8:
            out.append(value & 0xFF)
            value, count = value >> 8, count - 8
    out.append(value & 0xFF)
    return b"\x02" + b"".join(bytes([len(out[i:i + 255])]) + out[i:i + 255] for i in range(0, len(out), 255)) + b"\0"


def gif(width, height, frames, interlaced=False):
    """A GIF; a frame is (x, y, width, height, pixels)."""
    out = b"GIF89a" + struct.pack("<HHBBB", width, height, 0x91, 0, 0) + b"".join(map(bytes, (RED, GREEN, BLUE, GREY)))
    for x, y, w, h, pixels in frames:
        if interlaced:
            order = [*range(0, h, 8), *range(4, h, 8), *range(2, h, 4), *range(1, h, 2)]
            pixels = [p for row in order for p in pixels[row * w:(row + 1) * w]]
        out += b"!\xf9\x04\0\x05\0\0\0" + b"," + struct.pack("<HHHHB", x, y, w, h, 0x40 if interlaced else 0) + lzw(pixels)
    return out + b";"


def bmp(width, height, bits, body, palette=b"", packed=0):
    """A BMP."""
    start = 54 + len(palette)
    return (b"BM" + struct.pack("<IHHI", start + len(body), 0, 0, start)
            + struct.pack("<IiiHHIIiiII", 40, width, height, 1, bits, packed, len(body), 2835, 2835, len(palette) // 4, 0)
            + palette + body)


def tga(width, height, kind, body, bits=24):
    """A TGA whose first row is the top one."""
    return struct.pack("<BBBHHBHHHHBB", 0, 0, kind, 0, 0, 0, 0, 0, width, height, bits, 0x20) + body


def animated_webp(width, height, picture, frames):
    """An animated WebP; `picture` is the piece with the lossless data of each frame."""
    def piece(name, body):
        return name + struct.pack("<I", len(body)) + body + b"\0" * (len(body) % 2)

    def short(value):
        return struct.pack("<I", value)[:3]
    size = short(width - 1) + short(height - 1)
    body = piece(b"VP8X", b"\x02\0\0\0" + size) + piece(b"ANIM", bytes(6))
    body += piece(b"ANMF", bytes(6) + size + short(100) + b"\0" + picture) * frames
    return b"RIFF" + struct.pack("<I", len(body) + 4) + b"WEBP" + body


def bgr(colour):
    """The order of BMP and TGA."""
    return bytes(reversed(colour))


# --- all of them ----------------------------------------------------------------------------------------------------

def made():
    """Name -> bytes of everything written by hand."""
    planes = ycc()
    index = [(x >= W // 2) + 2 * (y >= H // 2) for y in range(H) for x in range(W)]
    rows = [b"".join(bgr(flag(x, y)) for x in range(W)) for y in range(H)]
    jpg = jpeg(W, H, planes)
    ink = tuple([255 - flag(x, y)[c] for y in range(H) for x in range(W)] for c in range(3)) + ([0] * (W * H),)
    adobe = segment(0xEE, b"Adobe\0\x64\0\0\0\0\0")
    whole_gif = gif(W, H, [(0, 0, W, H, index)])
    hall = (800, 450)
    small = (0, 0, W // 2, H // 2, [0] * (W * H // 4))
    half = bytes([W // 2, 0, W // 2, 1, 0, 0])
    packed = half * (H // 2) + bytes([W // 2, 2, W // 2, 3, 0, 0]) * (H // 2) + b"\0\1"
    return {
        "jpeg": jpg,
        "jpeg-progressive": jpeg(W, H, planes, progressive=True),
        "jpeg-grey": jpeg(W, H, planes[:1]),
        "jpeg-restart": jpeg(W, H, planes, restart=4),
        "jpeg-cmyk": jpeg(W, H, ink, extra=adobe),
        "jpeg-12-bit": patched(jpg, 0xC0, 4, b"\x0c"),
        "jpeg-arithmetic": patched(jpg, 0xC0, 1, b"\xc9"),
        "jpeg-huge": patched(jpg, 0xC0, 5, struct.pack(">HH", 65500, 65500)),
        "jpeg-no-height": patched(jpg, 0xC0, 5, struct.pack(">HH", 0, W)),
        "jpeg-no-picture": jpg[:jpg.index(b"\xff\xda")] + b"\xff\xd9",
        "jpeg-hall": jpeg(*hall, ([128] * (hall[0] * hall[1]),)),
        "gif": whole_gif,
        "gif-interlaced": gif(W, H, [(0, 0, W, H, index)], interlaced=True),
        "gif-two-pictures": gif(W, H, [(0, 0, W, H, index), small]),
        "gif-small-frame": gif(W, H, [small]),
        "gif-huge": whole_gif[:6] + b"\xff\xff\xff\xff" + whole_gif[10:],
        "bmp": bmp(W, H, 24, b"".join(reversed(rows))),
        "bmp-top-first": bmp(W, -H, 24, b"".join(rows)),
        "bmp-packed": bmp(W, H, 8, bytes([W // 2, 2, W // 2, 3, 0, 0]) * (H // 2) + half * (H // 2) + b"\0\1",
                          b"".join(bgr(c) + b"\0" for c in (RED, GREEN, BLUE, GREY)), packed=1),
        "bmp-huge": bmp(0x7FFFFFFF, 0x7FFFFFFF, 24, b""),
        "bmp-jpeg-inside": bmp(W, H, 0, jpg, packed=4),
        "tga": tga(W, H, 2, b"".join(rows)),
        "tga-packed": tga(W, H, 10, b"".join(bytes([0x80 + W // 2 - 1]) + rows[y][x * 3:x * 3 + 3] for y in range(H) for x in (0, W // 2))),
        "tga-huge": tga(0xFFFF, 0xFFFF, 2, b""),
        # A lossless WebP of 16384 x 16384: its size stands in the first bytes.
        "webp-huge": b"RIFF" + struct.pack("<I", 30) + b"WEBPVP8L" + struct.pack("<I", 18) + b"\x2f" + b"\xff" * 3 + b"\x0f" + bytes(13),
    }


FFMPEG = {
    "jpeg-usual": ["-pix_fmt", "yuvj420p", "-q:v", "2", "-f", "mjpeg"],
    "webp": ["-c:v", "libwebp", "-quality", "90", "-f", "webp"],
    "webp-lossless": ["-c:v", "libwebp", "-lossless", "1", "-pix_fmt", "bgra", "-f", "webp"],
}


def encoded(program):
    """Name -> bytes of what an encoder makes of the same picture."""
    out = {}
    with tempfile.TemporaryDirectory() as folder:
        source, target = Path(folder) / "flag.ppm", Path(folder) / "out"
        source.write_bytes(f"P6 {W} {H} 255\n".encode() + b"".join(bytes(flag(x, y)) for y in range(H) for x in range(W)))
        for name, options in FFMPEG.items():
            subprocess.run([program, "-v", "error", "-y", "-i", str(source), "-frames:v", "1", "-map_metadata", "-1", "-bitexact",
                            *options, str(target)], check=True)
            out[name] = target.read_bytes()
    return out


def main():
    """Writes the seed files."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ffmpeg", help="program that makes the files of the list FFMPEG")
    args = ap.parse_args()
    OUT.mkdir(exist_ok=True)
    seeds = made() | (encoded(args.ffmpeg) if args.ffmpeg else {})
    # The animation shows the lossless picture twice; that piece begins behind the 12 bytes of the file's own header.
    lossless = seeds.get("webp-lossless") or (OUT / "webp-lossless.seed").read_bytes()
    seeds["webp-animated"] = animated_webp(W, H, lossless[12:], 2)
    for name, data in seeds.items():
        (OUT / f"{name}.seed").write_bytes(data)
    print(f"picture: {len(seeds)} seeds, {sum(map(len, seeds.values()))} bytes")


if __name__ == "__main__":
    main()
