# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the seed files of the fuzz target for a campaign as one file into tests/fuzz/campaign-file-seeds: one of our
samples and a tiny campaign as archives, whole and with one fault each (docs/design/campaign-next.md section 6.5).
No game data. Run: py -3 -I tests/fuzz/make_campaign_file_seeds.py"""
import importlib.util
import json
from pathlib import Path

HERE = Path(__file__).parent
SAMPLES = HERE.parent.parent / "docs/design/campaign-format"  # in one piece: test_documents_list.py looks for it
SPEC = importlib.util.spec_from_file_location("make_mod_seeds", HERE / "make_mod_seeds.py")
assert SPEC is not None and SPEC.loader is not None
MODS = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODS)  # the same builder of archives, whole and lying ones
archive = MODS.archive

TINY = {"format": "openmoo2-campaign", "format_version": "1.0",
        "package": {"id": "example.seed", "version": "1.0.0", "title": "title", "authors": [{"name": "OpenMOO2 project"}],
                    "licence": "CC0-1.0", "languages": ["en"], "default_language": "en"},
        "start": "end", "nodes": [{"id": "end", "kind": "ending", "title": "title", "result": "victory"}]}


def sample(name: str) -> list[tuple[str, bytes]]:
    """The files of one of our samples, by their names in the archive, with the ends of lines git has."""
    folder = SAMPLES / name
    return [(p.relative_to(folder).as_posix(), p.read_bytes().replace(b"\r\n", b"\n"))
            for p in sorted(folder.rglob("*")) if p.suffix in (".json", ".lua")]


def main() -> None:
    """Writes the seed files."""
    out = HERE / "campaign-file-seeds"
    out.mkdir(exist_ok=True)
    main_file = json.dumps(TINY, indent=1).encode()
    tiny = [("campaign.json", main_file), ("text/en.json", b'{ "title": "Seed" }')]
    script = [("campaign.json", main_file.replace(b'"start"', b'"script": "script/main.lua", "start"', 1)), tiny[1],
              ("script/main.lua", b"on('turn_end', function(event) end)\n")]
    seeds = {
        "whole": archive(tiny),
        "stored": archive(tiny, deflated=False),
        "sample": archive(sample("three-endings")),
        "script": archive(script),
        "for-people": archive([("text/", b""), *tiny, ("readme.txt", b"hello"), ("licence.txt", b"CC0")]),
        "not-listed": archive([*tiny, ("text/fr.json", b"{}")]),
        "no-main": archive(tiny[1:]),
        "deeper": archive([("mine/" + name, data) for name, data in tiny]),
        "bad-way-out": archive([*tiny, ("../../evil.json", b"x")]),
        "bad-kind": archive([*tiny, ("text/run.exe", b"MZ")]),
        "bad-twice": archive([*tiny, tiny[1]]),
        "bad-growth": archive([*tiny, ("text/fr.json", b" " * 1_000_000)]),
        "bad-size": archive(tiny, size=0x7FFFFFFF),
        "bad-sum": archive(tiny, crc=1),
        "bad-two-names": archive(tiny, local_name="campaign.jsom"),
        "bad-one-place": archive(tiny, same_place=True),
        "bad-tail": archive(tiny, tail=b"more"),
        "bad-head": archive(tiny, head=b"MZ program"),
    }
    for name, data in seeds.items():
        (out / f"{name}.seed").write_bytes(data)


if __name__ == "__main__":
    main()
