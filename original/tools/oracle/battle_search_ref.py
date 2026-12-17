# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Runs the original's battle search of turn step 25 (0xE9D62) on a save in the routine oracle and writes the result
as a test case for the C++ port (issue #187 part 4, docs/re/turn-sequence.md section 9).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\battle_search_ref.py OUTDIR SAVE.GAM [...]
        [--variants N] [--seed S] [--tactical on|off|save] [--fight real|stub]

Per case: OUTDIR/NAME.GAM (the save the step starts from, a variant of the input when --variants > 0),
OUTDIR/NAME.after.GAM (the same save with the tables and globals as the original left them after the step) and
OUTDIR/NAME.case (text: settings, the answers of the stand-ins, every draw `rnd(n)` and the log of the stand-in calls).

The step runs for real with everything it calls, except the screen and these stand-ins (their arguments are logged, the
C++ port must make the same calls with the same arguments):
- the human's choice in the select-combat dialog (0xE7CDB): an answer drawn by this tool (skip, the first enemy fleet or
  the first enemy colony) and written to the case, the C++ test replays it;
- the tactical battle (0x47939, a human with Tactical Combat on): a result drawn by this tool, no table changes;
- what an attacker does to a colony it beat (0xE87D2: bombing, invasion, ...): not ported, logged;
- message queue entries (0xEF629), popups, the colony recalculation of a governor (0xE2D72), the monster wrapper
  (0xF9711), the end-of-combat message (0x40D40), colony destruction (0xDCDAC), the defender's net (0x3868F, answers
  "no net"), the Antaran counters, the elimination of an empire (0xE45FF, 0x233AB);
- the removal of a defence building (0x145EA): only the building byte is cleared (the colony recalculation is not
  ported); it keeps the caller's ECX (40) as the original does;
