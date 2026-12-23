# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Model of the classic AI's colony management (#122): the planner that runs before the colony step of a turn.

Per AI empire (personality byte +0x28 not 100, highest index first) the original does, in this order: collect the
empire's colonies (blockaded first), clear the build queues after a new tech (cheating levels), keep the designs of
ships under construction, the freighter top-up, ship upgrade cheats, buy items outright, then the job assignment
(`jobs`: blockaded colonies, unblockaded colonies, research / industry balance, farmers) with building choices.

This module ports the parts checked so far against the routine oracle (`oracle/check_ai_colonies.py`); the layout of
the per-colony working entry (13 bytes) and the jobs of a pop word follow docs/re/ai-colonies.md. A pop word holds the
race in bits 0..3, origin 4..6, job 7..8 (0 farmer, 1 worker, 2 scientist), bit 9 working, bit 10 flagged.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402
from economy import s16, tdiv  # noqa: E402

COLONY_TABLE_ALIGN = 0      # the colony table's address modulo 4 in the running game (hypothesis, see ai-colonies.md)
BUY_RATES = (2, 5, 10)      # BC per missing point: above half the cost, from half to a tenth, below a tenth
JOB_MASK = 0x180
WORKING = 0x200
FLAGGED = 0x400


# --- the original's qsort (Watcom C library): 3-way quicksort above 15 items, a shell sort with gaps 3 and 1 below ----
def wc_qsort(items: list, cmp, size: int = 4, aligned: bool = True) -> None:
    """In-place sort of `items` exactly as the original's library routine orders ties. `cmp(a, b)` compares two items
    like the C comparator (the items stand for the records). `size` is the record size in bytes and `aligned` tells
    whether the array starts on a 4-byte boundary: only an aligned array of 4-byte records keeps its pivot as a copy,
    any other pivot is moved to the front first (so the order of equal items depends on the address)."""
    n = len(items)
    if n < 2:
        return
    copy_pivot = size == 4 and aligned
    stack: list[tuple[int, int]] = []
    lo, cnt = 0, n

    def swap(i: int, j: int) -> None:
        """Exchanges two items."""
        items[i], items[j] = items[j], items[i]

    def med3(a: int, b: int, c: int) -> int:
        """Median of three, as the Watcom qsort picks its pivot."""
        if cmp(items[a], items[b]) <= 0:
            if cmp(items[a], items[c]) >= 0:
                return a
            return c if cmp(items[b], items[c]) > 0 else b
        if cmp(items[a], items[c]) <= 0:
            return a
        return b if cmp(items[b], items[c]) > 0 else c

    while True:
        if cnt > 1:
            if cnt < 16:                         # shell sort: first pass over the chain of the first item only
                end = lo + cnt
                for gap in (3, 1):
                    k = lo + gap
                    while k < end:
                        p = k
                        while p > lo and cmp(items[p - gap], items[p]) > 0:
                            swap(p - gap, p)
                            p -= gap
                        k += gap
            else:
                mid = lo + (cnt >> 1)
                if cnt > 29:
                    first, last = lo, lo + cnt - 1
                    if cnt > 42:
                        d = cnt >> 3
                        first = med3(lo, lo + d, lo + 2 * d)
                        mid = med3(mid - d, mid, mid + d)
                        last = med3(last - 2 * d, last - d, last)
                    mid = med3(first, mid, last)
                if copy_pivot:
                    pivot = items[mid]
                else:
                    swap(lo, mid)
                    pivot = items[lo]
                a = i = lo
                j = d_ = lo + cnt - 1
                while True:
                    while i <= j:
                        r = cmp(items[i], pivot)
                        if r > 0:
                            break
                        if r == 0:
                            swap(a, i)
                            a += 1
                        i += 1
                    while i <= j:
                        r = cmp(items[j], pivot)
                        if r < 0:
                            break
                        if r == 0:
                            swap(d_, j)
                            d_ -= 1
                        j -= 1
                    if i > j:
                        break
                    swap(i, j)
                    i += 1
                    j -= 1
                end = lo + cnt
                s = min(a - lo, i - a)
                for t in range(s):
                    swap(lo + t, i - s + t)
                s = min(d_ - j, end - d_ - 1)
                for t in range(s):
                    swap(i + t, end - s + t)
                lt, gt = i - a, d_ - j
                if gt < lt:
                    if lt > 1:
                        stack.append((lo, lt))
                        lo, cnt = end - gt, gt
                        continue
                else:
                    stack.append((end - gt, gt))
                    cnt = lt
                    continue
        if not stack:
            return
        lo, cnt = stack.pop()


