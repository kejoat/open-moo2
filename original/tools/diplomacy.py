# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Diplomacy rules of Master of Orion II 1.31 as a Python model (issue #90).

Own names throughout. The state is the table of up to eight 0xEA9-byte player records; each record holds the empire's
view of every other empire in per-pair arrays (`x[o]` = this empire's value about empire o; layout and verification:
docs/re/formats/save.md part 3, rules: docs/re/diplomacy.md). Every function mirrors one routine of the original and is
verified against it with the routine oracle (original/tools/oracle/check_diplomacy.py: whole player table and random
state compared, plus a negative control). Routines that only start screens, messages or other subsystems are reported
through `Dip.effects`; two helpers that need the galaxy tables are injected (`near_colony`, `notify`).

No game data is embedded: the few rule tables (race-pair start attitude, personality tables) are passed in `Tables`
(default: our own published rule values).
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Callable

REC = 0xEA9
SLOTS = 8

# --- player record offsets (own names) --------------------------------------------------------------------------------
O_ELIM = 0x24          # u8: empire eliminated
O_RACE = 0x25          # u8: race index (start attitude row)
O_PERS = 0x27          # u8: AI personality 0..5 (6 = "provoked" value used instead of 4, see temper())
O_CTL = 0x28           # u8: 100 = human player
O_POP = 0xA6           # s16: total population
O_GROSS = 0xAE         # s16: gross BC per turn
O_UPKEEP = 0xB4        # s32 read: upkeep stat the AI compares
O_FOODNET = 0xB0       # s16: food balance
O_GOV = 0x1DF          # u8
O_CONTACT = 0x584      # u8[8]
O_OWN = 0x595          # u8[8]: 1 = (met and ...) marker used by the AI planners
O_SCORE = 0x5E8        # s16: empire score-like stat
O_POWER = 0x5EC        # s32[8]: power stat per other empire
O_WARFLAG = 0x60F      # u8[8]
O_ATT = 0x617          # i8[8]: attitude
O_ATT_TARGET = 0x61F   # i8[8]: value the attitude drifts to
O_TREATY = 0x627       # u8[8]: 0 none 1 non-aggression 2 alliance 3 peace 4 limited war 5 war 6 total war
O_TRADE = 0x62F        # u8[8]
O_RESEARCH = 0x637     # u8[8]
O_TRIBUTE = 0x63F      # s16[8]
O_EV_KIND = 0x64F      # u8[8]: kind of the strongest recent event
O_EV_POOL = 0x657      # u8[8]: message the AI wants to send to the human
O_EV_AMT = 0x65F       # s16[8]
O_EV_X2 = 0x66F        # s16[8]
O_EV_X1 = 0x67F        # s16[8]
O_REL = (0x68F, 0x69F, 0x6AF, 0x6BF)   # s16[8] each: the four relation components
O_V6CF = 0x6CF         # u8[8]
O_REP = 0x6D7          # i8[8]: reputation hit
O_V6DF = 0x6DF         # u8[8]: last reason code
O_V6E7 = 0x6E7         # u8[8]
O_V6EF = 0x6EF         # s16[8]
O_V6FF = 0x6FF         # s16[8]
O_V70F = 0x70F         # u8[8]
O_V717 = 0x717         # u8[8]
O_REFUSALS = 0x71F     # u8[8]: refusals counter
O_V727 = 0x727         # u8[8]
O_BOND = 0x72F         # i8[8]: turns a treaty is protected
O_V737 = 0x737         # s16[8]
O_V747 = 0x747         # u8[8]
O_PREV_TREATY = 0x74F  # u8[8]: treaty state of the previous turn
O_V7E4 = 0x7E4         # u8[8]
O_V7EC = 0x7EC         # s16: turns of food deficit
O_V7EE = 0x7EE        # i8[8]
O_V7F6 = 0x7F6         # u8[8]
O_V7FE = 0x7FE         # u8[8]
O_V806 = 0x806         # u8[8]
O_V80E = 0x80E         # u8[8]
O_V816 = 0x816         # u8
O_V817 = 0x817         # s16[8]
O_V88F = 0x88F         # u8[8]
O_PENDING = 0x897      # u8[8]: pending action 0xFF none, 0 war, 1 peace, 2 cancel treaty
O_PICK_CHARM = 0x8B3   # u8
O_PICK_B2 = 0x8B2      # u8
O_PICK_B8 = 0x8B8      # u8

TR_NONE, TR_NAP, TR_ALLY, TR_PEACE, TR_LIMITED, TR_WAR, TR_TOTAL = range(7)


def s8(v: int) -> int:
    """Signed views of the original's 8, 16 and 32 bit values."""
    v &= 0xFF
    return v - 0x100 if v & 0x80 else v


def s16(v: int) -> int:
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


def cdiv(a: int, b: int) -> int:
    """C integer division (truncates toward zero)."""
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


@dataclass(frozen=True)
class Tables:
    """Rule values read from the original's data (our own published rule tables, 1.31)."""
    race_attitude: tuple = ()      # 14 x 14 start attitude by (race of A, race of B)
    temper_relation: tuple = (-50, -20, -20, 0, 20, 30, -70, 0)
    bond_turns: tuple = (5, 10, 20, 5, 50, 40, 5, 0, 0, 0)     # treaty protection length by personality value
    reward_pct: tuple = (0, 5, 5, 10, 15, 20, 0, 0, 0, 0)
    threat_bias: tuple = (40, 30, 20, 5, 0, -10, 50, 0)        # data 0x178cdc, by personality value (#101)
    offer_chance: tuple = (0, 0, 0, 0, 0, 0, 0, 0)             # data 0x178d54, by personality value; values read from the data (#101)
    threat_cap: tuple = (1, 2, 3, 3, 4, 5, 2, 0)                # data 0x178cf0, by personality value: divisor of the refusal pressure the AI asks with (#110)
    break_peace_pct: tuple = (7, 10, 1, 1, 0, 0, 5, 0)          # data 0x179070, by personality value (#110)
    ask_bias: tuple = (-10, -5, -3, 0, 20, 20, -10, 0)          # data 0x179080, by personality value: added to the AI's wish to ask (#110)
    threat_cap: tuple = (1, 2, 3, 3, 4, 5, 2, 0)               # data 0x178cf0, by personality value: divisor of the refusal pressure the AI asks with (#110)
    break_peace_pct: tuple = (7, 10, 1, 1, 0, 0, 5, 0)         # data 0x179070, by personality value (#110)
    ask_bias: tuple = (-10, -5, -3, 0, 20, 20, -10, 0)         # data 0x179080, by personality value: added to the AI's wish to ask (#110)
    treaty_end_pct: tuple = (100, 50, 50, 100, 50, 20, 0, 0)   # data 0x178db8, by personality byte: war (or the end of the pact) when a person ends a treaty (#1067)
    tier_rank: tuple = ()                                   # u8 per research field, index field + 1 (entry 0 = the byte before the table), row +4 of the research cost table (#110)


