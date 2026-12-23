# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Played-battle spot check of the auto-resolve model (issue #89). Data-gated, owner's PC only, headless instance.

  py -3 -I original/tools/oracle/combat_spot.py prepare OUT.GAM [ships|colony|bombs]  edits a start save: one hostile AI frigate at the
                                                                       human home star, war declared (start save from
                                                                       local/tmp/savefields/saves)
  py -3 -I original/tools/oracle/combat_spot.py run OUT.GAM --id 1    boots, loads, installs the hooks, ends the turn
                                                                       and stops at the "select combat" dialog; click the
                                                                       fleet icon (172, 351) with `turncmp` clicks, read
                                                                       the ring with `ring`
  combat_spot.py ring --id 1 DIR     dumps the two snapshots (records, globals) into DIR
  combat_spot.py compare DIR SAVE     runs the model from snapshot 1 (oracle venv python) and compares snapshot 2
Result of 2026-12-15 in docs/re/combat.md section 9.
"""
from __future__ import annotations

import json
import struct
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent / "turncmp"))
import combat_hook as H  # noqa: E402


def make_save(src: Path, out: Path, mode: str = "ships") -> None:
    """mode "ships": the first played battle (the human frigates attack the AI frigate at the human home star).
    "colony": the human ships attack the home colony of AI empire 1 (its frigate has left; the colony has all four
    defence flags); the attack target is picked on the planet in the dialog. "bombs": only the beam defence flag, the human attacker
    on hull class 5 (bombs) and the human knowing the bomb of tech #119."""
    d = bytearray(src.read_bytes())
    o = 0x21F58 + 1 * 0x81                      # AI empire 1's second frigate
    assert d[o + 0x5D] == 1 and d[o + 0x64] == 0
    d[0x1AA0E + 0x897 + 1] = 0                  # war_pending of the human against empire 1 (starts at the turn end)
    if mode == "ships":
        struct.pack_into("<H", d, o + 0x65, 7)  # star 7 = the human home star
        struct.pack_into("<HH", d, o + 0x67, 334, 124)
    else:
        struct.pack_into("<H", d, o + 0x65, 9)  # the AI frigate waits at star 9 (an empty star)
        struct.pack_into("<HH", d, o + 0x67, 589, 313)
        for i in (6, 7, 8):                     # the human ships move to star 4, the home star of empire 1
            r = 0x21F58 + i * 0x81
            assert d[r + 0x63] == 0
            struct.pack_into("<H", d, r + 0x65, 4)
            struct.pack_into("<HH", d, r + 0x67, 694, 74)
        c = 0x25D + 0 * 0x169                   # the colony of empire 1 (slot 0)
        assert d[c] == 1
        for off in (0x150, 0x151, 0x160, 0x165) if mode == "colony" else (0x151,):
            d[c + off] = 1
    if mode == "bombs":
        for i in (6, 7):
            d[0x21F58 + i * 0x81 + 0x10] = 5    # hull class 5: 25 bombs each
        d[0x1AA0E + 0x117 + 119] = 3
    out.write_bytes(d)


def instance(n: int):
    """The headless instance with this id (imports the turn harness on demand)."""
    import turncmp as T
    T.ALLOWED_IDS = (n,)
    return T, T.Instance(n, print)


def cmd_run(save: Path, n: int) -> None:
    """prepare step "run": loads the save in the original and installs the hooks."""
    T, _ = instance(n)
    import session as S
    i = S.load(n, save)
    print("hook stub bytes", H.install(i.mem, i.put))
    i.click(T.TURN_BUTTON, 0.5)
    i.hl("mouse", "--id", n, 300, 440, "move")
    time.sleep(25)
    print("at the select-combat dialog; click the fleet icon, then `ring`; stop with `headless.ps1 stop --id`", n)


def cmd_ring(n: int, out: Path) -> None:
    """Writes the captured entries of the ring buffer to files."""
    _, i = instance(n)
    out.mkdir(parents=True, exist_ok=True)
    ents = H.read(i.mem)
    for e in ents:
        for k in ("q", "g1", "g2"):
            (out / f"ring-{e['hook']}-{k}.bin").write_bytes(e[k])
    json.dump([{k: v for k, v in e.items() if not isinstance(v, bytes)} for e in ents], open(out / "ring.json", "w"))
    print(len(ents), "snapshots")