# --- production keys of a pop (the sort keys of the job assignment) --------------------------------------------------
def prod_kind(g: "E.Game", c: int, word: int, kind: int) -> int:
    """Value of one pop for the job `kind` (0 food in 1/2 units, 1 industry, 2 research), in quarter units scaled by
    the gravity factor; flagged pops count 3/4. Food is halved (toward zero)."""
    race = word & 0xF
    v = s16(E.RACE_BASE[kind](g, c, race))
    if v > 0:
        v *= 3 if word & FLAGGED else 4
        v *= E.gravity_factor(g, c, race, 4)
    if kind == 0:
        v = tdiv(s16(v), 2)
    return v


def pass_out_imports(g: "E.Game", player: int, colony: int = -1) -> None:
    """The empire's food shipping. With a colony given (the single-colony recalculation) the growth
    and specialty of every colony that was short of food are recomputed afterwards, then those of the given colony."""
    col = g.colonies
    needy = [c for c in range(g.num_colonies) if col.i8(c, 0) == player and col.u8(c, 6) == 0
             and not E.production_blackout(g, c) and col.i16(c, 0xE7) - col.u8(c, 0xEF) < 0
             and not E.blockaded(g, c)]
    E.food_shipping(g, player)
    if colony >= 0:
        for c in needy:
            E.population_growth(g, c)
            E.specialty(g, c)
        if colony not in needy:
            E.population_growth(g, colony)
            E.specialty(g, colony)


class Entry:
    """The 13-byte working entry of a colony (offsets 0..12; the two s16 worth values live in `hi` / `lo`)."""
    __slots__ = ("c", "farm_fixed", "work_fixed", "fixed", "first", "end", "limit", "poll", "hi", "lo", "flag")

    def __init__(self, c: int):
        self.c = c
        self.farm_fixed = self.work_fixed = self.fixed = self.first = self.end = self.limit = self.poll = 0
        self.hi = self.lo = 0
        self.flag = 0


