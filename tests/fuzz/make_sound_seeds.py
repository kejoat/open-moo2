# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the seeds of the fuzz targets `sound` and `flac` into tests/fuzz/sound-seeds (#1883, #2091): short made-up tones
as WAV and FLAC files, whole and with one fault each. Nothing comes from the game, and no program of others packs them.
The files ogg-*.seed are not made here: they are tones of ours, too, partly packed by the writer of the makers of OGG.
Run: py -3 -I tests/fuzz/make_sound_seeds.py"""
import math
import struct
import zlib
from pathlib import Path


def chunk(tag: bytes, body: bytes, size: int | None = None) -> bytes:
    """A part of the file; `size` = what its head says instead of the truth."""
    return tag + struct.pack("<I", len(body) if size is None else size) + body + b"\0" * (len(body) % 2)


def form(rate: int = 8000, channels: int = 1, bits: int = 8, kind: int = 1, block: int | None = None) -> bytes:
    """The part that says how the samples lie."""
    step = channels * bits // 8 if block is None else block
    return struct.pack("<HHIIHH", kind, channels, rate, rate * step, step, bits)


def tone(frames: int, channels: int = 1, bits: int = 8) -> bytes:
    """A sine wave."""
    out = bytearray()
    for n in range(frames):
        wave = math.sin(n / 5) / 2
        out += (bytes([round(128 + wave * 127)]) if bits == 8 else struct.pack("<h", round(wave * 32767))) * channels
    return bytes(out)


def wav(*chunks: bytes) -> bytes:
    """The parts as one file."""
    body = b"WAVE" + b"".join(chunks)
    return b"RIFF" + struct.pack("<I", len(body)) + body


class Bits:
    """Bits one after the other, the highest first."""

    def __init__(self) -> None:
        self.value, self.count = 0, 0

    def put(self, value: int, bits: int) -> None:
        """A number, also a negative one."""
        self.value = self.value << bits | (value & ((1 << bits) - 1))
        self.count += bits

    def data(self) -> bytes:
        """All of them, with zeros up to a whole byte."""
        rest = -self.count % 8
        return (self.value << rest).to_bytes((self.count + rest) // 8, "big")


def crc(data: bytes, bits: int, poly: int) -> int:
    """The check sums of FLAC: 8 bits for the head of a block, 16 for the whole of it."""
    out, top = 0, 1 << (bits - 1)
    for byte in data:
        out ^= byte << (bits - 8)
        for _ in range(8):
            out = (out << 1 ^ (poly if out & top else 0)) & ((1 << bits) - 1)
    return out


def flac_channel(w: Bits, x: list[int], bits: int, way: str) -> None:
    """One channel of a block: the samples as they are, or what is left over when each follows from the two before."""
    if way == "constant":
        w.put(0, 8)
        w.put(x[0], bits)
        return
    if way == "verbatim":
        w.put(1 << 1, 8)
        for s in x:
            w.put(s, bits)
        return
    fixed, shift, precision = way == "fixed", 0 if way == "fixed" else 11, 14
    a, b = (2, -1) if fixed else (round(2 * math.cos(1 / 5) * (1 << shift)), -(1 << shift))
    w.put((8 + 2 if fixed else 32 + 2 - 1) << 1, 8)
    for s in x[:2]:
        w.put(s, bits)
    if not fixed:
        for value, size in ((precision - 1, 4), (shift, 5), (a, precision), (b, precision)):
            w.put(value, size)
    left = [x[n] - ((a * x[n - 1] + b * x[n - 2]) >> shift) for n in range(2, len(x))]
    k = min(14, (sum(map(abs, left)) // max(len(left), 1)).bit_length())
    w.put(0, 6)  # Rice codes, all in one part
    w.put(k, 4)
    for r in left:
        code = r * 2 if r >= 0 else -r * 2 - 1
        w.put(1, (code >> k) + 1)
        w.put(code, k)


def flac(way: str, channels: int = 1, bits: int = 16, frames: int = 300, *, block: int = 128, length: int | None = None,
         parts: bytes = b"", side: bool = False, first: int = 0) -> bytes:
    """A FLAC file. `length`: what its head says; `parts`: others before the sound; `first`: number of its first block."""
    top = (1 << (bits - 1)) - 1
    x = [[7 if way == "constant" else round(math.sin(n / 5) / (2 + c) * top) for n in range(frames)] for c in range(channels)]
    if side:
        x[1] = [left - right for left, right in zip(*x)]
    head = Bits()
    for value, size in ((block, 16), (block, 16), (0, 48), (8000, 20), (channels - 1, 3), (bits - 1, 5),
                        (frames if length is None else length, 36), (0, 128)):
        head.put(value, size)
    out = b"fLaC" + bytes([0 if parts else 0x80, 0, 0, 34]) + head.data() + parts
    for number, at in enumerate(range(0, frames, block), first):
        w, n = Bits(), min(block, frames - at)
        for value, size in ((0xFFF8, 16), (0x70, 8), (8 if side else channels - 1, 4), (0, 4), (number, 8), (n - 1, 16)):
            w.put(value, size)
        w.put(crc(w.data(), 8, 0x07), 8)
        for c in range(channels):
            flac_channel(w, x[c][at:at + n], bits + (side and c == 1), way)
        out += w.data() + crc(w.data(), 16, 0x8005).to_bytes(2, "big")
    return out


def flac_seeds() -> dict[str, bytes]:
    """The FLAC files: each way to pack, other parts before the sound, and faults."""
    notes = bytes([4, 0, 0, 12]) + struct.pack("<III", 0, 1, 0xFFFFFFFF)
    picture = bytes([0x80 | 6, 0, 0, 40]) + b"\xff" * 40
    whole = flac("fixed")
    return {
        "flac-constant": flac("constant"),
        "flac-verbatim8": flac("verbatim", bits=8),
        "flac-verbatim24": flac("verbatim", bits=24, frames=50),
        "flac-fixed": whole,
        "flac-side": flac("fixed", 2, side=True),
        "flac-predicted": flac("predicted", 2),
        "flac-second": flac("predicted", frames=8000, block=4096),
        "flac-open-end": flac("fixed", length=0),
        "flac-parts": b"ID3" + bytes([4, 0, 0, 0, 0, 0, 5]) + b"notes" + flac("fixed", parts=notes + picture),
        "flac-bad-length": flac("fixed", length=299),
        "flac-bad-cut": whole[:-40],
        "flac-bad-gap": flac("fixed", length=400) + flac("fixed", frames=100, first=9)[42:],
        "flac-bad-channels": flac("verbatim", 6, frames=20),
        "flac-bad-sum": whole[:-1] + bytes([whole[-1] ^ 1]),
        "flac-bad-part": whole[:4] + bytes([0, 0xFF, 0xFF, 0xFF]) + whole[8:],
    }


def main() -> None:
    """Writes the seed files."""
    out = Path(__file__).resolve().parent / "sound-seeds"
    out.mkdir(exist_ok=True)
    longer = form(kind=0xFFFE, bits=16) + struct.pack("<HHIH", 22, 16, 4, 1) + b"\0" * 14
    seeds = {
        "mono8": wav(chunk(b"fmt ", form()), chunk(b"data", tone(300))),
        "stereo16": wav(chunk(b"fmt ", form(48000, 2, 16)), chunk(b"data", tone(300, 2, 16))),
        "second": wav(chunk(b"fmt ", form()), chunk(b"data", tone(8000))),
        "longer-form": wav(chunk(b"LIST", b"abc"), chunk(b"fmt ", longer), chunk(b"data", tone(50, 1, 16))),
        "bad-cut": wav(chunk(b"fmt ", form()), chunk(b"data", tone(300), 5000)),
        "bad-size": wav(chunk(b"fmt ", form()), chunk(b"data", tone(300), 0xFFFFFFFF)),
        "bad-step": wav(chunk(b"LIST", b"abc", 0xFFFFFFFF), chunk(b"fmt ", form())),
        "bad-block": wav(chunk(b"fmt ", form(block=0)), chunk(b"data", tone(300))),
        "bad-kind": wav(chunk(b"fmt ", form(kind=3, bits=32)), chunk(b"data", tone(300))),
        "bad-order": wav(chunk(b"data", tone(300)), chunk(b"fmt ", form())),
        "bad-empty": wav(chunk(b"fmt ", form()), chunk(b"data", b"")),
        "bad-short-form": wav(chunk(b"fmt ", b"\1\0"), chunk(b"data", tone(9))),
    }
    for name in ("mono8", "longer-form"):  # the same as packed data, with codes of their own, fixed ones and none
        for kind, level, way in (("dynamic", 9, zlib.Z_DEFAULT_STRATEGY), ("fixed", 9, zlib.Z_FIXED), ("stored", 0, 0)):
            packer = zlib.compressobj(level, zlib.DEFLATED, -15, 9, way)
            seeds[f"packed-{kind}-{name}"] = packer.compress(seeds[name]) + packer.flush()
    for name, data in (seeds | flac_seeds()).items():
        (out / f"{name}.seed").write_bytes(data)


if __name__ == "__main__":
    main()