def _compare_loader(d: Path, save: Path, ring: list, w, g, g2) -> bool:
    """The side loader of the model (with the ported tech lookups) against the records the original's loader built
    in the played battle: tables of the saved game in, the records at the first hook out. Leaders are not modelled
    here (the start game has none on the ships)."""
    import combat as C
    import combat_callees as X
    from moo2rng import Moo2Rng
    q1 = (d / "ring-1-q.bin").read_bytes()
    n = g(0x1918C0)
    data = save.read_bytes()
    b = C.Battle(16, w.rules, Moo2Rng(ring[0]["rng"]), n_missiles=8, n_players=8, n_leaders=67)
    b.ship_tab = bytearray(data[0x21F58:0x21F58 + 16 * 0x81])
    b.colony_tab = bytearray(data[0x25D:0x25D + 4 * 0x169])
    b.player_buf[:] = data[0x1AA0E:0x1AA0E + 8 * 0xEA9]
    b.use_tech_lookups(X.TechTables.read(w.o.r16, w.o.r8))
    ref = C.Battle(16, w.rules, Moo2Rng(0))
    ref.q_buf[:len(q1)] = q1[:len(ref.q_buf)]
    att = [ref.q[i].ship for i in range(1, 1 + g(0x1918A2))]
    dfn = [ref.q[i].ship for i in range(1 + g(0x1918A2), n) if ref.q[i].ship != -1]
    b.attacker_player, b.defender_player = g(0x1918AC), g(0x19188E)
    b.colony_slot = int(__import__("os").environ.get("SPOT_COLONY", "-1"))
    b.count = 1
    b.q_load_side(att, len(att), 0, 0, 0)
    b.q_load_side(dfn, len(dfn), 0, 0, 0)
    ok = bytes(b.q_buf[:n * 0x21]) == q1[:n * 0x21] and b.colony_flags == g2[0x16]
    print(f"loader: {n} records {'equal' if ok else 'DIFFER'} (colony flags model {b.colony_flags} original {g2[0x16]})")
    return ok


def cmd_compare(d: Path, save: Path) -> int:
    """Runs our model on the captured battle and compares with the original's result."""
    import combat as C
    from moo2rng import Moo2Rng
    from oracle import check_combat as K
    ring = json.load(open(d / "ring.json"))
    q1, q2 = (d / "ring-1-q.bin").read_bytes(), (d / "ring-2-q.bin").read_bytes()
    g1, g2 = (d / "ring-1-g1.bin").read_bytes(), (d / "ring-1-g2.bin").read_bytes()

    def g(addr, size=2):
        return int.from_bytes(g1[addr - 0x191880:addr - 0x191880 + size], "little")
    n = g(0x1918C0)
    w = K.World(str(K.default_exe()))
    b = C.Battle(12, w.rules, Moo2Rng(ring[0]["rng"]), n_missiles=8, n_players=8, n_leaders=67)
    b.player_buf[:] = save.read_bytes()[0x1AA0E:0x1AA0E + 8 * 0xEA9]
    b.q_buf[:len(q1)] = q1[:len(b.q_buf)]
    b.count, b.attacker_count, b.turn = n, g(0x1918A2), g(0x191890)
    b.attacker_player, b.defender_player = g(0x1918AC), g(0x19188E)
    b.colony_flags, b.colony_slot = g2[0x16], int(__import__("os").environ.get("SPOT_COLONY", "-1"))
    b.remove_building = lambda c, k: 40
    res = C.s16(b.q_rounds(w.rules.weapons[38].dmax))
    loader_ok = _compare_loader(d, save, ring, w, g, g2)
    ok = loader_ok and (res == C.s16(ring[1]["result"] & 0xFFFF) and b.rng.state == ring[1]["rng"]
          and bytes(b.q_buf[:n * 0x21]) == q2[:n * 0x21])
    print(f"model result {res}, original {C.s16(ring[1]['result'] & 0xFFFF)}; rng model {b.rng.state:#x} original "
          f"{ring[1]['rng']:#x}; records {'equal' if bytes(b.q_buf[:n * 0x21]) == q2[:n * 0x21] else 'DIFFER'}")
    return 0 if ok else 1


def main(argv: list[str]) -> int:
    if len(argv) >= 3 and argv[0] == "prepare":
        make_save(next(b / "local/tmp/savefields/saves/start-3500.1.GAM" for b in HERE.parents if (b / "local/tmp/savefields").is_dir()),
                  Path(argv[1]), argv[2] if len(argv) > 2 else "ships")
        return 0
    n = int(argv[argv.index("--id") + 1]) if "--id" in argv else 1
    if argv[0] == "run":
        cmd_run(Path(argv[1]), n)
    elif argv[0] == "ring":
        cmd_ring(n, Path(argv[-1]))
    elif argv[0] == "compare":
        return cmd_compare(Path(argv[1]), Path(argv[2]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
