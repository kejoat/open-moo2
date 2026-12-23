# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes synthetic Smacker 2 seed files for the smk fuzz target into tests/fuzz/smk-seeds (no game data): tiny clips
with "caterpillar" Huffman trees (leaf i = 1^i 0), all four block types, a palette record and 8-bit audio.
Run: py -3 -I tests/fuzz/make_smk_seeds.py"""
import struct
from pathlib import Path


class Bits:
    """Bits in the order the decoder reads them."""
    def __init__(self):
        self.n = 0
        self.b = bytearray()

    def bit(self, v):
        if self.n % 8 == 0:
            self.b.append(0)
        self.b[-1] |= (v & 1) << (self.n % 8)
        self.n += 1

    def bits(self, v, n):
        for i in range(n):
            self.bit(v >> i)


def code(bw, leaves, v):
    """Writes the code of one leaf of a tree."""
    if len(leaves) <= 1:
        return
    i = leaves.index(v)
    for _ in range(i):
        bw.bit(1)
    if i + 1 < len(leaves):
        bw.bit(0)


def emit(bw, leaves, wide):
    """Writes a tree; an empty one is marked absent."""
    if not leaves:
        bw.bit(0)
        return
    bw.bit(1)
    low = high = None
    if wide:
        low = sorted({v & 255 for v in leaves}, key=lambda x: [v & 255 for v in leaves].index(x))
        high = sorted({v >> 8 for v in leaves}, key=lambda x: [v >> 8 for v in leaves].index(x))
        emit(bw, low, False)
        emit(bw, high, False)
        for e in (0xFFFF, 0xFFFE, 0xFFFD):
            bw.bits(e, 16)
    for i, v in enumerate(leaves):
        if i + 1 < len(leaves):
            bw.bit(1)
        bw.bit(0)
        if wide:
            code(bw, low, v & 255)
            code(bw, high, v >> 8)
        else:
            bw.bits(v, 8)
    bw.bit(0)


def pad4(b):
    """Pads to a multiple of four bytes."""
    return bytes(b) + b"\0" * (-len(b) % 4)


def build(w, h, trees, frames, audio_rate=0):
    """A whole clip from its size, trees and frames."""
    bw = Bits()
    for leaves in trees:
        emit(bw, leaves, True)
    tb = pad4(bw.b)
    chunks, types = [], []
    for pal, aud, vid in frames:
        c, t = b"", 0
        if pal:
            rec = pad4(b"\0" + pal)
            c += bytes((len(rec) // 4,)) + rec[1:]
            t |= 1
        if aud:
            c += aud
            t |= 2
        c = pad4(c + vid)
        chunks.append(c)
        types.append(t)
    out = b"SMK2" + struct.pack("<5I", w, h, len(frames), (-7692) & 0xFFFFFFFF, 0)
    out += struct.pack("<7I", 65536, 0, 0, 0, 0, 0, 0) + struct.pack("<I", len(tb)) + b"\0" * 16
    out += struct.pack("<7I", audio_rate, 0, 0, 0, 0, 0, 0) + struct.pack("<I", 0)
    out += b"".join(struct.pack("<I", len(c)) for c in chunks) + bytes(types) + tb + b"".join(chunks)
    return out


def audio_chunk(samples):
    """One delta coded audio chunk."""
    deltas = [(samples[i] - samples[i - 1]) & 255 for i in range(1, len(samples))]
    leaves = []
    for d in deltas:
        if d not in leaves:
            leaves.append(d)
    leaves = leaves or [0]
    bw = Bits()
    bw.bit(1)
    bw.bit(0)
    bw.bit(0)
    emit(bw, leaves, False)
    bw.bits(samples[0], 8)
    for d in deltas:
        code(bw, leaves, d)
    body = bytes(bw.b)
    return struct.pack("<II", len(body) + 8, len(samples)) + body


def main():
    """Writes the seed files."""
    out = Path(__file__).resolve().parent / "smk-seeds"
    out.mkdir(exist_ok=True)
    mono, full, void, solid = 0, 1, 2, 3
    d_mono, d_full, d_void, d_solid = mono, full | (0 << 2), void | (3 << 2), solid | (7 << 8)
    types = [d_solid, d_mono, d_full, d_void]
    mclr, mmap, fullv = [0x0102], [0x8421], [0x0403, 0x0605]
    v0 = Bits()
    code(v0, types, d_solid)
    code(v0, types, d_mono)
    code(v0, types, d_full)
    for _ in range(4):
        code(v0, fullv, 0x0605)
        code(v0, fullv, 0x0403)
    code(v0, types, d_solid)
    v1 = Bits()
    code(v1, types, d_void)
    pal = bytes((0, 0, 0, 63, 0, 0, 0, 63, 0, 0xFF, 0xFC))
    trees = [mmap, mclr, fullv, types]
    video = build(8, 8, trees, [(pal, b"", bytes(v0.b)), (b"", b"", bytes(v1.b))])
    (out / "video.seed").write_bytes(video)
    samples = [128, 130, 127, 127, 0, 255, 1, 200, 128]
    withaudio = build(8, 8, trees, [(pal, audio_chunk(samples), bytes(v0.b))], audio_rate=0xC0000000 | 11025)
    (out / "audio.seed").write_bytes(withaudio)


main()