@dataclass
class Dip:
    """The player table plus the globals the routines read."""
    t: bytearray
    n: int                                   # number of empires (global 0x191998)
    rng: object                              # moo2rng.Moo2Rng
    tables: Tables = field(default_factory=Tables)
    stardate: int = 35000                    # global 0x18AFD8 (x10)
    difficulty: int = 0                      # global 0x191CB0 (byte): 0 Tutor .. 4 Impossible
    mode: int = 0                            # global 0x1920E2 (word): 3 = everybody at war with everybody
    galaxy_size: int = 0                     # global 0x191CB2 (byte): 0 small .. 4 huge (AI initiative, #101)
    flux_state: int = 0                      # global 0x192BF6 (byte): state of event slot 9 (hyperspace flux), 2/4/6 = running
    peace_partner: Callable | None = None    # (ai) -> empire the AI asks to broker peace, -1 none; injected (not ported)
    build_offer: Callable | None = None      # (ai, other, kind, flag, stack args) -> 1 when an offer was built; injected (not ported)
    offer_globals: tuple = (0, 0)            # globals 0x193580 (word) and 0x193587 (byte) set by a successful offer
    war_talk: Callable | None = None         # (ai, human): message routine for an AI at war, 0x4F694; injected (not ported)
    wishes: Callable | None = None           # (ai, human): the AI's own wishes, 0x501CA; injected (not ported)
    leader_bonus: Callable | None = None     # (player) -> diplomacy bonus of the best officer; injected (leader table)
    near_colony: Callable | None = None      # (a, b) -> (planet, far, value, pop) or None; injected (galaxy tables)
    research: tuple | None = None            # (research.Tables, research.AiTables): tech tables for the tech swap and the offers (#110)
    tech_options: tuple = (0, 0)             # (tactical_combat_off global 0x191CB4, invader_attacks global 0x191CAF) (#110)
    seen_systems: Callable | None = None     # (a, b) -> number of systems with a fleet of a that b can see (0xDBDB8); injected (#110)
    star_offer: Callable | None = None       # (giver, taker, flag) -> star id or -1 (0xE5BE3); injected (#110)
    star_offer_ok: Callable | None = None    # (star, taker, giver) -> bool (0xE4A09); injected (#110)
    colony_total: Callable | None = None     # (empire) -> sum of a colony value over its colonies (0xE5B17); injected (#110)
    star_overlap: Callable | None = None     # (a, b) -> how many systems both see / only b sees (0xDCB47); injected (#110)
    effects: list = field(default_factory=list)

    # raw access ------------------------------------------------------------------------------------------------------
    def u8(self, p: int, off: int, o: int = 0) -> int:
        return self.t[p * REC + off + o]

    def i8(self, p: int, off: int, o: int = 0) -> int:
        """Fields of the player table: empire p, offset off, o the other empire (index)."""
        return s8(self.t[p * REC + off + o])

    def set8(self, p: int, off: int, o: int, v: int) -> None:
        self.t[p * REC + off + o] = v & 0xFF

    def i16(self, p: int, off: int, o: int = 0) -> int:
        """Read and write the fields of a player record (o: index in an array field)."""
        a = p * REC + off + 2 * o
        return s16(self.t[a] | self.t[a + 1] << 8)

    def set16(self, p: int, off: int, o: int, v: int) -> None:
        a = p * REC + off + 2 * o
        self.t[a:a + 2] = (v & 0xFFFF).to_bytes(2, "little")

    def i32(self, p: int, off: int, o: int = 0) -> int:
        a = p * REC + off + 4 * o
        return s32(int.from_bytes(self.t[a:a + 4], "little"))

    def u32(self, p: int, off: int, o: int = 0) -> int:
        return self.i32(p, off, o) & 0xFFFFFFFF

    # derived -------------------------------------------------------------------------------------------------------------
    def human(self, p: int) -> bool:
        return self.u8(p, O_CTL) == 100

    def rnd(self, n: int) -> int:
        return self.rng.rnd(n)


def clamp_att(d: Dip, a: int, b: int) -> None:
    """Attitude of a about b: below -100 becomes -100 (signed byte compare), above 100 becomes 100."""
    if d.i8(a, O_ATT, b) < -100:
        d.set8(a, O_ATT, b, 0x9C)
    if d.i8(a, O_ATT, b) > 100:
        d.set8(a, O_ATT, b, 100)


# --- small helpers (one routine each) ----------------------------------------------------------------------------------
def temper(d: Dip, a: int, b: int) -> int:
    """Personality value used for the tables: 6 instead of 4 while the flag a-about-b is 1."""
    if d.u8(a, O_PERS) == 4 and d.u8(a, O_V727, b) == 1:
        return 6
    return d.u8(a, O_PERS)


def war_partners(d: Dip, a: int, b: int) -> int:
    """Number of other empires (a human counts 2) a is at war with, not counting b."""
    r = 0
    for k in range(d.n):
        if k != a and k != b and s8(d.u8(a, O_TREATY, k)) > 3:
            r += 2 if d.human(k) else 1
    return r


def contacts_plus_one(d: Dip, a: int) -> int:
    """One more than the number of empires a has contact with."""
    return 1 + sum(1 for k in range(d.n) if k != a and d.u8(a, O_CONTACT, k) == 1)


def strength_ratio(d: Dip, a: int, b: int) -> int:
    """Strength of a over b in percent (u32 arithmetic), at most 800, halved for every other war a fights."""
    x = ((d.i32(a, O_POWER, b) + 1) * 100) & 0xFFFFFFFF
    y = (d.i32(b, O_POWER, a) + 1) & 0xFFFFFFFF
    u = x // y if y else 0xFFFFFFFF
    if u > 800:
        u = 800
    for k in range(d.n):
        if k != a and k != b and s8(d.u8(a, O_TREATY, k)) > 3:
            u >>= 1
    return u


