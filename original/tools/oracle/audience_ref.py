# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""What a person does in an audience, by the original's own routines in the routine oracle, as cases for
tests/sim/commands_diplomacy_parity_test.cpp (issue #1038, docs/re/diplomacy-actions.md).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\audience_ref.py OUTDIR SAVE.GAM [...]
        [--count N] [--seed K] [--only KIND[,KIND...]] [--people] [--no-war] [--demanded] [--outgrown] [--outdated] [--exe FILE]

Kinds: propose, break, war, demand, gift, exchange, surrender (the entries of the audience), answer (yes or no to an empire
that asks something after a turn) and hear (a statement without a question). Every case takes one of the saves, changes the
diplomacy between the empires at random (turn_steps_ref.py's `talks` and more), runs the original's routine of the entry
and writes the tables before and after it. Menus, pictures, texts, sounds and waiting are stand-ins: a menu gets a line that
the original itself offers as usable. --people: the partner is a second person at the same computer who answers at once.
--no-war: nobody is at war and the two have a pact and treaties (the end of a treaty, #1067).
--demanded: the person knows the technology of the exchange line already, as after a demand in the same audience (#1227).
--outgrown: he knows a better one of its kind, so that the line is worth nothing to him by now (#1227).
--outdated: something came between the empire's request and the answer: a war, a peace, or whoever is to hand something
over does not have it (#1709).

OUTDIR/cNNN.txt are the case files (25 cases each, for OPENMOO2_DIPLOMACY_ORDER_CASES), beside them the saves and tables. The
names in the ship designs are left out of the comparison: the emulator has neutral texts. Local data only, never commit the
output.
"""
from __future__ import annotations

import argparse
import collections
import logging
import random
import struct
import sys
from pathlib import Path

from unicorn import UC_HOOK_CODE
from unicorn import x86_const as X

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
from oracle.battle_search_ref import RNG_STATE, TABLES, s16  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import OracleError  # noqa: E402
from oracle.turn_steps_ref import TAIL_OFF, VARIATIONS, TurnRunner  # noqa: E402

log = logging.getLogger("audience_ref")
MAX_INSN = 60_000_000
KINDS = ("propose", "break", "war", "demand", "gift", "exchange", "surrender", "answer", "hear")
# screen, text, sound and fade routines: nothing to do; the second list takes one word off the stack
NOOP = (0x16F00, 0x1191CA, 0x117174, 0x120BB5, 0x120EB9, 0x120F07, 0x120E24, 0x1FC13, 0x1FD06, 0x1196F7, 0x11C2F0, 0x249F9,
        0x24D30, 0x24D4C, 0x24E08, 0x24DF0, 0x119281, 0x1172FC, 0x128BE7, 0x12B65C, 0x123E6C, 0x107AF, 0x107BA, 0xC5B94,
        0xC5B85, 0xC5BB9, 0xC5C44, 0x124C08, 0x113C28, 0x12D78E, 0xFE8C8, 0x2484F, 0x10F7A1, 0x1B881, 0x126C91, 0x12C2A0, 0x12C2C6,
        0x1D565, 0x18560, 0x18596, 0x185BD, 0x186D3, 0x1883A, 0x188E0, 0x189EC, 0x18A97, 0x18AE2, 0x18B27, 0x18B3E)
NOOP_ONE_WORD = (0x24D6A, 0x24D83)
# pointers to the texts of the menus: (address, number)
TEXT_POINTERS = ((0x192248, 9), (0x19226C, 11), (0x1921E8, 5), (0x1920E8, 6), (0x19219C, 1), (0x1921A0, 7), (0x1921FC, 1),
                 (0x192200, 7), (0x192228, 1), (0x1921BC, 11), (0x192198, 1), (0x19222C, 7), (0x19221C, 3))
F_MENU, F_LIST, F_TECH_LIST, F_STAR_PICK, F_STAR_QUESTION = 0x11C4C1, 0x19DE8, 0x19F26, 0x1C479, 0x1A1FD
F_ENTRANCE, F_SHOW, F_INPUT, F_FIELD = 0x17C07, 0x19919, 0x1171AB, 0x11438B
F_PROPOSE, F_BREAK, F_WAR, F_DEMAND, F_GIFT, F_EXCHANGE, F_SURRENDER = (0x17D5B, 0x180D4, 0x179F4, 0x18B79, 0x194C5,
                                                                        0x1CB4D, 0x1D0F8)
F_EMPIRE_COMES, F_LISTS, F_MENU_FLAGS, F_MAY_HAND_OVER, F_MAY_SURRENDER = 0x1AFA6, 0x26D19, 0x17847, 0xE4A09, 0xE4CD2
F_VALUE = 0xFC845                           # what a technology is worth to an empire
F_DEMAND_ANSWER = (0x539D9, 0x1B5B8)        # of a computer empire, of a person; ECX = what is demanded
G_MESSAGE, G_LAST_MESSAGE, G_PARTNER, G_SEAT, G_STARS = 0x192A40, 0x192A36, 0x192A66, 0x19199C, 0x19199A
G_LINES, G_TAKE, G_GIVE = 0x192A4C, 0x1922DC, 0x1923B0
GREETING, REFUSED = 0x80, 0x8A
REQUESTS = (0x1C, 0x20, 0x24, 0x53, 0x54, 0x55, 0x56, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x7D)
STATEMENTS = (0x30, 0x31, 0x32, 0x33, 0x39, 0x3A, 0x60, 0x6B, 0x13, 0x46, 0x50, 0x59, 0x5E, 0x6C, 0x7C)
REPLIES_TO_ANSWERS = (0x25, 0x26, 0x57, 0x58, 0xB3)
HUMAN, KNOWN, NAMES_OF_DESIGNS = 100, 3, [0x326 + 99 * k + i for k in range(6) for i in range(16)]
FILES = {"players": "player", "stars": "star", "planets": "planet", "colonies": "colony", "ships": "ship"}


class Skip(Exception):
    """This state offers nothing for the wanted entry."""


def put(b: bytearray, at: int, fmt: str, v: int) -> None:
    struct.pack_into("<" + fmt, b, at, v)


def get(b, at: int, fmt: str) -> int:
    return struct.unpack_from("<" + fmt, b, at)[0]


def records(b, table: str) -> list[int]:
    """File offsets of the used records of a table."""
    off, size, n, _ptr, _cnt, cnt_off = TABLES[table]
    return [off + size * k for k in range(min(n, get(b, cnt_off, "h")) if cnt_off else n)]


def change(save: bytes, rng: random.Random, people: bool, no_war: bool) -> tuple[bytes, int, int]:
    """A changed state, the person who talks and his partner."""
    b = bytearray(VARIATIONS["talks"](save, rng))
    emp = records(b, "player")
    living = [p for p, a in enumerate(emp) if not b[a + 0x24]]
    persons = [p for p in living if b[emp[p] + 0x28] == HUMAN]
    others = [p for p in living if p not in persons]
    if not persons or not others:
        raise Skip
    h, a = persons[0], rng.choice(others)
    if people:
        b[emp[a] + 0x28], b[0x2D] = HUMAN, 1
    put(b, 0x31BE2, "H", h)
    for p in living:
        at = emp[p]
        b[at + 0x8B2], b[at + 0xE72] = 0, 0xFF
        put(b, at + 0x32, "i", rng.choice((0, 30, 99, 101, 150, 777, 2000, 31000, 45000)))
        for q in range(8):
            for o in (0x68F, 0x69F, 0x6AF, 0x6BF):
                put(b, at + o + 2 * q, "h", rng.choice((0, 0, 20, -20, 60, -60, -95, 99, rng.randrange(-99, 100))))
            put(b, at + 0x817 + 2 * q, "h", rng.randrange(400))
            b[at + 0x827 + q] = rng.randrange(-6, 7) & 0xFF
            b[at + 0x6E7 + q], b[at + 0x6DF + q] = rng.randrange(5), rng.choice((0, 0, 1))
            b[at + 0x806 + q], b[at + 0x80E + q] = rng.choice((0, 0, 9)), rng.choice((0, 0, 9))
            b[at + 0x897 + q] = 0xFF
            for o in (0x657, 0x7AF, 0x767, 0x75F):                   # no message and no goods queued
                b[at + o + q] = 0
            for o, v in ((0x63F, 0), (0x777, 0), (0x7B7, -1)):
                put(b, at + o + 2 * q, "h", v)
        if rng.random() < 0.5:
            put(b, at + 0x324, "h", rng.choice((6, 20, 255)))
        for t in range(1, 204):
            if rng.random() < 0.08:
                b[at + 0x117 + t] = KNOWN
    for p in living:
        for q in (x for x in living if x < p):
            if rng.random() < 0.3:
                x, y = rng.choice(((p, q), (q, p)))
                put(b, emp[x] + 0x63F + 2 * y, "h", rng.choice((1, 2)))
    if no_war:
        for p in living:
            for q in living:
                b[emp[p] + 0x627 + q] = b[emp[p] + 0x627 + q] if b[emp[p] + 0x627 + q] < 3 else 0
        v = rng.choice((1, 2))
        for x, y in ((h, a), (a, h)):
            b[emp[x] + 0x627 + y], b[emp[x] + 0x62F + y], b[emp[x] + 0x637 + y] = v, 1, 1
        b[emp[a] + 0x27] = rng.randrange(6)
        put(b, emp[a] + 0x5EC + 4 * h, "i", max(0, get(b, emp[h] + 0x5EC + 4 * a, "i") * rng.randrange(12) // 10))
    b[emp[h] + 0xE60] = 0
    put(b, TAIL_OFF[0x1920E2], "H", 0)
    return bytes(b), h, a


class Audience(TurnRunner):
    """The runner of whole turns with the stand-ins of the audience."""

    def __init__(self, exe: Path, save: bytes):
        super().__init__(exe, save)
        self.text = self.o.alloc(0x40)
        self.o.write(self.text, b"x\0")
        self.demanded = 0
        self.line = None                         # the line of the exchange lists to take; None = any
        for at in F_DEMAND_ANSWER:
            self.o.uc.hook_add(UC_HOOK_CODE, self._on_demand, begin=at, end=at)

    def _on_demand(self, uc, _address, _size, _) -> None:
        self.demanded = s16(uc.reg_read(X.UC_X86_REG_ECX) & 0xFFFF)

    def load(self, save: bytes) -> None:
        """Puts a save into the emulator; `plan` are the choices to come, `person` the partner's answer to every list."""
        self.prepare(save)
        self.plan, self.chosen, self.person, self.asks, self.silent = [], None, None, False, False
        o = self.o
        for a in NOOP:
            o.replace(a, lambda oo, r: None)
        for a in NOOP_ONE_WORD:
            o.replace(a, lambda oo, r: None, ret_pop=4)
        for a, n in TEXT_POINTERS:
            for k in range(n):
                o.w32(a + 4 * k, self.text)
        o.replace(F_MENU, self._menu, ret_pop=40)
        o.replace(F_LIST, lambda oo, r: self._choice(s16(r["eax"] & 0xFFFF)))
        o.replace(F_TECH_LIST, self._techs, ret_pop=8)
        o.replace(F_STAR_PICK, lambda oo, r: self._choice(0))
        o.replace(F_STAR_QUESTION, lambda oo, r: self.person(1) & 0xFFFFFFFF)
        o.replace(F_INPUT, lambda oo, r: self._question() or 1)
        o.replace(F_FIELD, lambda oo, r: 0, ret_pop=8)
        o.replace(F_ENTRANCE, lambda oo, r: self.step(2))            # the music, the message prepared
        o.replace(F_SHOW, lambda oo, r: self.step(1))                # the wording on the screen
        o.w16(G_LAST_MESSAGE, 0xFFFF)
        o.w16(G_MESSAGE, GREETING)

    def step(self, n: int) -> None:
        """Draws whose results only pick a wording or a tune."""
        for _ in range(0 if self.silent else n):
            self.o.w32(RNG_STATE, (self.o.r32(RNG_STATE) * 0x41C64E6D + 0x3039) & 0xFFFFFFFF)

    def _question(self) -> None:
        if self.asks:
            self.step(1)

    def _choice(self, n) -> int:
        self._question()
        v = self.plan.pop(0)(n) if self.plan else self.person(n)
        self.chosen = v
        return v & 0xFFFFFFFF

    def _menu(self, oo, r) -> int:
        return self._choice(oo.read(oo.r32(r["esp"] + 0x10), 11))    # a byte per line: usable

    def _techs(self, oo, r) -> int:
        return self._choice(s16(oo.r32(r["esp"] + 4) & 0xFFFF))

    def player8(self, p: int, off: int) -> int:
        return self.o.r8(self.st.addr("player", p) + off)

    def known(self, p: int) -> bytes:
        return self.o.read(self.st.addr("player", p) + 0x117, 204)

    def treasury(self, p: int) -> int:
        return self.o.r32(self.st.addr("player", p) + 0x32)

    def run_entry(self, addr: int, h: int, a: int):
        return self.o.call(addr, eax=h, edx=a, max_insn=MAX_INSN)

    def stars(self, giver: int, taker: int) -> list[int]:
        """The stars one may hand over to the other, by the original's own test."""
        return [k for k in range(self.o.r16(G_STARS)) if self.o.r8(self.st.addr("star", k) + 0x38) >> giver & 1
                and self.o.call(F_MAY_HAND_OVER, eax=k, edx=giver, ebx=taker).eax & 0xFF == 1]

    def tables(self) -> dict[str, bytes]:
        return {k: self.st.read_table(v) for k, v in FILES.items()}


def usable(rng: random.Random, flags: bytes, n: int) -> int:
    """A usable line among the first n."""
    lines = [k for k in range(n) if flags[k]]
    if not lines:
        raise Skip
    return rng.choice(lines)


def among(rng: random.Random, n: int) -> int:
    if n <= 0:
        raise Skip
    return rng.randrange(n)


def entry(r: Audience, rng: random.Random, kind: str, h: int, a: int, people: bool) -> str:
    """Runs one entry of the audience and returns the order for our program."""
    yes, line, o = rng.randrange(2), {}, r.o
    if people:
        r.silent = True
        r.person = lambda n: 0 if yes else (1 if kind == "propose" else -1)
    war = r.player8(h, 0x627 + a) >= 4

    def main(n: int):
        def pick(flags):
            line["k"] = usable(rng, flags, n)
            return line["k"]
        return pick
    if kind in ("war", "demand", "gift", "exchange") and war:
        raise Skip
    text = ""
    if kind == "propose":
        def counter(_flags):                    # the question about the counter-offer: its message is shown first
            r.step(1)
            return 0 if yes else 1
        r.plan = [main(5)] if people else [main(5), counter]
        r.run_entry(F_PROPOSE, h, a)
        text = f"propose {h} {a} {(7, 8, 3, 1, 2)[line['k']]} {0 if people else yes}"
    elif kind == "break":
        r.plan = [main(5)]
        r.run_entry(F_BREAK, h, a)
        text = f"break {h} {a} {(7, 8, 9, 1, 2)[line['k']]}"
    elif kind == "war":
        r.plan = [lambda n: 0]
        r.run_entry(F_WAR, h, a)
        text = f"war {h} {a} 1"
    elif kind == "surrender":
        if o.call(F_MAY_SURRENDER, eax=h, edx=a).eax & 0xFF != 1:
            raise Skip
        r.plan = [lambda n: 0]
        r.run_entry(F_SURRENDER, h, a)
        text = f"surrender {h} {a}"
    elif kind == "demand":
        stars = r.stars(a, h)

        def target(n):
            k = line["k"]
            if k in (3, 4, 5, 8):               # nothing to choose: only a person is asked for his answer here
                return r.person(n)
            return among(rng, n - 1) if k < 3 else among(rng, n) if k == 6 else rng.choice(stars)
        r.plan = [main(9), target]
        r.run_entry(F_DEMAND, h, a)
        text = f"demand {h} {a} {line['k']} {r.demanded}"
    elif kind == "gift":
        stars, money, known = r.stars(h, a), r.treasury(h), r.known(a)

        def what(n):
            k = line["k"]
            return among(rng, n) if k == 2 else rng.choice(stars) if k == 3 else usable(rng, n, 5)
        r.plan = [main(5), what]
        r.run_entry(F_GIFT, h, a)
        k, after = line["k"], r.known(a)
        value = {2: lambda: next(t for t in range(204) if after[t] == KNOWN != known[t]), 3: lambda: r.chosen,
                 4: lambda: money - r.treasury(h)}.get(k, lambda: 0)()
        text = f"gift {h} {a} {k} {value}"
    else:
        n = s16(o.r16(G_LINES))
        i = among(rng, n) if r.line is None else r.line
        take, give = o.r8(G_TAKE + i), o.r8(G_GIVE + i)

        def his(count):
            nonlocal give
            j = among(rng, count)
            give = o.r8(G_TAKE + j)
            return j
        r.plan = [lambda _n: i] + ([his] if people else []) + [lambda _n: 0]
        r.run_entry(F_EXCHANGE, h, a)
        return ("agreed " if people else "") + f"exchange {h} {a} {give} {take}"
    if people:
        text = ("agreed " if yes or kind in ("break", "war", "surrender", "gift") else "declined ") + text
    return text


def outgrow(r: Audience, rng: random.Random, h: int, a: int) -> int:
    """Gives the person a technology of the empire that makes one of the lines worthless to him; returns that line."""
    mine, his = r.known(h), r.known(a)
    at, lines = r.st.addr("player", h) + 0x117, list(range(s16(r.o.r16(G_LINES))))
    better = [t for t in range(1, 204) if his[t] == KNOWN != mine[t]]
    rng.shuffle(lines)
    rng.shuffle(better)
    for t in better:
        r.o.w8(at + t, KNOWN)
        for i in lines:
            line = r.o.r8(G_TAKE + i)
            if line != t and r.o.call(F_VALUE, eax=h, edx=line).eax == 0:
                return i
        r.o.w8(at + t, mine[t])
    raise Skip


def ask(b: bytes, rng: random.Random, h: int, a: int, m: int, r: Audience, outdated: bool = False) -> bytes:
    """The state in which the empire has queued message m: the third empire, the goods and the treaties that go with it.
    `outdated`: the two are at war by now (for a wish for peace: no longer), and half of the goods are not the giver's."""
    b = bytearray(b)
    emp = records(b, "player")
    ea, eh = emp[a], emp[h]
    b[ea + 0x657 + h] = m
    thirds = [p for p, at in enumerate(emp) if p not in (a, h) and not b[at + 0x24]]
    b[ea + 0x787 + h] = 0xFF
    if m in (0x56, 0x66, 0x67, 0x68):
        if not thirds:
            raise Skip
        t = rng.choice(thirds)
        b[ea + 0x787 + h] = b[eh + 0x787 + a] = t
        b[eh + 0x627 + t] = rng.choice((1, 2)) if m == 0x68 else min(b[eh + 0x627 + t], 2)
        b[emp[t] + 0x627 + h] = b[eh + 0x627 + t]
    treaty = b[eh + 0x627 + a]
    treaty = 5 if m in (0x53, 0x54, 0x55) else 2 if m == 0x56 else 0 if m == 0x61 else rng.choice((0, 1)) if m == 0x62 else (
        treaty if treaty < 4 else rng.choice((0, 0, 1, 2)))
    if outdated:
        treaty = rng.choice((0, 1, 2, 3)) if m in (0x53, 0x54, 0x55) else rng.choice((5, 6))
    b[eh + 0x627 + a] = b[ea + 0x627 + h] = treaty
    if m in (0x63, 0x64):
        o = 0x62F if m == 0x63 else 0x637
        b[eh + o + a] = b[ea + o + h] = 0
    if m in (0x1C, 0x20, 0x24, 0x54, 0x55, 0x60, 0x67, 0x69, 0x6A, 0x6B):          # the goods: exactly one kind
        g, t = (a, h) if m in (0x55, 0x60, 0x67, 0x6B) else (h, a)
        eg, et, what = emp[g], emp[t], rng.randrange(4)
        lost = outdated and rng.random() < 0.5
        techs = [k for k in range(1, 204) if b[et + 0x117 + k] != KNOWN and (b[eg + 0x117 + k] != KNOWN) == lost]
        stars = r.stars(g, t) if what == 3 else []
        if what == 0 and get(b, eg + 0x63F + 2 * t, "h") == 0 == get(b, et + 0x63F + 2 * g, "h"):
            b[eg + 0x75F + t] = rng.choice((1, 2))
        elif what == 1 and techs:
            b[eg + 0x767 + t] = rng.choice(techs)
        elif what == 3 and stars:
            put(b, eg + 0x7B7 + 2 * t, "h", rng.choice(stars))
        else:
            put(b, eg + 0x777 + 2 * t, "h", max(10, min(32000, get(b, eg + 0x32, "i")) * rng.randrange(1, 11) // 10))
            if lost:
                put(b, eg + 0x777 + 2 * t, "h", min(32000, get(b, eg + 0x32, "i") + 500))
    if m == 0x65:
        wanted = [k for k in range(1, 204) if b[eh + 0x117 + k] == KNOWN != b[ea + 0x117 + k]]
        if not wanted:
            raise Skip
        b[ea + 0x7AF + h] = rng.choice(wanted)
        put(b, ea + 0x78F + 4 * h, "i", rng.choice((200, 1000, 5000, 40000)))
    if m == 0x6A:
        put(b, ea + 0x837 + 2 * h, "h", rng.choice((-1, -1, rng.randrange(60))))
        b[ea + 0x887 + h] = rng.randrange(1, 5)
    return bytes(b)


def comes(r: Audience, rng: random.Random, kind: str, h: int, a: int, m: int) -> str:
    """The empire comes by itself; returns the order for our program."""
    if kind == "hear":
        r.silent = True
        r.o.call(F_EMPIRE_COMES, eax=a, max_insn=MAX_INSN)
        return f"read {h} 3 {a} 0"
    yes, known, r.asks = rng.randrange(2), r.known(h), True
    r.plan = [lambda n: (among(rng, n) if yes else -1) if m == 0x65 else (0 if yes else 1)]
    r.o.call(F_EMPIRE_COMES, eax=a, max_insn=MAX_INSN)
    after = r.known(h)
    take = next((t for t in range(204) if after[t] == KNOWN != known[t]), 0) if m == 0x65 and yes else 0
    return f"answer {h} {a} {yes} {take}"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out", type=Path)
    ap.add_argument("saves", type=Path, nargs="+")
    ap.add_argument("--exe", type=Path, default=None)
    ap.add_argument("--count", type=int, default=100, help="cases to make")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default=",".join(KINDS), help="kinds of cases, with commas")
    ap.add_argument("--people", action="store_true", help="the partner is a second person at the same computer")
    ap.add_argument("--no-war", action="store_true", help="no wars, the two have a pact and treaties")
    ap.add_argument("--outgrown", action="store_true", help="the person knows a better technology of the kind of the line")
    ap.add_argument("--outdated", action="store_true", help="a war, a peace or empty pockets came before the answer")
    ap.add_argument("--demanded", action="store_true", help="the person has the technology of the exchange line already")
    a = ap.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(message)s")
    kinds = a.only.split(",")
    if unknown := [k for k in kinds if k not in KINDS]:
        ap.error(f"unknown kinds {unknown} (known: {', '.join(KINDS)})")
    if a.people:
        kinds = [k for k in kinds if k not in ("answer", "hear")]
    exe, rng = a.exe or default_exe(), random.Random(a.seed)
    a.out.mkdir(parents=True, exist_ok=True)
    runner, cases, made, left_out = None, [], collections.Counter(), collections.Counter()
    for tries in range(50 * a.count):
        if len(cases) >= a.count:
            break
        kind = kinds[tries % len(kinds)]
        try:
            before, h, who = change(rng.choice(a.saves).read_bytes(), rng, a.people, a.no_war)
            runner = runner or Audience(exe, before)
            m = rng.choice(REQUESTS if kind == "answer" else STATEMENTS) if kind in ("answer", "hear") else 0
            if m:
                runner.load(before)
                before = ask(before, rng, h, who, m, runner, a.outdated)
            runner.load(before)
            o = runner.o
            o.w32(RNG_STATE, rng.randrange(1, 1 << 32))
            o.w8(G_PARTNER, who)
            o.w16(G_SEAT, h)
            if kind == "exchange" and a.people:
                o.call(F_MENU_FLAGS, eax=h, edx=who, ebx=runner.text + 0x10, max_insn=MAX_INSN)
            elif kind == "exchange":
                o.call(F_LISTS, eax=h, edx=who, ebx=G_LINES, ecx=G_TAKE, stack=(G_GIVE,), max_insn=MAX_INSN)
                runner.line = among(rng, s16(o.r16(G_LINES))) if a.demanded else None
                if a.outgrown:
                    runner.line = outgrow(runner, rng, h, who)
                if a.demanded:
                    o.w8(runner.st.addr("player", h) + 0x117 + o.r8(G_TAKE + runner.line), KNOWN)
            old, state = runner.tables(), o.r32(RNG_STATE)
            order = comes(runner, rng, kind, h, who, m) if m else entry(runner, rng, kind, h, who, a.people)
        except Skip:
            left_out[kind] += 1
            continue
        except OracleError as e:
            left_out[f"{kind}: nothing to choose" if "Skip()" in str(e) else f"{kind}: {str(e)[:80]}"] += 1
            runner = None                       # a stopped run leaves the emulator's stack behind
            continue
        new, message = runner.tables(), o.r16(G_MESSAGE)
        if m or kind == "surrender" or (a.people and kind == "exchange"):  # no message: the test expects the plain refusal
            message = message if message in REPLIES_TO_ANSWERS and kind == "answer" else REFUSED
        name = f"{kind}{m:02x}-{a.seed}-{len(cases):05d}" if m else f"{kind}-{a.seed}-{len(cases):05d}"
        (a.out / f"{name}.GAM").write_bytes(before)
        ignore = NAMES_OF_DESIGNS + ([0x657 + p for p in range(8)] if m else [])     # the caller clears the message byte
        lines = [f"order {order}", "ignore " + " ".join(f"{x:x}" for x in ignore)]
        for table in FILES:
            first, second = f"{name}.{table}.before", f"{name}.{table}.after"
            (a.out / first).write_bytes(old[table])
            if new[table] == old[table] and table != "players":
                second = first
            else:
                (a.out / second).write_bytes(new[table])
            if table == "players":
                lines.insert(0, f"case {name} {name}.GAM {first} {second} {state} {GREETING} {message}")
            else:
                lines.append(f"table {table} {first} {second}")
        cases.append("\n".join(lines))
        made[kind] += 1
    for k in range(0, len(cases), 25):
        (a.out / f"c{k // 25:03d}.txt").write_text("\n".join(cases[k:k + 25]) + "\n", encoding="ascii", newline="\n")
    log.info("cases: %d %s", len(cases), dict(made))
    log.info("left out: %s", dict(left_out))
    return 0 if len(cases) >= a.count else 1


if __name__ == "__main__":
    sys.exit(main())
