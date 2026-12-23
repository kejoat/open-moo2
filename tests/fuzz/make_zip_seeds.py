# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the synthetic seed files of the zip fuzz target into tests/fuzz/zip-seeds (no game data): a small archive
with a stored, a fixed-Huffman and a dynamic-Huffman entry and a directory, one with a dynamic entry only, and a
bare deflate stream. Run: py -3 -I tests/fuzz/make_zip_seeds.py"""
import struct
import zlib
from pathlib import Path


def raw(data: bytes, strategy: int = zlib.Z_DEFAULT_STRATEGY) -> bytes:
    """A raw deflate stream."""
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9, strategy)
    return c.compress(data) + c.flush()


def build(items: list[tuple[str, bytes, bool, int]]) -> bytes:
    """items: (name, data, deflated, strategy)"""
    out = bytearray()
    central = bytearray()
    for name, data, deflated, strategy in items:
        body = raw(data, strategy) if deflated else data
        method = 8 if deflated else 0
        crc = zlib.crc32(data)
        n = name.encode()
        off = len(out)
        out += struct.pack("<IHHHIIIIHH", 0x04034B50, 20, 0, method, 0, crc, len(body), len(data), len(n), 0) + n + body
        central += struct.pack("<IHHHHIIIIHHHHHII", 0x02014B50, 20, 20, 0, method, 0, crc, len(body), len(data),
                               len(n), 0, 0, 0, 0, 0, off) + n
    cd = len(out)
    out += central
    out += struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, len(items), len(items), len(central), cd, 0)
    return bytes(out)


def main() -> None:
    """Writes the seed files."""
    out = Path(__file__).parent / "zip-seeds"
    out.mkdir(exist_ok=True)
    text = b"".join(b"line %d: the quick brown fox jumps over the lazy dog; " % (i % 7) for i in range(40))
    (out / "mixed.seed").write_bytes(build([("A.LBX", b"stored content", False, 0),
                                            ("sub/B.LBX", b"abcabcabc hello hello hello", True, zlib.Z_FIXED),
                                            ("C.LBX", text, True, zlib.Z_DEFAULT_STRATEGY),
                                            ("dir/", b"", False, 0)]))
    (out / "dynamic.seed").write_bytes(build([("C.LBX", text, True, zlib.Z_DEFAULT_STRATEGY)]))
    (out / "deflate.seed").write_bytes(raw(text))


if __name__ == "__main__":
    main()
