# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the synthetic seed files of the disc fuzz target into tests/fuzz/disc-seeds (no game data): a tiny ISO 9660
volume in the three layouts (2048, MODE1/2352, MODE2/2352) and two cue sheets. Run: py -3 -I tests/fuzz/make_disc_seeds.py"""
from pathlib import Path


def both32(x: int) -> bytes:
    """A number in both byte orders, as ISO 9660 stores it."""
    return x.to_bytes(4, "little") + x.to_bytes(4, "big")


def record(ident: bytes, lba: int, size: int, directory: bool) -> bytes:
    """One ISO 9660 directory record."""
    n = 33 + len(ident)
    n += n % 2
    r = bytearray(n)
    r[0] = n
    r[2:10] = both32(lba)
    r[10:18] = both32(size)
    r[18:21] = bytes([96, 12, 13])
    r[25] = 2 if directory else 0
    r[28:32] = b"\x01\x00\x00\x01"
    r[32] = len(ident)
    r[33:33 + len(ident)] = ident
    return bytes(r)


def build_iso() -> bytes:
    """A tiny volume with a few files."""
    sectors = 21
    iso = bytearray(sectors * 2048)
    pvd = bytearray(2048)
    pvd[0] = 1
    pvd[1:6] = b"CD001"
    pvd[6] = 1
    pvd[40:72] = b"SEED".ljust(32)
    pvd[80:88] = both32(sectors)
    pvd[128:132] = b"\x00\x08\x08\x00"
    pvd[156:190] = record(b"\x00", 18, 2048, True)
    iso[16 * 2048:17 * 2048] = pvd
    iso[17 * 2048] = 255
    iso[17 * 2048 + 1:17 * 2048 + 6] = b"CD001"
    iso[17 * 2048 + 6] = 1
    root = record(b"\x00", 18, 2048, True) + record(b"\x01", 18, 2048, True)
    root += record(b"SUB", 19, 2048, True) + record(b"A.LBX;1", 20, 100, False)
    iso[18 * 2048:18 * 2048 + len(root)] = root
    sub = record(b"\x00", 19, 2048, True) + record(b"\x01", 18, 2048, True) + record(b"B.LBX;1", 20, 50, False)
    iso[19 * 2048:19 * 2048 + len(sub)] = sub
    iso[20 * 2048:20 * 2048 + 100] = bytes(range(100))
    return bytes(iso)


def raw(iso: bytes, mode: int) -> bytes:
    """The volume in raw 2352 byte sectors of the given mode."""
    out = bytearray()
    for n in range(len(iso) // 2048):
        f = bytearray(2352)
        f[1:11] = b"\xff" * 10
        f[15] = mode
        at = 16
        if mode == 2:
            f[18] = f[22] = 8
            at = 24
        f[at:at + 2048] = iso[n * 2048:(n + 1) * 2048]
        out += f
    return bytes(out)


def mds(mode: int, stride: int, start: int, length: int) -> bytes:
    """An Alcohol 120% descriptor with one data track (header 0x58, session block, one 80-byte track block, extra)."""
    tracks_at = 0x58 + 24
    extra_at = tracks_at + 80
    d = bytearray(extra_at + 8)
    d[0:16] = b"MEDIA DESCRIPTOR"
    d[0x10], d[0x11], d[0x14] = 1, 3, 1
    d[0x50:0x54] = (0x58).to_bytes(4, "little")
    d[0x58 + 10] = 1
    d[0x58 + 20:0x58 + 24] = tracks_at.to_bytes(4, "little")
    d[tracks_at] = mode
    d[tracks_at + 4] = 1
    d[tracks_at + 12:tracks_at + 16] = extra_at.to_bytes(4, "little")
    d[tracks_at + 16:tracks_at + 18] = stride.to_bytes(2, "little")
    d[tracks_at + 40:tracks_at + 48] = start.to_bytes(8, "little")
    d[extra_at + 4:extra_at + 8] = length.to_bytes(4, "little")
    return bytes(d)


def main() -> None:
    """Writes the seed files."""
    out = Path(__file__).parent / "disc-seeds"
    out.mkdir(exist_ok=True)
    iso = build_iso()
    (out / "plain.seed").write_bytes(iso)
    (out / "mode1.seed").write_bytes(raw(iso, 1))
    (out / "mode2.seed").write_bytes(raw(iso, 2))
    (out / "mds1.seed").write_bytes(mds(0xAA, 2352, 0, 21))
    (out / "mds2.seed").write_bytes(mds(0xAB, 2448, 2352 * 3, 18))
    (out / "cue1.seed").write_bytes(b'FILE "a b.bin" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 00 00:00:00\r\n    INDEX 01 00:02:00\r\n')
    (out / "cue2.seed").write_bytes(b"REM x\nFILE a.bin BINARY\nTRACK 01 AUDIO\nINDEX 01 00:00:00\nTRACK 02 MODE2/2352\nINDEX 01 03:10:20\n")


if __name__ == "__main__":
    main()
