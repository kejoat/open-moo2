# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the seed files of the mod fuzz target into tests/fuzz/mod-seeds: made-up mods, whole and with one fault each
(docs/design/campaign-next.md section 6.5), and the single files of one. No game data.
Run: py -3 -I tests/fuzz/make_mod_seeds.py"""
import json
import struct
import zlib
from pathlib import Path

HEAD = {"id": "example.seed", "version": "1.0.0", "title": "title", "summary": "summary",
        "authors": [{"name": "OpenMOO2 project", "role": "author"}], "licence": "CC0-1.0", "languages": ["en", "de"],
        "default_language": "en", "needs_game": "0.1.0",
        "needs_mods": [{"id": "example.other", "version": "1.2.0", "sha256": "0" * 64}]}
MAIN = {"format": "openmoo2-mod", "format_version": "1.0", "package": HEAD, "after": ["example.third"],
        "not_with": [{"id": "example.old", "why": "why"}]}
WORDS = {"title": "Seed", "summary": "Two numbers.", "why": "Both change the yards."}
NUMBERS = {"set": {"council.interval": 20, "economy.building_cost.7": 45, "design.hull.2.0": 300}}
NAMES = {"building:7": "Yard of Ours", "technology:40": "Größe", "weapons:3": "Rays"}


def text(value: object) -> bytes:
    """A value as the authors write it: with lines."""
    return json.dumps(value, indent=1, ensure_ascii=False).encode()


def archive(files: list[tuple[str, bytes]], deflated: bool = True, **fault: object) -> bytes:
    """A zip archive; `fault` = local_name, size, crc, tail, head or same_place, to make the parts disagree."""
    out, directory = bytearray(fault.get("head", b"")), bytearray()
    for name, data in files:
        packer = zlib.compressobj(9, zlib.DEFLATED, -15)
        body = packer.compress(data) + packer.flush() if deflated else data
        size, crc = int(fault.get("size", len(data))), int(fault.get("crc", zlib.crc32(data)))
        method, at = 8 if deflated else 0, 0 if fault.get("same_place") else len(out)
        local, listed = str(fault.get("local_name", name)).encode(), name.encode()
        rest = struct.pack("<IIIHH", crc, len(body), size, 0, 0)
        out += struct.pack("<IHHHI", 0x04034B50, 20, 0, method, 0) + rest[:12] + struct.pack("<HH", len(local), 0)
        out += local + body
        directory += struct.pack("<IHHHHI", 0x02014B50, 20, 20, 0, method, 0) + rest[:12]
        directory += struct.pack("<HHHHHII", len(listed), 0, 0, 0, 0, 0, at) + listed
    end = struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, len(files), len(files), len(directory), len(out), 0)
    return bytes(out + directory + end) + bytes(fault.get("tail", b""))


def main() -> None:
    """Writes the seed files."""
    out = Path(__file__).parent / "mod-seeds"
    out.mkdir(exist_ok=True)
    whole = [("mod.json", text(MAIN)), ("text/en.json", text(WORDS)), ("text/de.json", text(WORDS)),
             ("rules/yards.json", text(NUMBERS))]
    plain = dict(MAIN, package={k: v for k, v in HEAD.items() if k != "needs_mods"})
    takes = dict(plain, replaces=["example.older", "example.other"])
    seeds = {
        "whole": archive(whole),
        "stored": archive([("mod.json", text(plain)), *whole[1:]], deflated=False),
        "folders": archive([("rules/", b""), *whole]),
        "other-kinds": archive([*whole, ("sounds/33.wav", b"RIFF"), ("pictures/buffer0/161.png", b"\x89PNG"),
                                ("names/en.json", b"{}"), ("readme.txt", b"hello")]),
        "replaces": archive([("mod.json", text(takes)), *whole[1:]]),
        "with-names": archive([*whole, ("names/en.json", text(NAMES)), ("names/de.json", text(NAMES))]),
        "bad-name": archive([*whole, ("names/en.json", text({"building:7": "Yard $\n", "house:1": "X"}))]),
        "scripts": archive([*whole, ("scripts/main.lua", b"return 1")]),
        "bad-way-out": archive([*whole, ("../../evil.json", b"x")]),
        "bad-drive": archive([*whole, ("c:/evil.json", b"x")]),
        "bad-kind": archive([*whole, ("rules/run.exe", b"MZ")]),
        "bad-twice": archive([*whole, whole[3]]),
        "bad-growth": archive([*whole, ("sounds/1.wav", b"\0" * 3_000_000)]),
        "bad-size": archive(whole, size=0x7FFFFFFF),
        "bad-sum": archive(whole, crc=1),
        "bad-two-names": archive(whole, local_name="mod.jsom"),
        "bad-one-place": archive(whole, same_place=True),
        "bad-tail": archive(whole, tail=b"more"),
        "bad-head": archive(whole, head=b"MZ program"),
        "main": text(plain),
        "words": text(WORDS),
        "numbers": text(NUMBERS),
        "names": text(NAMES),
        "lines": b"council.interval 0 0 20\ndesign.hull 2 0 300\neconomy.building_cost 0 7 45\n",
    }
    for name, data in seeds.items():
        (out / f"{name}.seed").write_bytes(data)


if __name__ == "__main__":
    main()