- with --fight stub also the auto-resolve battle 0x40148 itself (a drawn result, no table changes).
The variants move ships to other stars and set treaties (fleet_harness.mutate_fleets), so that battles happen. The AI data pass of
step 5 (0xD3D34) runs first, as in a turn (the AI's target choice reads its tables); the case covers both steps. Nothing
of the game leaves the machine: the cases hold the player's data and stay under local/.
"""
from __future__ import annotations

import argparse
import logging
import random
import struct
import sys
from pathlib import Path

from unicorn import UC_HOOK_CODE

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
from oracle.check_ai_colonies import patch_segment_ops  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402
from oracle.fleet_harness import MEMMOVE_SEGMENT_OPS, mutate_fleets  # noqa: E402
from oracle.save_state import TABLES, TAIL, TAIL_START, SaveState  # noqa: E402

log = logging.getLogger("battle_search_ref")

F_SEARCH, F_DATA_PASS = 0xE9D62, 0xD3D34
F_RANDOM, RNG_STATE = 0x1247A0, 0x1B1E34
G_TACTICAL_OFF, G_GAME_TYPE, G_PLAYER_NUM = 0x191CB4, 0x191F3A, 0x19199C
G_TARGET_COLONIES, G_TARGET_SIDES, G_SIDES, G_COLONIES = 0x1A238A, 0x1A23AA, 0x1A238C, 0x1A2380
# screen and timing routines: nothing to simulate
NOOP = {0x107AF: "auto_get", 0x1191CA: "auto_set", 0x107BA: "callback_set", 0x8A4C4: "ship_icons",
        0xFE8BE: "frame", 0xFE8BD: "frame2", 0x8A159: "fleet_palette", 0x84E9D: "mini_map", 0x1077D: "page_flip",
        0x127776: "clear", 0x1112EC: "heap_reset"}
# stand-ins whose calls are logged: address -> (name, argument registers, stack words)
LOGGED = {0x77423: ("message_box", (), 0), 0x3FDAA: ("message_box_titled", (), 0),
          0x1AFA0: ("sneak_attack_popup", (), 0), 0xC97DB: ("attacked_popup", (), 0),
          0xC6650: ("orion_flic", (), 0), 0x98282: ("orion_popup", (), 0),
          0xE87D2: ("colony_beaten", ("eax", "edx", "ebx", "ecx"), 0), 0xE4AB3: ("surrender", ("eax",), 0),
          0x980DB: ("orion_leader", ("eax",), 0),
          0xE2D72: ("colony_recalc", ("eax",), 0), 0xF9711: ("monster_update", ("eax", "edx", "ebx"), 0),
          0x40D40: ("combat_message", ("eax", "edx", "ebx", "ecx"), 1),
          0x646F9: ("antaran_defence", ("eax",), 0), 0x6474B: ("antaran_offence", ("eax",), 0),
          0xE45FF: ("eliminate", ("eax",), 0), 0x233AB: ("eliminated_event", ("eax",), 0)}
F_HUMAN_TARGET, F_DRAGON_POPUP, F_TACTICAL, F_STRATEGIC = 0xE7CDB, 0xCC735, 0x47939, 0x40148
F_MESSAGE, F_ALLOC_FIRST, F_ALLOC_NEXT = 0xEF629, 0x110CEE, 0x110D3C
F_REMOVE_BUILDING, F_DESTROY_COLONY, F_NET_APPLY = 0x145EA, 0xDCDAC, 0x3868F
G_INTERESTING, G_STARS, G_COLONIES_PTR, REC_STAR, REC_COLONY = 0x1A3124, 0x18B06C, 0x18AB18, 0x71, 0x169
TABLE_FILE_OFF = {name: v[0] for name, v in TABLES.items()}


def s16(v: int) -> int:
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


class Runner:
    def __init__(self, exe: Path, save: bytes):
        o = self.o = Oracle.from_exe(str(exe))
        patch_segment_ops(o)
        for addr, n in MEMMOVE_SEGMENT_OPS:
            o.write(addr, b"\x90" * n)
        self.st = SaveState(o, save)
        o._heap = self.st.nebula + 0x10000
        self.blocks = [o.alloc(0x30000) for _ in range(40)]
        self.draws: list[int] = []
        self.calls: list[tuple] = []
        o.uc.hook_add(UC_HOOK_CODE, self._on_random, None, F_RANDOM, F_RANDOM)

    def _on_random(self, uc, address, size, _):
        self.draws.append(uc.reg_read(__import__("unicorn").x86_const.UC_X86_REG_EAX))

    def _stubs(self, rng: random.Random, fight: str, answers: list) -> None:
        o = self.o
        for a in NOOP:
            o.replace(a, lambda oo, r: None)
        for a, (name, regs, nstack) in LOGGED.items():
            def fn(oo, r, name=name, regs=regs, nstack=nstack):
                self.calls.append((name, *[s32(r[x]) for x in regs],
                                   *[s32(oo.r32(r["esp"] + 4 * (k + 1))) for k in range(nstack)]))
            o.replace(a, fn, ret_pop=4 * nstack)
        used = {"n": 0}

        def alloc(oo, r):
            if used["n"] >= len(self.blocks):
                raise RuntimeError("out of heap blocks")
            a = self.blocks[used["n"]]
            used["n"] += 1
            oo.write(a, bytes(0x30000))
            return a
        o.replace(F_ALLOC_FIRST, alloc)
        o.replace(F_ALLOC_NEXT, alloc)

        def message(oo, r):
            sp = r["esp"]
            self.calls.append(("message", *[oo.r32(sp + 4 * k) for k in range(1, 7)]))
        o.replace(F_MESSAGE, message, ret_pop=0x18)

        def building(oo, r):
            colony, kind = s16(r["eax"]), s16(r["edx"])
            oo.w8(oo.r32(G_COLONIES_PTR) + colony * REC_COLONY + 0x136 + kind, 0)
            self.calls.append(("building_lost", colony, kind))
        o.replace(F_REMOVE_BUILDING, building)      # keeps the caller's ECX (the strength 40) like the original

        def destroy(oo, r):
            self.calls.append(("destroy_colony", (r["eax"] - oo.r32(G_COLONIES_PTR)) // REC_COLONY, s32(r["edx"])))
        o.replace(F_DESTROY_COLONY, destroy)

        def net(oo, r):
            self.calls.append(("net_apply", s32(r["eax"])))
            return 0
        o.replace(F_NET_APPLY, net)

        def human(oo, r):
            star, player = s16(r["eax"]), s16(r["edx"])
            oo.w16(r["ebx"], 0xFFFF)
            oo.w16(r["ecx"], 0xFFFF)
            nc, ns = s16(oo.r16(G_TARGET_COLONIES)), s16(oo.r16(G_TARGET_SIDES))
            if nc <= 0 and ns <= 0:
                self.calls.append(("human_target", star, player, -1, -1))
                return
            # what the dialog routine does before it asks: the empire flag, the star's visit bit, the current player
            oo.w8(G_INTERESTING + player, 1)
            star_rec = oo.r32(G_STARS) + star * REC_STAR
            oo.w8(star_rec + 0x33, oo.r8(star_rec + 0x33) | (1 << player))
            oo.w16(G_PLAYER_NUM, player)
            choice = rng.choice(["skip", "side", "side", "colony", "colony"])
            side, colony = -1, -1
            if choice == "side" and ns > 0:
                side = s16(oo.r16(G_SIDES))
            elif choice == "colony" and nc > 0:
                colony = s16(oo.r16(G_COLONIES))
            oo.w16(r["ebx"], side & 0xFFFF)
            oo.w16(r["ecx"], colony & 0xFFFF)
            answers.append(("human_answer", star, player, side, colony))
            self.calls.append(("human_target", star, player, side, colony))
        o.replace(F_HUMAN_TARGET, human)

        def dragon(oo, r):
            self.calls.append(("dragon_popup", s16(r["eax"]), s16(r["edx"])))
            return 0xFFFFFFFF
        o.replace(F_DRAGON_POPUP, dragon)

        def fleet(oo, ptr, n):
            return [s16(oo.r16(ptr + 2 * k)) for k in range(max(0, s16(n)))]

        def tactical(oo, r):
            res = rng.choice([-2, -1, 1, 2])
            sp = r["esp"]
            fa, fd = fleet(oo, r["eax"], r["edx"]), fleet(oo, r["ebx"], r["ecx"])
            answers.append(("tactical_result", res))
            self.calls.append(("tactical", s32(oo.r32(sp + 4)), s32(oo.r32(sp + 8)), s32(oo.r32(sp + 12)),
                               len(fa), *fa, len(fd), *fd, res))
            return res
        o.replace(F_TACTICAL, tactical, ret_pop=12)
        if fight == "stub":
            def strategic(oo, r):
                res = rng.choice([-2, -1, 0, 1, 2])
                answers.append(("strategic_result", res))
                self.calls.append(("strategic", res))
                return res
            o.replace(F_STRATEGIC, strategic, ret_pop=0x10)

    def run(self, save: bytes, rng: random.Random, tactical: str, fight: str) -> tuple[bytes, dict]:
        o = self.o
        self.st.load(save)
        o.w8(0x191F0D, 0)                       # no nebula pictures (not in a save)
        o.w8(G_GAME_TYPE, 0)
        o.w32(RNG_STATE, struct.unpack_from("<I", save, 0x257)[0])
        if tactical != "save":
            o.w8(G_TACTICAL_OFF, 1 if tactical == "off" else 0)
        self.draws, self.calls = [], []
        answers: list = []
        self._stubs(rng, fight, answers)
        seed = o.r32(RNG_STATE)
        o.call(F_DATA_PASS, max_insn=3_000_000_000)    # turn step 5: the AI tables the target choice reads
        self.calls.append(("step", 25))
        o.call(F_SEARCH, max_insn=4_000_000_000)
        after = bytearray(save)
        for name, off in TABLE_FILE_OFF.items():
            after[off:off + TABLES[name][1] * TABLES[name][2]] = self.st.read_table(name)
            cnt = TABLES[name][4]
            if cnt:
                after[TABLES[name][5]:TABLES[name][5] + 2] = o.read(cnt, 2)
        off = TAIL_START
        for dest, size in TAIL:
            after[off:off + size] = o.read(self.st.nebula if dest == "nebula" else dest, size)
            off += size
        after[0x257:0x25B] = struct.pack("<I", o.r32(RNG_STATE))
        info = dict(seed=seed, end=o.r32(RNG_STATE), tactical_off=o.r8(G_TACTICAL_OFF), answers=answers,
                    draws=list(self.draws), calls=list(self.calls))
        return bytes(after), info


def provoke_battles(save: bytes, rng: random.Random) -> bytes:
    """Moves warships of every empire to a star with a colony of another empire and sets war between the two."""
    b = bytearray(save)
    n_players = struct.unpack_from("<H", b, TABLES["player"][5])[0]
    n_ships = struct.unpack_from("<H", b, TABLES["ship"][5])[0]
    n_colonies = struct.unpack_from("<H", b, TABLES["colony"][5])[0]
    so, po, co, plo, sto = (TABLES[k][0] for k in ("ship", "player", "colony", "planet", "star"))
    colonies = [c for c in range(n_colonies) if b[co + c * 0x169] < n_players]
    for p in range(n_players):
        targets = [c for c in colonies if b[co + c * 0x169] != p]
        if not targets:
            continue
        c = rng.choice(targets)
        q = b[co + c * 0x169]
        planet = struct.unpack_from("<h", b, co + c * 0x169 + 2)[0]
        star = b[plo + planet * 0x11 + 2]
        for x, y in ((p, q), (q, p)):
            b[po + x * 0xEA9 + 0x627 + y] = rng.choice((4, 5, 6))
            b[po + x * 0xEA9 + 0x80E + y] = 0
        for i in range(n_ships):
            r = so + i * 0x81
            if b[r + 0x63] == p and b[r + 0x11] == 0 and b[r + 0x64] < 3 and rng.random() < 0.5:
                b[r + 0x64] = 0
                struct.pack_into("<h", b, r + 0x65, star)
                struct.pack_into("<h", b, r + 0x67, struct.unpack_from("<h", b, sto + star * 0x71 + 0xF)[0])
                struct.pack_into("<h", b, r + 0x69, struct.unpack_from("<h", b, sto + star * 0x71 + 0x11)[0])
    return bytes(b)


def write_case(out: Path, name: str, before: bytes, after: bytes, info: dict, fight: str) -> None:
    (out / f"{name}.GAM").write_bytes(before)
    (out / f"{name}.after.GAM").write_bytes(after)
    lines = ["# battle search case (original 0xE9D62 in the routine oracle; local data, never commit)",
             f"tactical_off {info['tactical_off']}", f"fight {fight}", f"seed {info['seed']:#010x}",
             f"end {info['end']:#010x}"]
    lines += [" ".join(str(x) for x in a) for a in info["answers"]]
    lines += [f"draw {n}" for n in info["draws"]]
    lines += ["call " + " ".join(str(x) for x in c) for c in info["calls"]]
    (out / f"{name}.case").write_text("\n".join(lines) + "\n", encoding="ascii")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out", type=Path)
    ap.add_argument("saves", type=Path, nargs="+")
    ap.add_argument("--exe", type=Path, default=None)
    ap.add_argument("--variants", type=int, default=0, help="mutated variants per save (0: the save as it is)")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--tactical", choices=("on", "off", "save"), default="off")
    ap.add_argument("--fight", choices=("real", "stub"), default="real")
    ap.add_argument("--provoke", action="store_true", help="also move warships to enemy colonies and set war")
    ap.add_argument("--verbose", action="store_true")
    a = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format="%(message)s")
    exe = a.exe or default_exe()
    a.out.mkdir(parents=True, exist_ok=True)
    rng = random.Random(a.seed)
    fights = 0
    for sp in a.saves:
        save = sp.read_bytes()
        runner = Runner(exe, save)
        for k in range(max(1, a.variants + (0 if a.variants else 1))):
            before = save if a.variants == 0 else mutate_fleets(save, rng)
            if a.provoke:
                before = provoke_battles(before, rng)
            name = f"{sp.stem}-{a.tactical}-{a.fight}-{a.seed}{'p' if a.provoke else ''}-{k}"
            try:
                after, info = runner.run(before, rng, a.tactical, a.fight)
            except OracleError as e:
                log.warning("%s: the original did not finish: %s", name, e)
                continue
            n_fight = sum(1 for c in info["calls"] if c[0] in ("strategic", "tactical", "combat_message"))
            fights += n_fight
            write_case(a.out, name, before, after, info, a.fight)
            log.info("%s: %d draws, %d calls (%d battles)", name, len(info["draws"]), len(info["calls"]), n_fight)
    log.info("battles in all cases: %d", fights)
    return 0


if __name__ == "__main__":
    sys.exit(main())