def score_ratio(d: Dip, a: int, b: int) -> int:
    """Score of a in percent of the score of b, plus one."""
    x = (d.i16(a, O_SCORE) * 100) & 0xFFFFFFFF
    y = (d.i16(b, O_SCORE) + 1) & 0xFFFFFFFF
    return (x // y + 1) & 0xFFFFFFFF if y else 0


def upkeep_ratio(d: Dip, a: int, b: int) -> int:
    """The same for the upkeep."""
    x = (d.i32(a, O_UPKEEP) * 100) & 0xFFFFFFFF
    y = (d.i32(b, O_UPKEEP) + 1) & 0xFFFFFFFF
    return (x // y + 1) & 0xFFFFFFFF if y else 0


def power_trend(d: Dip, a: int, b: int) -> int:
    """((P[a][b]+1)*100)/(P[b][a]+1); below 100 it becomes -100/(that+1); clamped to +-300."""
    r = s32(((d.i32(a, O_POWER, b) + 1) * 100))
    r = cdiv(r, d.i32(b, O_POWER, a) + 1)
    r2 = r + 1
    if r < 100:
        r2 = cdiv(-100, r2)
    return max(-300, min(300, r2))


def pop_gap(d: Dip, a: int, b: int) -> int:
    """Population difference in percent of a's, as a random value of that size (negative: b is bigger)."""
    pa, pb = d.i16(a, O_POP), d.i16(b, O_POP)
    if pa == 0:
        return 300
    r = cdiv((pa - pb) * 100, pa)
    r = max(-300, min(300, r))
    if r == 0:
        return 0
    if r < 0:
        return -d.rnd(-r)
    return d.rnd(r)


def trade_gap(d: Dip, a: int, b: int) -> int:
    """Value of the exchange so far, b's against a's, in percent, at most 300; -300 when a gave nothing."""
    ab = d.i16(a, O_V6EF, b)
    if ab != 0:
        r = cdiv((d.i16(b, O_V6EF, a) - ab) * 100, ab)
        if r > 300:
            r = 300
        if r > -301:
            return r
    return -300


def trade_volume_ratio(d: Dip, a: int, b: int) -> int:
    """a's trade volume with b against what b trades with its other partners at war with... in percent (+-300)."""
    other = 0
    for k in range(d.n):
        if not d.human(k) and s8(d.u8(b, O_TREATY, k)) > 3:
            other += d.i16(b, O_V6EF, k)
    x = max(other, 10)
    y = max(d.i16(a, O_V6EF, b), 10)
    r = 100 - cdiv(y * 100, x) if x < y else cdiv(x * 100, y) - 100
    return max(-300, min(300, r))


def worst_relation(d: Dip, a: int, b: int) -> int:
    """Smallest of the four relation components of a about b (0 in the all-at-war mode)."""
    if s16(d.mode) == 3:
        return 0
    return min(d.i16(a, O_REL[j], b) for j in range(4))


def can_change_treaty(d: Dip, a: int, b: int, kind: int) -> int:
    """1 when proposing `kind` (0 end..8) to b changes anything and is allowed in the current state."""
    cur = d.u8(a, O_TREATY, b)
    if s8(cur) == s16(kind):
        return 0
    kind &= 0xFFFF
    if kind < 3:
        if kind == 0:
            return 1
        if kind >= 2:
            return 1 if cur == 1 else 0
        if s8(cur) > 3:
            return 0
        return 0 if cur == 2 else 1
    if kind < 4:
        return 1 if s8(cur) > 3 else 0
    if kind < 7:
        return 1
    if kind < 8:
        if s8(cur) > 3:
            return 0
        return 0 if d.u8(a, O_TRADE, b) == 1 else 1
    if kind != 8:
        return 1
    if s8(cur) > 3:
        return 0
    return 0 if d.u8(a, O_RESEARCH, b) == 1 else 1


def clamp_rel_all(d: Dip) -> None:
    """First component: at most 120 and at least -200 (for a != b)."""
    for a in range(d.n):
        for b in range(d.n):
            if a != b:
                if d.i16(a, O_REL[0], b) > 0x78:
                    d.set16(a, O_REL[0], b, 0x78)
                if d.i16(a, O_REL[0], b) < -200:
                    d.set16(a, O_REL[0], b, -200)


def refusal_penalty(d: Dip, a: int, b: int) -> None:
    """Every refused proposal: all four relation components of a about b fall by 10."""
    for j in range(4):
        d.set16(a, O_REL[j], b, d.i16(a, O_REL[j], b) - 10)


def clear_unmet(d: Dip) -> None:
    """Pairs without contact lose their second component and their trade and research treaty flags."""
    for a in range(d.n):
        for b in range(d.n):
            if d.u8(a, O_CONTACT, b) == 0:
                d.set16(a, O_REL[1], b, 0)
                d.set8(a, O_TRADE, b, 0)
                d.set8(a, O_RESEARCH, b, 0)


# --- relation events -------------------------------------------------------------------------------------------------------
def notify_allies(d: Dip, other: int, subj: int, x1: int, rec_kind_arg: int = 0) -> None:
    """Event kind 10 (a treaty partner was attacked): every third empire whose pact marker for `other` names `subj`
    reacts with an amount-200 event of kind 15."""
    for k in range(d.n):
        if k != other and k != subj and d.u8(k, O_V7E4, other) == subj:
            relation_event(d, 200, other, k, 15, x1, subj)


def relation_event(d: Dip, amount: int, other: int, subj: int, kind: int, x1: int = 0, x2: int = 0) -> None:
    """The attitude of `subj` about `other` changes by `amount` (an event of kind `kind`); mirrored to the other side.
    amount == -10000 only stores a message record for a human `other`."""
    amount = s16(amount)
    kind = s16(kind)
    other, subj = s16(other), s16(subj)
    if other >= 8 or subj >= 8 or other > d.n or subj > d.n or other == subj or amount == 0:
        return
    if other < 0 or subj < 0:
        raise ValueError("negative empire index")
    if d.human(subj):
        return
    if d.u8(other, O_ELIM) == 1 or d.u8(subj, O_ELIM) == 1:
        return
    if d.u8(other, O_CONTACT, subj) == 0 or d.u8(subj, O_CONTACT, other) == 0:
        return
    if d.u8(other, O_TREATY, subj) == 6:
        return
    if kind == 10:
        notify_allies(d, other, subj, x1)
    if amount == -10000:
        if not d.human(other) or kind < 1:
            return
        d.set16(subj, O_EV_AMT, other, 10000)
        d.set8(subj, O_EV_KIND, other, kind)
        d.set16(subj, O_EV_X2, other, x2)
        d.set16(subj, O_EV_X1, other, x1)
        return
    att = d.i8(subj, O_ATT, other)
    amt = s16(amount * 2)
    if amount > 0:
        if att < 0:
            if amt + att > 10:
                amt = s16(10 - att)
        else:
            div = s16(cdiv(att, 25) + 1) or 1
            amt = cdiv(amount, div)
    else:
        if att > 0:
            pass                                   # keeps the doubled value
        else:
            div = s16(cdiv(att, -25) + 1) or 1
            amt = cdiv(amount, div)
    pers = d.u8(subj, O_PERS)
    if pers == 4 and amt < 0:
        amt = s16(amt << 1)
    if pers == 0 and amt < 0:
        amt = s16(cdiv(amt * 3, 2))
    if pers == 0 and amt > 0:
        amt = s16((amt * 3) >> 2)
    base = amt
    if d.u8(other, O_PICK_CHARM) == 1:
        amt = s16(amt << 1) if amt > 0 else s16(cdiv(amt, 2))
    tr = d.u8(subj, O_TREATY, other)
    if tr in (4, 5) and 0 < kind < 10 and amt < 0:
        if d.human(other):
            q = cdiv(amt, 4)
            d.set16(subj, O_REL[3], other, d.i16(subj, O_REL[3], other) + q)
            d.set16(other, O_REL[3], subj, d.i16(other, O_REL[3], subj) - q)
            return
        amt = 0
    if s8(tr) < 4:
        late = s32(d.stardate - 35000) > 100
        if not d.human(other) and not d.human(subj) and amt > 0 and late:
            amt = s16(amt << 1)
        if not d.human(other) and not d.human(subj) and amt < 0 and late:
            amt = cdiv(amt, (d.difficulty >> 1) + 1)
        if amt != 0:
            d.set8(subj, O_ATT, other, d.u8(subj, O_ATT, other) + amt)
            clamp_att(d, subj, other)
            for j in range(3):
                d.set16(subj, O_REL[j], other, d.i16(subj, O_REL[j], other) + amt)
            for j in range(3):
                d.set16(other, O_REL[j], subj, d.i16(subj, O_REL[j], other))
            if base < 0:
                q = cdiv(base, 4)
                d.set16(other, O_REL[3], subj, d.i16(other, O_REL[3], subj) - q)
                d.set16(subj, O_REL[3], other, d.i16(subj, O_REL[3], other) + q)
            else:
                d.set16(subj, O_REL[3], other, d.i16(subj, O_REL[3], other) + base)
            if abs(d.i16(subj, O_EV_AMT, other)) < abs(amt):
                d.set16(subj, O_EV_AMT, other, amt)
                d.set8(subj, O_EV_KIND, other, kind)
                d.set16(subj, O_EV_X2, other, x2)
                d.set16(subj, O_EV_X1, other, x1)
        if d.u8(subj, O_TREATY, other) != 2 and d.i8(subj, O_ATT, other) > 65:
            d.set8(subj, O_ATT, other, 65)
        d.set8(other, O_ATT, subj, d.u8(subj, O_ATT, other))


# --- treaty changes ---------------------------------------------------------------------------------------------------------
def _bond_unit(d: Dip, a: int, b: int) -> int:
    return d.tables.bond_turns[temper(d, a, b)] & 0xFF


def end_research(d: Dip, a: int, b: int) -> None:
    """a ends the research treaty with b (flag +0x637; also clears the other side)."""
    if b >= d.n or a >= d.n or d.u8(a, O_RESEARCH, b) == 0:
        return
    d.set8(b, O_V6DF, a, 8)
    old = d.u8(a, O_RESEARCH, b)
    if d.i8(a, O_ATT, b) < -100:
        d.set8(a, O_ATT, b, 0x9C)
    d.set8(b, O_ATT, a, d.u8(a, O_ATT, b))
    d.set8(a, O_RESEARCH, b, 0)
    d.set8(b, O_RESEARCH, a, 0)
    d.set8(a, O_V7E4, b, 0)
    d.set8(b, O_V7E4, a, 0)
    _broken_pact_penalty(d, a, b, old, 5, 15, 8, O_RESEARCH)


def end_trade(d: Dip, a: int, b: int) -> None:
    """a ends the trade treaty with b (flag +0x62F; also clears the other side)."""
    if b >= d.n or a >= d.n or d.u8(a, O_TRADE, b) == 0:
        return
    d.set8(b, O_V6DF, a, 7)
    old = d.u8(a, O_TRADE, b)
    if d.i8(a, O_ATT, b) < -100:
        d.set8(a, O_ATT, b, 0x9C)
    d.set8(b, O_ATT, a, d.u8(a, O_ATT, b))
    d.set8(a, O_TRADE, b, 0)
    d.set8(b, O_TRADE, a, 0)
    d.set8(a, O_V7E4, b, 0)
    d.set8(b, O_V7E4, a, 0)
    _broken_pact_penalty(d, a, b, old, 5, 15, 7, O_TRADE)


def _broken_pact_penalty(d: Dip, a: int, b: int, old: int, small: int, big: int, code: int, _flag: int) -> None:
    """Reputation, attitude and relation costs for the one who broke a pact."""
    if s8(d.u8(b, O_TREATY, a)) < 4 and old == 1:
        d.set8(a, O_REP, b, d.u8(a, O_REP, b) - (big if d.u8(a, O_PERS) == 4 else small))
        r = d.rnd(20) + d.rnd(20)
        v = d.i8(a, O_ATT, b)
        if v - s16(r) < -100:
            d.set8(a, O_ATT, b, 0x9C)
        else:
            d.set8(a, O_ATT, b, v - r)
        if d.i8(a, O_ATT, b) < -100:
            d.set8(a, O_ATT, b, 0x9C)
        d.set8(b, O_ATT, a, d.u8(a, O_ATT, b))
        r = d.rnd(20)
        v = d.i8(a, O_ATT_TARGET, b)
        if v - r < -100:
            d.set8(a, O_ATT_TARGET, b, 0x9C)
        else:
            d.set8(a, O_ATT_TARGET, b, v - r)
        d.set8(b, O_ATT_TARGET, a, d.u8(a, O_ATT_TARGET, b))
        d.set8(a, O_V747, b, code)
        for k in range(d.n):
            if k != a and k != b:
                d.set8(a, O_REP, k, d.u8(a, O_REP, k) - 5)


def end_tribute(d: Dip, a: int, b: int) -> None:
    """a ends the tribute arrangement with b."""
    if b >= d.n or a >= d.n:
        return
    d.set8(b, O_REFUSALS, a, d.u8(b, O_REFUSALS, a) + 1)
    old = d.i16(a, O_TRIBUTE, b)
    if d.i8(a, O_ATT, b) < -100:
        d.set8(a, O_ATT, b, 0x9C)
    d.set8(b, O_ATT, a, d.u8(a, O_ATT, b))
    d.set16(a, O_TRIBUTE, b, 0)
    d.set16(b, O_TRIBUTE, a, 0)
    d.set8(a, O_V7E4, b, 0)
    d.set8(b, O_V7E4, a, 0)
    if s8(d.u8(b, O_TREATY, a)) < 4 and old > 0:
        d.set8(a, O_REP, b, d.u8(a, O_REP, b) - (20 if d.u8(a, O_PERS) == 4 else 10))
        r = d.rnd(50) + d.rnd(50)
        v = d.i8(a, O_ATT, b)
        if v - s16(r) < -100:
            d.set8(a, O_ATT, b, 0x9C)
        else:
            d.set8(a, O_ATT, b, v - r)
        if d.i8(a, O_ATT, b) < -100:
            d.set8(a, O_ATT, b, 0x9C)
        d.set8(b, O_ATT, a, d.u8(a, O_ATT, b))


def break_treaty(d: Dip, a: int, b: int) -> None:
    """a cancels the pact (non-aggression, alliance or peace) with b."""
    if not (b < d.n and a < d.n):
        return
    if d.u8(a, O_TREATY, b) == 0 or s8(d.u8(b, O_TREATY, a)) >= 4:
        return
    d.set8(b, O_V727, a, 1)
    d.set8(b, O_REFUSALS, a, d.u8(b, O_REFUSALS, a) + 1)
    d.set8(b, O_V6DF, a, d.u8(b, O_TREATY, a))
    d.set8(a, O_BOND, b, 0)
    d.set8(b, O_BOND, a, 0)
    tr = d.u8(a, O_TREATY, b)
    pen = 0
    if tr == 1:
        pen = -20
    if tr == 2:
        pen = -40
    if tr == 3:
        pen = -40
    if d.u8(a, O_PERS) == 4:
        pen *= 3
    d.set8(a, O_REP, b, d.u8(a, O_REP, b) - pen)
    for k in range(d.n):
        if k != a and k != b and d.u8(k, O_ELIM) == 0 and (d.u8(a, O_CONTACT, k) == 1 or d.u8(b, O_CONTACT, k) == 1):
            d.set8(k, O_V7EE, a, d.u8(k, O_V7EE, a) + (-20 if d.u8(k, O_PERS) == 4 else -10))
            d.set8(k, O_V7F6, a, b)
            d.set8(k, O_V7FE, a, d.u8(a, O_TREATY, b))
    d.set8(b, O_V7EE, a, d.u8(b, O_V7EE, a) + (-20 if d.u8(b, O_PERS) == 4 else -10))
    d.set8(b, O_V7F6, a, b)
    d.set8(b, O_V7FE, a, d.u8(a, O_TREATY, b))
    if d.u8(a, O_TREATY, b) == 2:
        if d.i8(a, O_ATT_TARGET, b) - s16(pen) < -100:
            d.set8(a, O_ATT_TARGET, b, 0x9C)
        else:
            d.set8(a, O_ATT_TARGET, b, d.u8(a, O_ATT_TARGET, b) - pen)
        if d.i8(a, O_ATT_TARGET, b) < -100:
            d.set8(a, O_ATT_TARGET, b, 0x9C)
        d.set8(b, O_ATT_TARGET, a, d.u8(a, O_ATT_TARGET, b))
    if pen != 0:
        d.set8(a, O_V747, b, d.u8(a, O_TREATY, b))
        d.set8(b, O_V747, a, d.u8(a, O_TREATY, b))
        d.set8(b, O_ATT, a, d.u8(a, O_ATT, b))
    d.set8(a, O_TREATY, b, 0)
    d.set8(b, O_TREATY, a, 0)
    d.set8(a, O_V7E4, b, 0)
    d.set8(b, O_V7E4, a, 0)
    if d.i8(a, O_ATT, b) < -100:
        d.set8(a, O_ATT, b, 0x9C)
    d.set8(b, O_ATT, a, d.u8(a, O_ATT, b))
    for j in range(4):
        d.set16(a, O_REL[j], b, -200)
        d.set16(b, O_REL[j], a, -200)


def declare_war(d: Dip, a: int, b: int) -> None:
    """a declares war on b (the pending action 0 at the turn end, or an audience)."""
    if d.human(a) and d.u8(a, O_WARFLAG, b) == 0:
        d.set8(a, O_WARFLAG, b, 1)
    if d.human(b) and d.u8(b, O_WARFLAG, a) == 0:
        d.set8(b, O_WARFLAG, a, 1)
    if not (a < d.n and b < d.n):
        return
    if s8(d.u8(a, O_TREATY, b)) >= 4:
        return
    d.set8(a, O_REFUSALS, b, 0)
    d.set8(b, O_REFUSALS, a, 0)
    for o_ in (O_V6EF, O_V6FF):
        d.set16(a, o_, b, 0)
        d.set16(b, o_, a, 0)
    d.set8(a, O_V70F, b, 0)
    d.set8(b, O_V70F, a, 0)
    end_trade(d, a, b)
    end_research(d, a, b)
    end_tribute(d, a, b)
    break_treaty(d, a, b)
    d.set8(a, O_ATT_TARGET, b, d.u8(a, O_ATT_TARGET, b) - 10)
    d.set8(b, O_ATT_TARGET, a, d.u8(b, O_ATT_TARGET, a) - 10)
    v = (0xB5 - d.rnd(25)) & 0xFF
    d.set8(a, O_ATT, b, v)
    d.set8(b, O_ATT, a, v)
    if not d.human(a) and not d.human(b):
        st = 4
    else:
        st = 5 if d.difficulty < 3 else 6
    if d.human(a) or d.human(b):
        d.set8(a, O_TREATY, b, st)
        d.set8(b, O_TREATY, a, st)
    else:
        d.set8(a, O_TREATY, b, 4)
        d.set8(b, O_TREATY, a, 4)
    for j in range(3):
        d.set16(a, O_REL[j], b, -200)
        d.set16(b, O_REL[j], a, -200)
    d.set16(a, O_REL[3], b, -130)
    d.set16(b, O_REL[3], a, -130)
    d.set8(a, O_V7E4, b, 0xFF)
    d.set8(b, O_V7E4, a, 0xFF)
    d.set8(a, O_V717, b, 0)
    d.set8(b, O_V717, a, 0)
    d.set8(a, O_BOND, b, 0)
    d.set8(b, O_BOND, a, 0)


def make_peace(d: Dip, a: int, b: int) -> None:
    """Peace treaty between a and b: bond 30 turns, attitude +50 (at most 0)."""
    d.set8(a, O_TREATY, b, 3)
    d.set8(b, O_TREATY, a, 3)
    d.set8(a, O_ATT, b, d.u8(a, O_ATT, b) + 0x32)
    if d.i8(a, O_ATT, b) > 0:
        d.set8(a, O_ATT, b, 0)
    d.set8(b, O_ATT, a, d.u8(a, O_ATT, b))
    d.set8(a, O_BOND, b, 0x1E)
    d.set8(b, O_BOND, a, 0x1E)
    d.set8(a, O_REFUSALS, b, 0)
    d.set8(b, O_REFUSALS, a, 0)
    for o_ in (O_V6EF, O_V6FF):
        d.set16(a, o_, b, 0)
        d.set16(b, o_, a, 0)
    d.set8(b, O_V70F, a, 0)
    d.set8(a, O_V70F, b, 0)


def set_tribute(d: Dip, a: int, b: int, amount: int) -> None:
    """Tribute arrangement a -> b (the amount code in EBX); protects the relation for a while."""
    d.set16(a, O_TRIBUTE, b, amount)
    d.set8(a, O_REFUSALS, b, 0)
    d.set8(b, O_REFUSALS, a, 0)
    d.set8(a, O_BOND, b, d.u8(a, O_BOND, b) + (_bond_unit(d, a, b) * 2))
    d.set8(b, O_BOND, a, d.u8(b, O_BOND, a) + (_bond_unit(d, b, a) * 2))


def set_treaty(d: Dip, a: int, b: int, kind: int) -> None:
    """New pact of `kind` (1 non-aggression, 2 alliance) between a and b; bond grows by 1.5 resp. 2 x the unit."""
    d.set8(a, O_TREATY, b, kind)
    d.set8(b, O_TREATY, a, kind)
    d.set8(a, O_REFUSALS, b, 0)
    d.set8(b, O_REFUSALS, a, 0)
    ua, ub = _bond_unit(d, a, b), _bond_unit(d, b, a)
    if kind == 1:
        d.set8(a, O_BOND, b, d.u8(a, O_BOND, b) + ua + cdiv(ua, 2))
        d.set8(b, O_BOND, a, d.u8(b, O_BOND, a) + ub + cdiv(ub, 2))
    elif kind == 2:
        d.set8(a, O_BOND, b, d.u8(a, O_BOND, b) + ua * 2)
        d.set8(b, O_BOND, a, d.u8(b, O_BOND, a) + ub * 2)


def pending_actions(d: Dip) -> None:
    """Turn end: carry out the actions queued on the Races screen (0 declare war, 1 make peace, 2 cancel a pact)."""
    for a in range(d.n):
        for b in range(d.n):
            if a == b or d.u8(b, O_ELIM) != 0 or d.u8(a, O_ELIM) != 0:
                continue
            act = d.u8(a, O_PENDING, b)
            if act == 0:
                declare_war(d, a, b)
            elif act == 1:
                make_peace(d, a, b)
            elif act == 2:
                break_treaty(d, a, b)
            else:
                d.set8(a, O_PENDING, b, 0xFF)
            d.set8(a, O_PENDING, b, 0xFF)


# --- per-turn steps ---------------------------------------------------------------------------------------------------------------
def pressure_on_humans(d: Dip) -> None:
    """From difficulty 3 on, a human with many treaties makes every unrelated AI like it a little less each turn."""
    if d.difficulty < 3:
        return
    for h in range(d.n):
        if not d.human(h):
            continue
        sums = 0
        for j in range(d.n):
            if d.u8(h, O_CONTACT, j) != 0 and j != h:
                if d.u8(h, O_TREATY, j) == 1:
                    sums += 100
                if d.u8(h, O_TREATY, j) == 2:
                    sums += 200
                if d.u8(h, O_TRADE, j) != 0:
                    sums += 50
                if d.u8(h, O_RESEARCH, j) != 0:
                    sums += 50
        if d.u8(h, O_GOV) == 3:
            sums = cdiv(s16(sums) * 2, 3)
        if d.difficulty == 3:
            sums = _half16(sums)
        sums = s16(sums)
        if sums <= 0:
            continue
        for i in range(d.n):
            if d.human(i):
                continue
            if (d.u8(h, O_CONTACT, i) != 0 and d.u8(h, O_TREATY, i) == 0 and d.u8(h, O_RESEARCH, i) == 0
                    and d.u8(h, O_TRADE, i) == 0 and d.u8(i, O_PERS) != 5):
                d.set8(h, O_ATT, i, d.i8(h, O_ATT, i) - cdiv(sums, 100))
                if d.rnd(100) <= sums % 100:
                    d.set8(h, O_ATT, i, d.u8(h, O_ATT, i) - 1)
                if d.i8(h, O_ATT, i) <= -100:
                    d.set8(h, O_ATT, i, 0x9C)
                d.set8(i, O_ATT, h, d.u8(h, O_ATT, i))


def _half16(v: int) -> int:
    """cwd; sub ax,dx; sar ax,1 on a 16-bit value."""
    v = s16(v)
    return (v + (1 if v < 0 else 0)) >> 1


def relax_relations(d: Dip) -> None:
    """Every turn each relation component below 0 climbs by rnd(5) and each below 50 by another rnd(5) (not in total war);
    the fourth component is kept within -200..200."""
    for a in range(d.n):
        for b in range(d.n):
            if d.u8(a, O_TREATY, b) == 6:
                continue
            for j in range(4):
                if d.i16(a, O_REL[j], b) < 0:
                    d.set16(a, O_REL[j], b, d.i16(a, O_REL[j], b) + d.rnd(5))
                if d.i16(a, O_REL[j], b) < 0x32:
                    d.set16(a, O_REL[j], b, d.i16(a, O_REL[j], b) + d.rnd(5))
            if d.i16(a, O_REL[3], b) < -200:
                d.set16(a, O_REL[3], b, -200)
            if d.i16(a, O_REL[3], b) > 200:
                d.set16(a, O_REL[3], b, 200)


def turn_begin(d: Dip) -> None:
    """Start of the turn: relations relax, the events of the last turn are moved to the "last turn" slot (they stop the
    attitude drift this turn), treaty bonds tick down (an expired peace ends), the war length counters tick."""
    relax_relations(d)
    for a in range(d.n):
        for b in range(d.n):
            d.set16(a, O_V737, b, d.i16(a, O_EV_AMT, b))
            d.set16(a, O_EV_AMT, b, 0)
            for off in (O_EV_KIND, 0x757, 0x75F, 0x767, 0x76F, O_EV_POOL):
                d.set8(a, off, b, 0)
            d.set16(a, 0x777, b, 0)
    for a in range(d.n):
        for b in range(a + 1, d.n):
            if d.i8(a, O_BOND, b) > 0:
                d.set8(a, O_BOND, b, d.u8(a, O_BOND, b) - 1)
            if d.i8(b, O_BOND, a) > 0:
                d.set8(b, O_BOND, a, d.u8(b, O_BOND, a) - 1)
            if d.u8(a, O_BOND, b) == 0 and d.u8(a, O_TREATY, b) == 3:
                d.set8(a, O_TREATY, b, 0)
                d.set8(b, O_TREATY, a, 0)
    for a in range(d.n):
        for b in range(a + 1, d.n):
            if s8(d.u8(a, O_TREATY, b)) > 3:
                if d.u8(a, O_V717, b) < 0xFA:
                    d.set8(a, O_V717, b, d.u8(a, O_V717, b) + 1)
                if d.u8(b, O_V717, a) < 0xFA:
                    d.set8(b, O_V717, a, d.u8(b, O_V717, a) + 1)


def turn_start(d: Dip, notify: Callable | None = None) -> None:
    """Start of the diplomacy step of a turn: unmet pairs cleared, pressure on humans, change notices, the treaty state
    saved, food-deficit counters, the four relation components recover by 10 (at most 0), counters tick."""
    clear_unmet(d)
    pressure_on_humans(d)
    if notify:
        notify(d)
    for a in range(d.n):
        for b in range(d.n):
            d.set8(a, O_PREV_TREATY, b, d.u8(a, O_TREATY, b))
    for a in range(d.n):
        if d.i16(a, O_FOODNET) < 0:
            d.set16(a, O_V7EC, 0, d.i16(a, O_V7EC) + 1)
        else:
            d.set16(a, O_V7EC, 0, 0)
    for a in range(d.n):
        for b in range(d.n):
            for j in range(4):
                d.set16(a, O_REL[j], b, d.i16(a, O_REL[j], b) + 10)
            for j in range(4):
                if d.i16(a, O_REL[j], b) > 0:
                    d.set16(a, O_REL[j], b, 0)
    for a in range(d.n):
        if d.u8(a, O_V816):
            d.set8(a, O_V816, 0, d.u8(a, O_V816) - 1)
    for a in range(d.n):
        for b in range(d.n):
            if not d.human(a) and d.human(b) and d.u8(a, O_CONTACT, b) != 0:
                if d.i16(a, O_V817, b) < 0xFA:
                    d.set16(a, O_V817, b, d.i16(a, O_V817, b) + 1)
                if d.u8(a, O_V88F, b) < 0xFA:
                    d.set8(a, O_V88F, b, d.u8(a, O_V88F, b) + 1)


def attitude_drift(d: Dip) -> None:
    """The AI-side random events of a turn and the drift of every attitude towards its target."""
    n = d.n
    for i in range(n):
        for j in range(i + 1, n):
            if d.human(i) and d.human(j):
                continue
            if d.rnd(2) == 1 and d.i8(i, O_ATT, j) < -50 and d.i8(i, O_BOND, j) > 0:
                relation_event(d, 1, i, j, 0, 0, 0)
            if d.u8(i, O_TREATY, j) == 1:
                if d.rnd(100) <= 100 - d.i8(i, O_ATT, j):
                    relation_event(d, d.rnd(3), i, j, 0, 0, 0)
            if d.u8(i, O_TRADE, j) == 1:
                if d.rnd(100) <= 100 - d.i8(i, O_ATT, j):
                    relation_event(d, d.rnd(3), i, j, 12, 0, 0)
            if d.u8(i, O_RESEARCH, j) == 1:
                if d.rnd(100) <= 100 - d.i8(i, O_ATT, j):
                    relation_event(d, d.rnd(3), i, j, 13, 0, 0)
            if d.u8(i, O_TREATY, j) == 2:
                relation_event(d, d.rnd(5), i, j, 0, 0, 0)
            if d.i16(i, O_TRIBUTE, j) == 1:
                if d.rnd(100) <= 100 - d.i8(i, O_ATT, j):
                    relation_event(d, d.rnd(3), i, j, 14, 0, 0)
            if d.i16(i, O_TRIBUTE, j) == 2:
                if d.rnd(100) <= 100 - d.i8(i, O_ATT, j):
                    relation_event(d, d.rnd(8), i, j, 14, 0, 0)
            if d.i8(i, O_ATT, j) > 100:
                d.set8(i, O_ATT, j, 100)
            if d.i8(j, O_ATT, i) > 100:
                d.set8(j, O_ATT, i, 100)
    if d.near_colony is not None:
        for i in range(n):
            for j in range(n):
                if d.human(i) and not d.human(j) and d.u8(i, O_TREATY, j) != 2:
                    nc = d.near_colony(i, j)
                    if nc is None:
                        continue
                    planet, far, value, pop = nc
                    if planet == -1 or pop is None or far == -1 or pop <= 4 or value <= 100:
                        continue
                    relation_event(d, -(pop - 4 + cdiv(value, 50)), i, j, 5, far, 0)
    for i in range(n):
        for j in range(n):
            r = d.rnd(0x69)
            if abs(d.i8(i, O_ATT, j)) < r:
                if d.rnd(4) != 1:
                    delta = 0
                else:
                    delta = d.rnd(2) - 1
            else:
                delta = 0
            if j != i and d.i16(i, O_V737, j) == 0:
                tgt = d.i8(i, O_ATT_TARGET, j)
                cur = d.i8(i, O_ATT, j)
                if tgt > cur:
                    d.set8(i, O_ATT, j, cur + delta)
                    if d.i8(i, O_ATT, j) > tgt:
                        d.set8(i, O_ATT, j, tgt)
                else:
                    d.set8(i, O_ATT, j, cur - delta)
                    if d.i8(i, O_ATT, j) < tgt:
                        d.set8(i, O_ATT, j, tgt)
                clamp_att(d, i, j)
            if s8(d.u8(i, O_TREATY, j)) >= 4 and d.i8(i, O_ATT, j) > -90:
                d.set8(i, O_ATT, j, 0xA6)
                d.set8(j, O_ATT, i, 0xA6)
    for i in range(n):
        for j in range(n):
            if i == j:
                d.set8(i, O_ATT, j, 0)
            else:
                d.set8(i, O_ATT, j, d.u8(j, O_ATT, i))
    for i in range(n):
        for j in range(n):
            if d.u8(i, O_V806, j):
                d.set8(i, O_V806, j, d.u8(i, O_V806, j) - 1)
            if d.u8(i, O_V80E, j):
                d.set8(i, O_V80E, j, d.u8(i, O_V80E, j) - 1)
    if s16(d.mode) == 3:
        for i in range(n):
            for j in range(n):
                if i != j:
                    d.set8(i, O_TREATY, j, 6)
                    d.set8(j, O_TREATY, i, 6)
                    d.set8(i, O_ATT, j, 0x9C)
                    d.set8(j, O_ATT, i, 0x9C)


# --- answers to proposals ----------------------------------------------------------------------------------------------------------
def answer_class(d: Dip, a: int, b: int, hardness: int, comp: int) -> int:
    """How AI a answers a proposal of b: 0 = flat refusal, 2 = refusal, 1 = reluctant, 3 = accepts.

    `hardness` is the proposal's own threshold (higher = harder to get), `comp` (0..3) the relation component that
    counts. Every call costs: all four components of a about b fall by 10 and component `comp` by a random amount more.
    """
    hardness = s16(hardness)
    s = s16(d.i8(a, O_REP, b)) + s16(d.i8(a, O_ATT, b))
    v7ee = d.i8(a, O_V7EE, b)
    s = s16(s + v7ee)
    if d.u8(a, O_PERS) == 4:
        s = s + v7ee
    if d.u8(a, O_PERS) == 4 and d.u8(a, O_V727, b) == 1:
        bias = d.tables.temper_relation[6]
    else:
        bias = d.tables.temper_relation[d.u8(a, O_PERS)]
    bx = s16(hardness - bias)
    r = d.rnd(100)
    score = s16(r + s - bx)
    if comp <= 3:
        score = s16(score + d.i16(a, O_REL[comp], b))
    refusal_penalty(d, a, b)
    if comp <= 3:
        extra = {0: (30, 20), 1: (30, 20), 2: (50, 20), 3: (50, 50)}[comp]
        d.set16(a, O_REL[comp], b, d.i16(a, O_REL[comp], b) - (d.rnd(extra[0]) + extra[1]))
    if d.u8(b, O_PICK_CHARM) != 0:
        score = s16(score + 0x32)
    elif d.u8(b, O_PICK_B2) != 0:
        score = s16(score - 0x32)
    if d.u8(b, O_PICK_B8) != 0:
        score = s16(score + 0x19)
    if d.u8(b, O_GOV) == 3:
        score = s16(score + 0x1E)
    score = s16(score + (d.leader_bonus(b) if d.leader_bonus else 0))
    if score < -0x4B:
        return 0
    if score < -0x32:
        return 2
    if score < 0:
        return 1
    return 3


def init_pair_state(d: Dip) -> None:
    """New game: every pair starts with the race-pair attitude, empty treaties, counters and relation components."""
    n = d.n
    ra = d.tables.race_attitude
    for a in range(n):
        for b in range(n):
            start = ra[d.u8(a, O_RACE) * 14 + d.u8(b, O_RACE)] & 0xFF if ra else 0
            for off in (O_TREATY, O_TRADE, O_RESEARCH):
                d.set8(a, off, b, 0)
            d.set8(a, O_ATT, b, start)
            d.set8(a, O_ATT_TARGET, b, start)
            d.set8(a, O_WARFLAG, b, 0)
            for off in (0x65F, 0x66F, 0x67F, 0x68F, 0x69F, 0x6AF, 0x6BF):
                d.set16(a, off, b, 0)
            for off in (0x64F, 0x6CF, O_REP, 0x71F, 0x7EE, 0x88F, 0x72F, 0x70F, 0x717, 0x727, 0x74F, 0x657, 0x757, 0x75F,
                        0x767, 0x76F, 0x787, 0x7DC):
                d.set8(a, off, b, 0)
            for off in (0x7F6, 0x7E4):
                d.set8(a, off, b, 0xFF)
            for off in (0x7CC, 0x63F, 0x6EF, 0x6FF, 0x777):
                d.set16(a, off, b, 0)
            d.set16(a, 0x837, b, 0xFFFF)
            d.set8(a, O_PENDING, b, 0xFF)
            d.set8(a, O_V816, 0, 0)
            d.set16(a, O_V817, b, 0)
            d.set16(b, O_V817, a, 0)
        d.set8(a, 0xE71, 0, 0xFF)
        d.set8(a, 0x7CB, 0, 0xFF)
        d.set16(a, 0x7C7, 0, 0xFFFF)
        d.set8(a, 0x7C9, 0, 0)
        d.set16(a, 0xE73, 0, 0)
    for a in range(n):
        if d.human(a):
            continue
        for b in range(a + 1, n):
            if d.human(b):
                v = {0: -3, 1: -2, 2: 0, 3: 0, 4: 2, 5: 5}.get(d.u8(a, O_PERS))
                if v is not None:
                    d.set16(a, 0x827, b, v)
                    d.set16(b, 0x827, a, v)
    d.mode = 0
