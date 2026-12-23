# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Turns captured played auto-resolve battles into data-gated test cases for the C++ port (issue #120).

    py -3 -I original/tools/combat_battle_cases.py --out DIR NAME=RINGDIR|SAVE [NAME=RINGDIR|SAVE ...]

A ring directory is what `oracle/combat_spot.py ring` wrote after a battle in the running original (the auto-resolve
records, the round globals and the random state before and after the round loop, `ring.json`); SAVE is the save the
battle was played from (only its player table is read: scanner technologies). For every battle the model must
reproduce the original (result, random state, every record byte) with one of the two colony settings (a colony takes
part or not); the case file DIR/NAME.case records which. The files contain data of the player's game (records, player
table): keep them under local/, never commit them. The C++ test tests/sim/combat_played_test.cpp reads them from the
folder named by OPENMOO2_COMBAT_BATTLES and must reproduce them with its own port.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import combat as C  # noqa: E402
import combat_rules  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

PLAYERS_AT = 0x1AA0E


def run_model(rules, ring, q1, g1, g2, players, colony_slot):
    """Runs the model on one captured battle from its recorded start."""
    def g(addr, size=2):
        return int.from_bytes(g1[addr - 0x191880:addr - 0x191880 + size], "little")
    n = g(0x1918C0)
    b = C.Battle(max(n, 12), rules, Moo2Rng(ring[0]["rng"]), n_missiles=1, n_players=8, n_leaders=1)
    b.player_buf[:] = players
    b.q_buf[:len(q1)] = q1[:len(b.q_buf)]
    b.count, b.attacker_count, b.turn = n, g(0x1918A2), g(0x191890)
    b.attacker_player, b.defender_player = g(0x1918AC), g(0x19188E)
    b.colony_flags, b.colony_slot = g2[0x16], colony_slot
    b.remove_building = lambda c, k: 40
    res = C.s16(b.q_rounds(rules.weapons[38].dmax))
    return b, res, n


def export(name: str, ring_dir: Path, save: Path, out: Path, rules) -> str:
    """The C++ text of one captured battle."""
    ring = json.loads((ring_dir / "ring.json").read_text())
    q1, q2 = (ring_dir / "ring-1-q.bin").read_bytes(), (ring_dir / "ring-2-q.bin").read_bytes()
    g1, g2 = (ring_dir / "ring-1-g1.bin").read_bytes(), (ring_dir / "ring-1-g2.bin").read_bytes()
    players = save.read_bytes()[PLAYERS_AT:PLAYERS_AT + 8 * C.PLAYER_REC]
    want = C.s16(ring[1]["result"] & 0xFFFF)
    for slot in (-1, 0):
        try:
            b, res, n = run_model(rules, ring, q1, g1, g2, players, slot)
        except C.ModelFault:
            continue
        if res == want and b.rng.state == ring[1]["rng"] and bytes(b.q_buf[:n * 0x21]) == q2[:n * 0x21]:
            break
    else:
        raise SystemExit(f"{name}: the model does not reproduce the original with either colony setting")
    text = (f"name={name}\nrng0={ring[0]['rng']}\nrng1={ring[1]['rng']}\nresult={want}\ncount={n}\n"
            f"acount={int.from_bytes(g1[0x1918A2 - 0x191880:0x1918A2 - 0x191880 + 2], 'little')}\n"
            f"turn={int.from_bytes(g1[0x191890 - 0x191880:0x191890 - 0x191880 + 2], 'little')}\n"
            f"att={int.from_bytes(g1[0x1918AC - 0x191880:0x1918AC - 0x191880 + 2], 'little')}\n"
            f"def={int.from_bytes(g1[0x19188E - 0x191880:0x19188E - 0x191880 + 2], 'little')}\n"
            f"cflags={g2[0x16]}\ncslot={slot}\nq1={q1[:n * 0x21].hex()}\nq2={q2[:n * 0x21].hex()}\nplayers={players.hex()}\n")
    (out / f"{name}.case").write_text(text, encoding="utf-8", newline="\n")
    return f"{name}: {n} records, colony slot {slot}, result {want}, {b.turn} rounds"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", required=True)
    ap.add_argument("battles", nargs="+", help="NAME=RINGDIR|SAVE")
    a = ap.parse_args()
    rules, _g, _arm = combat_rules.read_rules()
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    for spec in a.battles:
        name, rest = spec.split("=", 1)
        ring_dir, save = rest.split("|", 1)
        print(export(name, Path(ring_dir), Path(save), out, rules))
    return 0


if __name__ == "__main__":
    sys.exit(main())