class Ai:
    """One AI empire's planner state (the original's globals: the entry list and its blockaded / unblockaded parts)."""

    def __init__(self, g: "E.Game", player: int):
        """State of one empire's colony planning."""
        self.g, self.p = g, player
        self.entries: list[Entry] = []
        self.priority: dict[int, int] = {}          # colonies the AI data pass marks to buy first (not modelled)
        self.freighter_hint: bool | None = None     # forces the outcome of the freighter top-up draw (turn pairs)
        self.n_block = 0
        self.sort_colony = -1
        self.sort_entry: Entry | None = None

    # -- collection ----------------------------------------------------------------------------------------------
    @property
    def blockaded(self) -> list[Entry]:
        return self.entries[:self.n_block]

    @property
    def unblockaded(self) -> list[Entry]:
        """The entries of the colonies that are not blockaded."""
        return self.entries[self.n_block:]

    def collect(self) -> None:
        """One entry per colony of the empire that can be planned, from the last colony to the first."""
        g = self.g
        entries = []
        for c in range(g.num_colonies - 1, -1, -1):
            if g.colonies.i8(c, 0) == self.p and not E.production_blackout(g, c) and g.colonies.u8(c, 6) == 0:
                entries.append(Entry(c))
        n_block = sum(1 for e in entries if E.blockaded(g, e.c))
        wc_qsort(entries, lambda a, b: int(E.blockaded(g, b.c)) - int(E.blockaded(g, a.c)), 13)
        self.entries, self.n_block = entries, n_block

    # -- small helpers ---------------------------------------------------------------------------------------------
    def word(self, c: int, k: int) -> int:
        return E.pop_word(self.g, c, k)

    def set_word(self, c: int, k: int, v: int) -> None:
        E.set_pop_word(self.g, c, k, v)

    def set_job(self, c: int, k: int, job: int, working: bool = True) -> None:
        """Puts a colonist on a job."""
        w = self.word(c, k) & ~JOB_MASK
        w |= job << 7
        if working:
            w |= WORKING
        self.set_word(c, k, w)

    def sort_pops(self, c: int, start: int, count: int, key) -> None:
        """Sorts a run of colonists with the original's qsort (the order depends on alignment)."""
        sub = [self.word(c, start + k) for k in range(count)]
        aligned = (COLONY_TABLE_ALIGN + c * E.COLONY_SIZE + 0x0C + 4 * start) % 4 == 0
        wc_qsort(sub, key, 4, aligned)
        for k, w in enumerate(sub):
            self.set_word(c, start + k, w)

    def recalc(self, c: int) -> None:
        """The per-colony step of the economy pass."""
        E.colony_pass(self.g, c)

    def colony_calculation(self, c: int) -> None:
        """Recalculate one colony: the colony step, the food shipping of its owner and the owner's sums."""
        g = self.g
        owner = g.colonies.i8(c, 0)
        if g.colonies.u8(c, 6) == 0:
            E.colony_pass(g, c)
            pass_out_imports(g, owner, c)
        E.player_stats(g, owner)

    def post_production(self) -> None:
        """Food shipping, growth rates and specialty of the empire's colonies."""
        g = self.g
        E.food_shipping(g, self.p)
        for c in range(g.num_colonies - 1, -1, -1):
            if g.colonies.i8(c, 0) == self.p and g.colonies.u8(c, 6) == 0:
                E.population_growth(g, c)
                E.specialty(g, c)
        E.player_stats(g, self.p)

    def player_calculations(self) -> None:
        """Recalculates every colony of the empire."""
        g = self.g
        for c in range(g.num_colonies - 1, -1, -1):
            if g.colonies.i8(c, 0) == self.p and g.colonies.u8(c, 6) == 0:
                self.recalc(c)
        self.post_production()

    # -- comparators (the original's, on pop words; the colony is the one being sorted) ---------------------------
    def cmp_fixed(self, a: int, b: int) -> int:
        fa = 1 if (a & 0xF) in (8, 9) else 0
        fb = 1 if (b & 0xF) in (8, 9) else 0
        return fb - fa

    def cmp_fi(self, a: int, b: int) -> int:
        """Sort order of colonists by food against industry."""
        g, c = self.g, self.sort_colony
        ka = s16(prod_kind(g, c, a, 0)) - s16(prod_kind(g, c, a, 1))
        kb = s16(prod_kind(g, c, b, 0)) - s16(prod_kind(g, c, b, 1))
        if ka == kb:
            return prod_kind(g, c, a, 0) - prod_kind(g, c, b, 0)
        return kb - ka

    def cmp_ri(self, a: int, b: int) -> int:
        """Sort order by research against industry."""
        g, c = self.g, self.sort_colony
        ia, ib = s16(prod_kind(g, c, a, 1)), s16(prod_kind(g, c, b, 1))
        da = s16(prod_kind(g, c, a, 2)) - ia
        db = s16(prod_kind(g, c, b, 2)) - ib
        if da == db:
            if ia == ib:
                return (a & 0xF) - (b & 0xF)
            return ia - ib
        return db - da

    def cmp_fri(self, a: int, b: int) -> int:
        """The same with the food penalty taken into account."""
        g, c = self.g, self.sort_colony
        if g.colonies.u8(c, 0xDD) == 0:
            return self.cmp_ri(a, b)
        fa, ia, ra = (s16(prod_kind(g, c, a, k)) for k in range(3))
        fb, ib, rb = (s16(prod_kind(g, c, b, k)) for k in range(3))
        ka, kb = s16(fa + ra - 2 * ia), s16(fb + rb - 2 * ib)
        if ka == kb:
            if fa != fb:
                return fb - fa
            if ia == ib:
                return (a & 0xF) - (b & 0xF)
            return ia - ib
        return kb - ka

    def worth_fir(self, e: Entry, word: int) -> int:
        """Food minus industry for a worker (+1000 when the polluting limit is below the colony's
        pollution), else food minus research."""
        g = self.g
        f = s16(prod_kind(g, e.c, word, 0))
        if word & JOB_MASK == 0x80:
            v = f - s16(prod_kind(g, e.c, word, 1))
            if e.poll < g.colonies.i16(e.c, 8):
                v += 1000
            return v
        return f - s16(prod_kind(g, e.c, word, 2))

    def cmp_fir(self, a: int, b: int) -> int:
        """Sort order by food, industry and research together."""
        e = self.sort_entry
        g, c = self.g, e.c
        fa, fb = s16(prod_kind(g, c, a, 0)), s16(prod_kind(g, c, b, 0))
        wa, wb = self.worth_fir(e, a), self.worth_fir(e, b)
        if wa == wb:
            if fa == fb:
                ja, jb = (a & 0x1FF) >> 7, (b & 0x1FF) >> 7
                if ja == jb:
                    ja, jb = a & 0xF, b & 0xF
                return ja - jb
            return fa - fb
        return wb - wa


    # -- the steps before the jobs ---------------------------------------------------------------------------------
    def war_level(self) -> int:
        """Worst treaty state (0 none, 1 war, 2 and 3 the two harder states) towards any empire that is in contact."""
        pl = self.g.players
        level = 0
        for j in range(self.g.num_players - 1, -1, -1):
            if j != self.p and pl.u8(self.p, 0x584 + j) != 0:
                t = pl.u8(self.p, 0x627 + j)
                if t == 4 and level == 0:
                    level = 1
                elif t == 5 and level < 2:
                    level = 2
                elif t == 6 and level < 3:
                    level = 3
        return level

    def clear_queue(self, c: int) -> None:
        """Clear a colony's queue: seven times delete the first slot; a ship under construction is released (mode 5)."""
        col, sh = self.g.colonies, self.g.ships
        for _ in range(7):
            q = col.i16(c, 0x115)
            if q < -99:
                ship = -(q + 100)
                sh.w8(ship, 0x64, 5)
                sh.w16(ship, 0x65, 0xFFFF)
            for k in range(6):
                col.w16(c, 0x115 + 2 * k, col.u16(c, 0x115 + 2 * (k + 1)))
            col.w16(c, 0x115 + 12, 0xFFFF)

    def new_tech_queues(self, gained: int) -> None:
        """After a new tech (`gained` = the player's flag byte +0x323) or for colonies with an empty, housing, trade
        or repeat item, an AI at a cheating level may drop its queue and start a building it can now build: a weighted
        draw over the buildings the empire has the tech for (weights per tech and colony), plus 55 for 'nothing'."""
        g, p = self.g, self.p
        pl, col = g.players, g.colonies
        gov_class = tdiv(pl.i8(p, E.P_GOVERNMENT), 2)
        for e in reversed(self.entries):
            c = e.c
            q = col.i16(c, 0x115)
            if gained == 0 and q != -1 and q not in (-3, -2, -10):
                continue
            if q < -99 and g.ships.u8(-(q + 100), 0x64) == 4:
                return
            pop, has = col.u8(c, 0x0A), lambda b: col.u8(c, 0x136 + b) != 0   # noqa: E731
            known = lambda t: pl.u8(p, E.P_TECH + t) == 3                      # noqa: E731
            w = [0] * 50
            w[0x31] = 0x37
            if pop > 4 and known(0xA4) and not has(39):
                w[39] = pop + 25
            if pop > 4 and known(0x87) and not has(29):
                w[29] = pop + 20
            if known(0xB2) and not has(43):
                w[43] = 20
            if known(0x57) and not has(21):
                w[21] = 20
            if known(0x16) and not has(7):
                w[7] = 35
            if known(0x9C) and not has(36):
                w[36] = 20
            if known(0x31) and not has(12):
                w[12] = 10
            if known(0x9A) and not has(34):
                w[34] = 7
            if pop > 4 and known(0x98) and not has(33):
                w[33] = pop + 15
            if pop > 4 and pl.u8(p, 0x59D) == 0:
                if known(0x9B) and not has(35):
                    w[35] = 20
                if known(0x88) and not has(30):
                    w[30] = 10
            if gov_class != 3:
                if gov_class in (0, 1):
                    if known(0x67) and not has(22) and not has(2):
                        w[22] = 37
                    if known(0x0E) and not has(2) and not has(22):
                        w[2] = 10
                if pop > 2 and known(0x56) and not has(20):
                    w[20] = pop + 25
                if pop > 2 and known(0x8D) and not has(31):
                    w[31] = pop + 10
            if known(0x3D) and not has(15):
                w[15] = 30
            if col.i16(c, 8) > 4 and e.flag == 0:
                root = E.int_sqrt(col.i16(c, 8)) + 8
                if known(0x32) and not has(13):
                    w[13] = root
                if known(0x13) and not has(5):
                    w[5] = root
                if known(0x8E) and not has(32):
                    w[32] = 10
            if known(0x83) and not has(25):
                grav = g.planets.u8(g.planet_of(c), 6)
                if grav == 0:
                    if pl.u8(p, E.P_LOW_G) == 0:
                        w[25] = 10
                elif grav == 1:
                    if pl.u8(p, E.P_LOW_G) != 0:
                        w[25] = 10
                elif grav == 2 and pl.u8(p, E.P_HIGH_G) == 0:
                    w[25] = 20
            pick = E.weighted_choice(g, w)
            if 0 <= pick < 0x31:
                self.clear_queue(c)
                col.w16(c, 0x115, pick)

    def freighter_cheat(self) -> None:
        """Short of freighters (or food): above Tutor level a draw of 1 in 50 (more with the shortage) adds 5 freighters;
        an empire without any gets 5."""
        g, p = self.g, self.p
        pl = g.players
        if pl.i16(p, 0x38) < 0 or pl.i16(p, 0xB0) < 0:
            if (g.rng.rnd(50) <= 1 - g.difficulty * pl.i16(p, 0x38)) if self.freighter_hint is None \
                    else self.freighter_hint:
                pl.w16(p, 0x36, pl.u16(p, 0x36) + 5)
            elif pl.u16(p, 0x36) == 0 and g.difficulty != 0:
                pl.w16(p, 0x36, 5)


    # -- buying ------------------------------------------------------------------------------------------------
    def treasury(self) -> int:
        v = self.g.players.u32(self.p, 0x32)
        return v - (1 << 32) if v >> 31 else v

    def cost_to_buy(self, c: int) -> int:
        """BC to buy the rest of the first queue item: 2 per missing point down to half the
        cost, 5 per point from half to a tenth, 10 per point below a tenth; 0 for the empty / housing / trade codes."""
        col = self.g.colonies
        q = col.i16(c, 0x115)
        if not (q >= 0 or q <= -39 or -36 <= q <= -4):
            return 0
        cost = E.s16(E.product_cost(self.g, c, q))
        prog = col.i16(c, 0x125)
        half, tenth = tdiv(cost, 2), tdiv(cost, 10)
        if prog >= cost:
            return 0
        r1, r2, r3 = BUY_RATES
        if prog >= half:
            return (cost - prog) * r1
        total = (cost - half) * r1
        if prog < tenth:
            return total + (half - tenth) * r2 + (tenth - prog) * r3
        return total + (half - prog) * r2

    def turns_to_produce(self, c: int) -> int:
        """Turns until the current item is finished."""
        col = self.g.colonies
        cost = E.s16(E.product_cost(self.g, c, col.i16(c, 0x115)))
        prog = col.i16(c, 0x125)
        if cost <= prog:
            return 1
        net = s16(col.i16(c, 0xE9) - col.u8(c, 0xF0))
        if net < 1:
            return -1
        n = s16(tdiv(cost - prog + net - 1, net))
        return 1 if n < 1 else n

    def buy_outright(self, flags: dict | None = None) -> None:
        """While some colony's first item can be bought without the treasury falling below a
        reserve (3/4 of it, 50..1500; priority colonies `flags` ignore the reserve), pick one at random weighted by
        1 + 1000 x (turns / cost)^2 among the best quarter and buy it: the treasury pays, the colony gets the missing
        cost as carry for the step. `flags` (colony -> priority) comes from the AI's data pass, not modelled."""
        g, p = self.g, self.p
        pl, col = g.players, g.colonies
        flags = flags or {}
        upkeep = pl.i16(p, 0xB4)
        reserve = tdiv(self.treasury() * 3, 4)
        reserve = 0x32 if reserve < 0x32 else 0x5DC if reserve > 0x5DC else reserve
        while True:
            treasury = self.treasury()
            w = [0] * g.num_colonies
            any_flag = False
            best_plain = best_flag = 0
            for c in range(g.num_colonies - 1, -1, -1):
                if col.i8(c, 0) != p or col.u16(c, 0x12C) != 0 or E.blockaded(g, c) or col.u16(c, 0x115) >= 0xFFFD:
                    continue
                cost = self.cost_to_buy(c)
                if cost <= 0 or not (cost + upkeep < treasury):
                    continue
                if not (flags.get(c, 0) or reserve <= treasury - cost - upkeep):
                    continue
                n = self.turns_to_produce(c)
                n = 50 if n < 0 or n > 50 else n
                v = min(n * n * 1000 // (cost * cost) + 1, 0xFFFF)
                w[c] = v
                if flags.get(c, 0):
                    any_flag = True
                    best_flag = max(best_flag, v)
                else:
                    best_plain = max(best_plain, v)
            if best_plain or best_flag:
                for c in range(g.num_colonies - 1, -1, -1):
                    if w[c]:
                        if not any_flag:
                            if (w[c] << 2) < best_plain * 3:
                                w[c] = 0
                        elif not flags.get(c, 0) or (w[c] << 2) < best_flag * 3:
                            w[c] = 0
            pick = E.weighted_choice(g, w)
            if pick == -1:
                return
            treasury -= self.cost_to_buy(pick)
            pl.data[pl.off(p, 0x32):pl.off(p, 0x32) + 4] = (treasury & 0xFFFFFFFF).to_bytes(4, "little")
            cost = E.s16(E.product_cost(g, pick, col.i16(pick, 0x115)))
            col.w16(pick, 0x12C, cost - col.i16(pick, 0x125))

    def before_jobs(self) -> None:
        """The steps of one empire's turn that come before the job assignment and are modelled: the new-tech queue
        clearing (above Tutor level, not at the harder war levels) and the freighter top-up. Not modelled: the ship
        design refresh of queued ships, the ship upgrade cheat, buying items outright."""
        g = self.g
        if g.difficulty >= 1 and self.war_level() < 3:
            self.new_tech_queues(g.players.u8(self.p, 0x323))
        self.freighter_cheat()
        self.buy_outright(self.priority)

    # -- the job steps -------------------------------------------------------------------------------------------
    def min_max_ri(self, e: Entry) -> None:
        """Research minus industry of the first unassigned and the last pop."""
        g, c = self.g, e.c
        if e.first < e.end:
            f, l = self.word(c, e.first), self.word(c, e.end - 1)
            e.hi = s16(prod_kind(g, c, f, 2) - prod_kind(g, c, f, 1))
            e.lo = s16(prod_kind(g, c, l, 2) - prod_kind(g, c, l, 1))
        else:
            e.hi, e.lo = -0x7FFF, 0x7FFF

    def required(self, e: Entry) -> None:
        """Count the fixed pops (kinds 8 and 9), free the rest, put the fixed first."""
        g, c = self.g, e.c
        n = g.colonies.u8(c, 0x0A)
        owner = g.colonies.i8(c, 0)
        fallback = g.players.u8(owner, 0x59D)
        e.fixed = e.farm_fixed = e.work_fixed = 0
        counted = 0
        for k in range(n - 1, -1, -1):
            w = self.word(c, k)
            clear = True
            if (w & 0xF) in (8, 9):
                e.fixed += 1
                job = (w & 0x1FF) >> 7
                clear = False
                if job == 0:
                    e.farm_fixed += 1
                elif job < 2:
                    e.work_fixed += 1
                elif job == 2 and fallback:
                    clear = True
            if clear:
                w &= ~WORKING
                self.set_word(c, k, w)
            if (w & 0xF) < 8 and g.players.u8(w & 0xF, 0x8B6) == 0 and (
                    not (w & FLAGGED) or 1 < g.colonies.u8(c, 0x12F) < 4):
                counted += 1
        if counted * 2 < n and g.players.u8(owner, 0x8B1) != 0 and g.players.i16(owner, 0xB0) >= 0:
            e.flag = 1
        self.sort_colony = c
        self.sort_pops(c, 0, n, self.cmp_fixed)
        e.first, e.end, e.limit = e.fixed, n, n

    def do_blockaded(self, e: Entry) -> None:
        """Jobs for a blockaded colony: it has to feed itself."""
        g, c = self.g, e.c
        col = g.colonies
        self.required(e)
        n = col.u8(c, 0x0A)
        self.sort_colony = c
        self.sort_pops(c, e.fixed, n - e.fixed, self.cmp_fi)
        if col.u8(c, 0xDD) == 0:
            job = 2 if E.research_stopped(g, c) else 1
            while e.first < e.end:
                self.set_job(c, e.first, job)
                e.first += 1
        else:
            while True:
                self.recalc(c)
                if e.end <= e.first:
                    break
                upkeep = sum(col.u8(c, o) for o in (0xFF, 0xFC, 0xFD, 0xFE))
                if col.i16(c, 0xE7) * 2 < upkeep:
                    if e.farm_fixed < col.u8(c, 0xE0):
                        self.set_job(c, e.first, 0)
                        e.farm_fixed += 1
                        e.first += 1
                else:
                    e.end -= 1
                    self.set_job(c, e.end, 1)
        self.recalc(c)

    def do_unblockaded(self, e: Entry) -> None:
        """Jobs for a colony that can trade food."""
        g, c = self.g, e.c
        col = g.colonies
        n = col.u8(c, 0x0A)
        want = (n + 4) // 5
        self.required(e)
        self.sort_colony = c
        self.sort_pops(c, e.fixed, n - e.fixed, self.cmp_fri)
        if E.research_stopped(g, c):
            want = 0
        while True:
            self.recalc(c)
            if not (e.first < e.limit and (e.work_fixed < want or col.i16(c, 0xE9) * 2 < sum(
                    col.u8(c, o) for o in (0x101, 0x100, 0x102, 0x103)))):
                break
            e.limit -= 1
            self.set_job(c, e.limit, 1)
            e.work_fixed += 1
        e.end = e.limit
        e.poll = col.u8(c, 8)
        self.sort_pops(c, e.fixed, e.end - e.first, self.cmp_ri)
        self.min_max_ri(e)

    def research_industry(self) -> None:
        """Balance research and industry of the empire: move pops between research and industry until the empire's ratio of
        research to industry fits."""
        g, p = self.g, self.p
        pl = g.players
        a, b = 10, 18                       # industry factor, research factor
        net = pl.i16(p, 0xB2)
        if net < 0:
            b += E.int_sqrt(-net)
        if pl.u8(p, 0x59D):
            a = 0
        elif pl.u8(p, 0x28) == 3:
            a = 12
        elif pl.u8(p, 0x28) == 4:
            b += 2
        self.player_calculations()
        un = self.unblockaded
        while True:
            research = pl.i16(p, 0xAC)
            industry = pl.i16(p, 0xAA)
            if (research * b) & 0xFFFFFFFF < (industry * a) & 0xFFFFFFFF:      # more research wanted
                best, v = None, -0x7FFF
                for e in reversed(un):
                    if v < e.hi:
                        best, v = e, e.hi
                if best is None:
                    return
                self.set_job(best.c, best.first, 2)
                best.first += 1
            else:                                                              # more industry wanted
                best, v = None, 0x7FFF
                for e in reversed(un):
                    if e.lo < v:
                        best, v = e, e.lo
                if best is None:
                    return
                best.end -= 1
                self.set_job(best.c, best.end, 1)
            self.min_max_ri(best)
            self.colony_calculation(best.c)

    def first_to_farmer(self, e: Entry) -> None:
        """Make the first unassigned pop a farmer and refresh the entry's worth value."""
        g, c = self.g, e.c
        col = g.colonies
        poll_before = col.i16(c, 8)
        self.set_job(c, e.first, 0)
        e.first += 1
        e.farm_fixed += 1
        self.recalc(c)
        if col.i16(c, 8) < poll_before:
            self.sort_colony, self.sort_entry = c, e
            self.sort_pops(c, e.first, e.end - e.first, self.cmp_fir)
        if e.farm_fixed < col.u8(c, 0xE0) and e.first < col.u8(c, 0x0A):
            e.hi = self.worth_fir(e, self.word(c, e.first))
        else:
            e.hi = -0x7FFF

    def farmers(self) -> bool:
        """Extra farmers on unblockaded colonies while food is short; returns the 'short of freighters' flag that drew the random top-up."""
        g, p = self.g, self.p
        pl, col = g.players, g.colonies
        short = False
        done = False
        cand: list[Entry] = []
        if self.unblockaded:
            for e in reversed(self.unblockaded):
                c = e.c
                e.first, e.end = e.fixed, e.limit
                if e.first < e.end and e.farm_fixed < col.u8(c, 0xE0) and col.u8(c, 0xDD) > 0:
                    self.sort_colony, self.sort_entry = c, e
                    self.sort_pops(c, e.first, e.end - e.first, self.cmp_fir)
                    e.hi = self.worth_fir(e, self.word(c, e.first))
                    cand.append(e)
            self.post_production()
            while (pl.i16(p, 0xB0) < 0 or pl.i16(p, 0x38) < 0) and cand and not done:
                if pl.i16(p, 0x38) > 0:
                    best = 0
                    for i in range(len(cand) - 1, 0, -1):
                        if cand[best].hi < cand[i].hi:
                            best = i
                else:
                    short = True
                    best = -1
                    for i in range(len(cand) - 1, -1, -1):
                        c = cand[i].c
                        need = sum(col.u8(c, o) for o in (0xFC, 0xFD, 0xFE, 0xFF))
                        if col.i16(c, 0xE7) * 2 < need and (best == -1 or cand[best].hi < cand[i].hi):
                            best = i
                if best == -1:
                    done = True
                    continue
                e = cand[best]
                self.first_to_farmer(e)
                self.colony_calculation(e.c)
                if e.first >= e.end or e.farm_fixed >= col.u8(e.c, 0xE0):
                    del cand[best]
        if short and g.rng.rnd(10) <= g.difficulty:
            pl.w16(p, 0x36, pl.u16(p, 0x36) + 5)
        return short

    def sanity(self) -> None:
        """Workers at the end of the pop list become scientists when production goes to trade
        goods (or the colony's research would otherwise be stopped by an event)."""
        g, p = self.g, self.p
        col = g.colonies
        for e in reversed(self.unblockaded):
            c = e.c
            if not (col.u16(c, 0x115) == 0xFFFE and g.players.u8(p, 0x59D) == 0) and not E.research_stopped(g, c):
                continue
            k = e.limit - 1
            while e.fixed <= k and self.word(c, k) & JOB_MASK == 0x80:
                self.set_word(c, k, (self.word(c, k) & ~JOB_MASK) | 0x100)
                k -= 1
            self.colony_calculation(c)

    def jobs(self, building_hooks=None) -> None:
        """All job steps of the empire (the tax is already set); `building_hooks` = (empire step, per colony step) for the build choice."""
        for e in reversed(self.blockaded):
            self.do_blockaded(e)
        for e in reversed(self.unblockaded):
            self.do_unblockaded(e)
        self.research_industry()
        if building_hooks:
            building_hooks[0](self)
            for e in reversed(self.entries):
                building_hooks[1](self, e)
        self.sanity()
        if self.unblockaded:
            self.farmers()
        else:
            self.post_production()
