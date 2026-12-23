# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the expected results of the galaxy generator model (galaxygen.py) for a list of new games as a plain text
case file, which the data-gated C++ parity test of the remake reads (tests/sim/galaxy_parity_test.cpp,
OPENMOO2_GALAXY_CASES). The case file holds results derived from the player's data (name order, positions): keep it
under local/, never commit it.

  py -3 -I original/tools/galaxygen_cases.py --install DIR --runs RUNS_DIR --out local/tmp/galaxy-cases.txt [TAG...]

RUNS_DIR holds one folder per recorded new game (info.txt, players.bin, leaders.bin, stars.bin as written by the
recording harness of #70). Without TAG every folder is exported. Case file format: see docs/tools/rule-tables.md,
section "Galaxy parity cases".
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import galaxygen as G  # noqa: E402


def races_from(players: bytes, n: int) -> list:
    """The race picks read from player records."""
    out = []
    for k in range(n):
        p = players[k * 0xEA9:(k + 1) * 0xEA9]
        out.append(G.Race(race=p[0x25], low_g=bool(p[0x8A9]), high_g=bool(p[0x8AA]), water_dweller=bool(p[0x8AB]),
                          large_home=bool(p[0x8AD]), minerals=struct.unpack_from('<b', p, 0x8AE)[0],
                          artifacts=bool(p[0x8AF]), no_food=bool(p[0x8B1]), growth=p[0x8A0],
                          underground=bool(p[0x8AC]), poor_food=bool(p[0x8B0]), pollution_proof=bool(p[0x8B6]),
                          tech_pop5=p[0x11A] == 3, tech_food=p[0x134] == 3, tech_grav=p[0x19A] == 3))
    return out


def load_run(d: Path):
    """Seed and settings of one recorded run."""
    info = (d / 'info.txt').read_text().split()
    seed = int(info[info.index('galaxy_seed') + 1], 16)
    st = bytes.fromhex(info[info.index('settings(0x191caf..)') + 1])
    s = dict(difficulty=st[1], players=st[2], size=st[3], age=st[4], tech=st[6])
    # an advanced start values planets by the empires' technologies at the time of its colony step: use the snapshot
    # of that moment when the harness recorded one
    pre = d / 'pre_players.bin'
    races = races_from((pre if pre.exists() else d / 'players.bin').read_bytes(), s['players'])
    leaders = []
    if (d / 'leaders.bin').exists():
        lt = (d / 'leaders.bin').read_bytes()
        stars = (d / 'stars.bin').read_bytes()
        for h in range(67):
            v = struct.unpack_from('<b', lt, h * 0x3B + 0x39)[0]
            loc = struct.unpack_from('<h', lt, h * 0x3B + 0x35)[0]
            if v == 5 and 0 <= loc < 72 and stars[loc * 0x71 + 0x28] == 8:
                v = -1                      # placed by the step itself
            leaders.append(v)
    return seed, s, races, leaders


def write_case(out, tag: str, seed: int, s: dict, races: list, leaders: list, data) -> None:
    """Writes one case: the settings and the tables the model built."""
    gen = G.Generator(G.Settings(seed, s['size'], s['age'], s['players'], s['difficulty'], races, leaders,
                                 s.get('tech', 1)), data, trace=True).run()
    out.write(f"case {tag} seed {seed:#x} size {s['size']} age {s['age']} players {s['players']} "
              f"difficulty {s['difficulty']} tech {s.get('tech', 1)}\n")
    for r in races:
        out.write(f"race {int(r.low_g)} {int(r.high_g)} {int(r.water_dweller)} {int(r.large_home)} {r.minerals} "
                  f"{int(r.artifacts)} {int(r.no_food)} {r.growth} {int(r.underground)} {int(r.poor_food)} "
                  f"{int(r.pollution_proof)} {int(r.tech_pop5)} {int(r.tech_food)} {int(r.tech_grav)}\n")
    if leaders:
        out.write('leaders ' + ' '.join(str(v) for v in leaders) + '\n')
    out.write(f'draws {len(gen.trace)}\n')
    for nx, ny, kind in gen.nebulae:
        out.write(f'nebula {nx} {ny} {kind}\n')
    for i in range(gen.star_total):
        orbits = ' '.join(str(gen.orbit(i, o)) for o in range(5))
        blocked = gen.stars[i * G.STAR_REC + G.S_BLOCKED:i * G.STAR_REC + G.S_BLOCKED + 9].hex()
        out.write(f"star {i} {gen.name_order[i]} {gen.x(i)} {gen.y(i)} {gen.sget(i, G.S_SIZE)} "
                  f"{gen.sget(i, G.S_OWNER, True)} {gen.sget(i, G.S_PICTURE)} {gen.cls(i)} "
                  f"{gen.sget(i, G.S_SPECIAL)} {gen.sget(i, G.S_WORMHOLE, True)} {orbits} {blocked} "
                  f"{gen.sget(i, G.S_VISITED)} {gen.sget(i, G.S_IN_NEBULA)}\n")
    for p in range(gen.bodies_used):
        col = struct.unpack_from('<h', gen.planets, p * G.PLANET_REC)[0]
        f = [gen.pget(p, o) for o in (G.P_STAR, G.P_ORBIT, G.P_KIND, G.P_SIZE, G.P_GRAVITY, G.P_ZONE, G.P_CLIMATE,
                                      G.P_PICTURE, G.P_MINERALS, G.P_FOOD, G.P_FARMS, G.P_SPECIAL)]
        out.write(f'planet {p} {col} ' + ' '.join(str(v) for v in f) + '\n')
    out.write('homes ' + ' '.join(str(p) for p in gen.home_planets) + '\n')
    out.write('colonies ' + ' '.join(f'{o}:{p}' for o, p in gen.colonies) + '\n')
    out.write('end\n')


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--install', required=True, type=Path)
    ap.add_argument('--runs', required=True, type=Path)
    ap.add_argument('--out', required=True, type=Path)
    ap.add_argument('tags', nargs='*')
    a = ap.parse_args(argv)
    data = G.PlayerData.load(a.install)
    tags = a.tags or sorted(p.name for p in a.runs.iterdir() if (p / 'info.txt').exists())
    with a.out.open('w', newline='\n') as out:
        for tag in tags:
            seed, s, races, leaders = load_run(a.runs / tag)
            write_case(out, tag, seed, s, races, leaders, data)
    print(f'{len(tags)} cases written to {a.out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
