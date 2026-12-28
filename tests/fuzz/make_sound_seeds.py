# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the seeds of the fuzz target `sound` into tests/fuzz/sound-seeds (#1883): short made-up tones as WAV files, whole
and with one fault each. Nothing comes from the game.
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
    for name, data in seeds.items():
        (out / f"{name}.seed").write_bytes(data)


if __name__ == "__main__":
    main()
