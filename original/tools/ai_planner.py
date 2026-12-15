r"""Model of the classic AI's empire building planner (#127): what an AI empire queues in its idle colonies each turn.

The planner runs once per AI empire after the data pass (`ai_data.py`) and the needs pass (`ai_needs.py`). It collects the
empire's colonies whose first queue item is empty / housing / trade goods (or that must drop a queued ship because of
a blockade, an enemy fleet or a money shortage), then hands out the real work in this order:

1. colonies at a star an enemy ship reaches within 9 turns (war level above 0) or conquered colonies are forced to a
   fixed list of items (first buildable of: 0x1A, 0x1B, 0x28, 8, 0x29, 0x1C, 0x18, 0x17);
2. an outpost plan: a random draw decides whether the best colonisable planet is worth an outpost base (a colony of
   the same star builds item 0x0B) or a colony ship (built at once through the ship creation routine);
3. one colony after the other (best industry worth first) gets, by a six-way weighted draw: a warship / ground item
   of the weighted nine-way draw (design slots 0..4, the hull class 5 design, items 0x28, 8, 0x29), a freighter, a spy,
   a transport, or nothing (the colony then goes to the colony building choice of `ai_buildings.py`). The sixth
   weight (a refit) is never above 0 in this version: the refit branch of the original is unreachable and not ported.

Every function mirrors one original routine (labels `ai_empire_building_planner`, `ai_spawn_ship`, `ai_make_*_design` ... in docs/re/labels.csv)
and is checked against it by `oracle/check_ai_planner.py` (whole tables and generator state). Own names throughout.
Routines the planner calls that are not part of this model are hooks (`Hooks`): the colonisable-planet search, the
hull class 5 design (the verified design routine of ship_design_ai.py) and the two economy recalculations.
"""
from __future__ import annotations

import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_buildings as B  # noqa: E402
import ai_colonies as AC  # noqa: E402
import ai_needs as N  # noqa: E402
import economy as E  # noqa: E402
import ship_design as S  # noqa: E402
import ship_design_ai as SA  # noqa: E402
from economy import s16, tdiv  # noqa: E402

Q_NOTHING_YET, Q_TRADE_PENDING = 0xFFDA, 0xFFDB          # queue words: "nothing chosen yet", "trade goods once done"
Q_FREIGHTER, Q_SPY = 0xFFF1, 0xFFF9                        # fixed-cost items (freighter group, spy)
FORCE_ITEMS = (0x1A, 0x1B, 0x28, 8, 0x29, 0x1C, 0x18, 0x17)
OUTPOST_ITEM = 0x0B
TRANSPORT_BUILDING = 0x16                                  # building that must exist before transports can be built
# player record offsets used here
P_RANGE, P_SHIP_YARD_TECH = 0x324, 0x5A0
P_DESIGN0, DESIGN_SIZE, P_DESIGN5 = 0x326, 99, 0x515
P_NAME_COUNTS = 0x578                                      # s16 per hull class: ships built (only for ship names)
P_UPKEEP, P_NET, P_TREASURY = 0xB4, 0xB2, 0x32
# tech byte offsets of the planner's gates (state 3 = known)
T_OUTPOST, T_COLONY_SHIP, T_FREIGHT, T_TRANSPORT = 0x13F, 0x140, 0x15C, 0x1D4
T_GROUND_A, T_GROUND_B, T_GROUND_C, T_BIG_A, T_BIG_B = 0x1C0, 0x132, 0x1BF, 0x1D1, 0x14E
SHIP_MODE_QUEUED, SHIP_MODE_FREE = 6, 5
# two quirks of the original the model keeps (the oracle check turns them off to show it would notice): the cost of the
# ground items is asked at the first colony of the table, and the ground item weights read the 7-byte AI record of the
# list position instead of the colony
QUIRKS = {"cost_at_colony_zero": True, "record_by_position": True}


def u16(v: int) -> int:
    return v & 0xFFFF


@dataclass
class Hooks:
    """Routines of the original the model does not port; the check supplies the same answers to both sides."""
    best_planet: Callable[[int], int] = lambda p: -1                 # best colonisable, unassigned planet (s16) or -1
    doom_design: Callable[[int, bytearray], None] = lambda p, buf: None   # fills a 99-byte design record
    colony_calc: Callable[[int], None] = lambda c: None              # recalculate one colony
    player_calcs: Callable[[int], None] = lambda p: None             # recalculate all colonies of an empire
    stats: dict = field(default_factory=dict)                        # branch counters (coverage of the checks)
    trace: list = field(default_factory=list)                        # weight arrays of every draw, in order


@dataclass
class PlannerInputs:
    """Tables of the data and needs passes plus a few globals the planner reads."""
    ai: B.AiData                       # 7-byte colony records and 6-byte (star, empire) counters
    info: N.AiInfo                     # 0x3A-byte empire infos
    nm: N.NeedsMem                     # needs table
    strengths: bytes                   # per ship: 8 x u16 strength against the empires
    enroute_human: bytes               # 10 bytes per star: a human empire's ship arrives within t turns (t = 9 last)
    planet_worth: bytes                # per empire 0x2D0 bytes: u16 worth of every planet (360 planets)
    anomaly: tuple[int, int] = (0, 0)  # (event state, star) of the space anomaly event; states 2, 4, 6 are active
    tactical_flag: int = 0             # the global that switches ship naming on (names themselves are not modelled)
    lookups: object | None = None      # ship_design.World.lookups() for the best drive and armour of a loaded design
    design_rules: object | None = None  # ship_design.Rules (the drive table)
    colony_name: bytes = bytes(16)     # name of the colony ship / transport designs (read from the game's own text table)
    transport_name: bytes = bytes(16)


@dataclass
class DesignContext:
    """Globals the AI design routine reads besides the player table: the current-player global, the speed bonus flag,
    the stardate, the difficulty, the "no design" global and the hull class names (game texts, supplied at run time)."""
    rules: object
    hull_names: list
    difficulty: int = 2
    no_design: int = 0
    current: int = 0
    speed_flag: int = 0
    stardate: int = 35000
    tactical_off: int = 0


def top_class_design_loader(g: "E.Game", ctx: DesignContext) -> Callable[[int, bytearray], None]:
    """The top hull class design loader (0x56460): the AI design routine for hull class 5 on the empire's technology, then
    the class name copied over the record's name field. Draws from the generator like the original."""
    def load(p: int, buf: bytearray) -> None:
        w = S.World(ctx.rules, bytearray(g.players.data), ctx.current, g.num_players, ctx.speed_flag, ctx.stardate)
        w.globals["tactical_off"] = ctx.tactical_off
        SA.ai_design_ship(w, g.rng, p, buf, 5, ctx.no_design, ctx.difficulty, ctx.hull_names)
        name = ctx.hull_names[5] + b"\0"
        buf[0:len(name)] = name
    return load


# --- small helpers --------------------------------------------------------------------------------------------------
def industry_worth(g: "E.Game", c: int) -> int:
    """industry + pops / 8 - upkeep byte, as the full 32-bit value (callers cut it to 16 bits)."""
    col = g.colonies
    return (col.u8(c, 0x0A) >> 3) + col.i16(c, 0xE9) - col.u8(c, 0xF0)


def cmp_worth(g: "E.Game", a: int, b: int) -> int:
    """Comparator of the planner's colony list: difference of the (16-bit) industry worths."""
    return s16(industry_worth(g, a)) - s16(industry_worth(g, b))


def can_build_large_ships(g: "E.Game", c: int) -> bool:
    col = g.colonies
    return col.u8(c, 0x15E) != 0 or col.u8(c, 0x13E) != 0 or col.u8(c, 0x15F) != 0


def squish_slot(g: "E.Game", c: int, k: int) -> None:
    """Close queue slot k: the slots behind move up, the last becomes empty; a repeat marker that lands in slot k goes too."""
    col = g.colonies
    while True:
        for j in range(k, 6):
            col.w16(c, 0x115 + 2 * j, col.u16(c, 0x115 + 2 * (j + 1)))
        col.w16(c, 0x115 + 12, 0xFFFF)
        if col.u16(c, 0x115 + 2 * k) != 0xFFF6:
            return


def delete_from_queue(g: "E.Game", c: int, k: int) -> None:
    """Remove queue slot k; a queued ship in it is released (mode 5, destination -1)."""
    col = g.colonies
    q = col.i16(c, 0x115 + 2 * k)
    if q < -99:
        s = -(q + 100)
        g.ships.w8(s, 0x64, SHIP_MODE_FREE)
        g.ships.w16(s, 0x65, 0xFFFF)
    squish_slot(g, c, k)


def create_ship(g: "E.Game", pi: PlannerInputs, p: int, slot: int, c: int) -> int:
    """Create a ship of design slot `slot` of empire p at the star of colony c; -1 when the table is full. The original
    takes the first ship slot of the same owner that is dead (mode 5) or lies beyond the ship count."""
    ships, pl = g.ships, g.players
    star = g.planets.u8(g.planet_of(c), 2)
    i = 0
    while i < E.SHIP_SLOTS:
        if ships.i8(i, 0x63) == p and (ships.u8(i, 0x64) == SHIP_MODE_FREE or g.num_ships <= i):
            break
        i += 1
    if i >= E.SHIP_SLOTS:
        return -1
    if g.num_ships <= i:
        g.num_ships = i + 1
    o = ships.off(i, 0)
    ships.data[o:o + E.SHIP_SIZE] = bytes(E.SHIP_SIZE)
    d0 = pl.off(p, P_DESIGN0 + slot * DESIGN_SIZE)
    ships.data[o:o + DESIGN_SIZE] = pl.data[d0:d0 + DESIGN_SIZE]
    ships.w8(i, 0x63, p)
    ships.w8(i, 0x5D, p)
    ships.w16(i, 0x65, star)
    ships.w8(i, 0x64, 0)
    ships.w16(i, 0x67, g.stars.u16(star, 0x0F))
    ships.w16(i, 0x69, g.stars.u16(star, 0x11))
    ships.w16(i, 0x74, 0xFFFF)
    if pi.tactical_flag:
        h = ships.u8(i, 0x10)
        pl.w16(p, P_NAME_COUNTS + 2 * h, pl.u16(p, P_NAME_COUNTS + 2 * h) + 1)
    return i


def _drive_row(pi: PlannerInputs, drive: int) -> list:
    return pi.design_rules["design.drive"][drive]


def ship_type_cost(g: "E.Game", p: int, kind: int) -> int:
    base = 500 if kind == 1 else 100 if kind in (2, 4) else 0
    return E.govt_cost_reduction(g, p, base)


def load_support_design(g: "E.Game", pi: PlannerInputs, p: int, kind: int) -> bytearray:
    """Design record of the colony ship (kind 1) or the transport (kind 2) the planner builds: hull class 0, the best
    known drive and armour (minus one above level 1), empty weapon slots; the colony ship has special 11."""
    d = bytearray(DESIGN_SIZE)
    d[0:16] = pi.colony_name if kind == 1 else pi.transport_name
    d[0x10], d[0x11], d[0x12] = 0, kind, 0
    drive = pi.lookups.drive(p)
    d[0x13] = drive
    d[0x15] = 0
    arm = pi.lookups.armour(p)
    d[0x16] = arm - 1 if arm > 1 else arm
    if kind == 1:
        d[0x17 + (0xB >> 3)] |= 1 << (0xB & 7)
        d[0x5C] = 0x2D
    else:
        d[0x5C] = 0x2F
    row = _drive_row(pi, drive)
    d[0x14] = row[25] & 0xFF
    struct.pack_into("<h", d, 0x5E, ship_type_cost(g, p, kind))
    d[0x60] = row[13 + d[0x10]] & 0xFF
    return d


# --- the planner ------------------------------------------------------------------------------------------------------
def weighted_choice(g: "E.Game", weights: list[int]) -> int:
    return E.weighted_choice(g, weights)


def plan_empire(g: "E.Game", pi: PlannerInputs, hooks: Hooks, p: int) -> None:
    """The empire building planner of one empire (`p` below 8)."""
    def hit(k: str) -> None:
        hooks.stats[k] = hooks.stats.get(k, 0) + 1

    col, pl, ships = g.colonies, g.players, g.ships
    ai, info, nm = pi.ai, pi.info, pi.nm
    kind = pl.u8(p, 0x28)
    war = N.war_level(g, p)
    treasury = pl.u32(p, P_TREASURY)
    treasury = treasury - (1 << 32) if treasury & 0x80000000 else treasury
    net = pl.i16(p, P_NET)
    upkeep = pl.u32(p, P_UPKEEP)
    upkeep = upkeep - (1 << 32) if upkeep & 0x80000000 else upkeep
    poor = treasury + net < upkeep                            # cannot pay the upkeep
    if poor or treasury < 0x5DC:
        reserve = 0
    else:
        reserve = B.isqrt(tdiv(net, 64))
    reserve = min(reserve, 10)
    if pl.u8(p, 0x816) != 0 and war == 0:
        war = int(kind == 1) + 1
    queue_trade = False

    def anomaly_here(c: int) -> bool:
        st, star = pi.anomaly
        return st in (2, 4, 6) and g.planets.u8(g.planet_of(c), 2) == star

    # -- 1. the colonies that need an item
    lst: list[int] = []
    for c in range(g.num_colonies - 1, -1, -1):
        if col.i8(c, 0) != p or col.u8(c, 6) != 0 or col.u8(c, 0x0A) == 0 or anomaly_here(c):
            continue
        if E.blockaded(g, c) or ai.rec(c)[5] != 0 or poor:
            act = False
            q0 = col.i16(c, 0x115)
            if q0 < -99:
                act = ships.u8(-(q0 + 100), 0x11) != 0
            else:
                u = q0 & 0xFFFF
                if u >= 0xFFF9:
                    if u > 0xFFFC:
                        if u == 0xFFFE:
                            queue_trade = True
                            act = True
                    else:
                        act = True
            if act:
                delete_from_queue(g, c, 0)
        u = col.u16(c, 0x115)
        if u in (0xFFFD, 0xFFFF) or u == 0xFFFE:
            if u == 0xFFFE:
                queue_trade = True
            col.w16(c, 0x115, Q_NOTHING_YET)
            lst.append(c)
    if queue_trade:
        hooks.player_calcs(p)
    if not lst:
        return
    no_ships = pl.i16(p, P_RANGE) == 0 or pl.u8(p, P_SHIP_YARD_TECH) == 0
    outposts = spies_made = freighters_made = 0
    best = s16(hooks.best_planet(p))
    want = False
    doom = bytearray(DESIGN_SIZE)
    kind2 = int(kind == 2)

    def star_of(c: int) -> int:
        return g.planets.u8(g.planet_of(c), 2)

    # -- 2. forced items against enemy fleets and for conquered colonies
    i = 0
    while i < len(lst):
        c = lst[i]
        arriving = war != 0 and pi.enroute_human[star_of(c) * 10 + 9] != 0
        if not arriving and not B.colony_is_conquered(g, c):
            i += 1
            continue
        for item in FORCE_ITEMS:
            if B.can_build(g, c, item) != 0:
                col.w16(c, 0x115, item)
                del lst[i]
                hit(f"force {item:#x}")
                break
        else:
            i += 1

    # -- 3. outpost plan
    if best != -1:
        wanted_total = nm.i32(N.A_STRENGTH + 12 * p)
        wanted_str = nm.i32(N.A_STRENGTH + 12 * p + 8)
        go = (info.s16(p, 10) == 0 or (war == 0 and wanted_total > 0) or wanted_str < 10 or reserve > 1)
        if go and pl.u8(p, T_COLONY_SHIP) == 3 and not no_ships:
            v = struct.unpack_from("<H", pi.planet_worth, p * 0x2D0 + best * 2)[0]
            if war > 0:
                v >>= 2
            extra = min(v // 2, info.s16(p, 2) * 10)
            v += extra
            base = 100 if kind2 else 200
            if base + g.rng.rnd(700) < (reserve + 0x40) * v:
                want = True
                hit("outpost plan")
    qsorted = lst
    AC.wc_qsort(qsorted, lambda a, b: cmp_worth(g, a, b), 1, True)
    if pl.u8(p, T_OUTPOST) == 3:
        idx = len(lst)
        while want:
            e = idx
            idx -= 1
            if e <= 0:
                break
            c = lst[idx]
            if E.blockaded(g, c) or s16(industry_worth(g, c)) < 13:
                continue
            if star_of(c) != g.planets.u8(best, 2):
                continue
            want = False
            if col.u8(c, 0x141) != 1:
                col.w16(c, 0x115, OUTPOST_ITEM)
                del lst[idx]
                hit("outpost base")
    if want and pl.u8(p, T_COLONY_SHIP) == 3:
        flag = 1 if kind2 and g.rng.rnd(5) == 1 else 0
        if flag >= nm.u8(N.A_COLONY_SHIPS + 3 * p):
            idx = len(lst)
            while want:
                e = idx
                idx -= 1
                if e <= 0:
                    break
                c = lst[idx]
                if E.blockaded(g, c) or s16(industry_worth(g, c)) < 0x14:
                    continue
                if g.rng.rnd(100) > info.s16(p, 2) + 0x32:
                    pl.data[pl.off(p, P_DESIGN5):pl.off(p, P_DESIGN5) + DESIGN_SIZE] = load_support_design(g, pi, p, 1)
                    s = create_ship(g, pi, p, 5, c)
                    if s == -1:
                        no_ships = True
                        hit("colony ship failed")
                    else:
                        ships.w8(s, 0x64, SHIP_MODE_QUEUED)
                        col.w16(c, 0x115, -(s + 100))
                        del lst[idx]
                        hit("colony ship")
                    want = False

    # -- 4. the main loop: one colony after the other
    freight_wanted = N.A_WANTED_FREIGHT + p
    spies_wanted = N.A_SPIES + 1 + 2 * p
    transports_wanted = N.A_TRANSPORTS + 1 + 2 * p
    total_a, wanted_a = N.A_STRENGTH + 12 * p, N.A_STRENGTH + 12 * p + 8
    hull_wanted = N.A_SHIP + 0x38 * p + 0x24
    w2 = war * 2
    while lst:
        n = len(lst)
        idx = n - 1
        c = lst[idx]
        rec_c = ai.rec(c)[5]
        rec_i = ai.rec(idx if QUIRKS["record_by_position"] else c)[5]     # the original reads the record of the list POSITION here
        if not (treasury + net >= upkeep or net >= 0 or s16(col.i16(c, 0xE9)) <= col.u8(c, 0xF0)):
            col.w16(c, 0x115, Q_TRADE_PENDING)
            hit("trade goods")
            del lst[idx]
            hooks.colony_calc(c)
            continue
        weights = [0] * 6
        if nm.i32(wanted_a) > 0 and pl.i16(p, P_RANGE) != 0 and pl.u8(p, P_SHIP_YARD_TECH) != 0 and not no_ships:
            weights[0] = _idiv(nm.i32(wanted_a) * 1000, nm.i32(total_a) + nm.i32(wanted_a))
            if war > 0:
                weights[0] = (weights[0] << 1) & 0xFFFFFFFF
        if rec_c == 0 and nm.u8(freight_wanted) != 0 and freighters_made < 2 and pl.u8(p, T_FREIGHT) == 3:
            weights[1] = (nm.u8(freight_wanted) + 5) * 100 - freighters_made * 200
            if war > 0:
                weights[1] //= war * war
        if rec_c == 0 and nm.u8(spies_wanted) != 0 and spies_made < 8:
            weights[3] = (nm.u8(spies_wanted) + 10) * 100 - spies_made * 100
            if war > 0:
                weights[3] //= war * war
        if rec_c == 0 and nm.u8(transports_wanted) != 0 and pl.u8(p, T_TRANSPORT) == 3 and not no_ships:
            weights[4] = (nm.u8(transports_wanted) + 5) * 100
            if war > 0:
                weights[4] = (weights[4] * 3) >> 1
        weights[5] = 0x14D if war == 0 else 0x15E - 100 * war
        n_before = n
        while len(lst) == n_before:
            hooks.trace.append(("six", list(weights)))
            ch = E.weighted_choice(g, weights)
            hit(f"draw {ch}")
            if ch in (-1, 5):
                lst.pop()
            elif ch == 0:
                no_ships = _build_ship_item(g, pi, hooks, p, lst, c, idx, war, reserve, rec_c, rec_i, doom, weights, no_ships)
            elif ch == 1:
                if not E.blockaded(g, c) and s16(industry_worth(g, c)) > 11:
                    col.w16(c, 0x115, Q_FREIGHTER)
                    del lst[idx]
                    freighters_made += 1
                    nm.m[freight_wanted - N.BASE] = (nm.u8(freight_wanted) - 1) & 0xFF
                else:
                    weights[1] = 0
            elif ch == 3:
                if not E.blockaded(g, c) and s16(industry_worth(g, c)) > 14:
                    col.w16(c, 0x115, Q_SPY)
                    del lst[idx]
                    nm.m[spies_wanted - N.BASE] = (nm.u8(spies_wanted) - 1) & 0xFF
                else:
                    weights[3] = 0
            elif ch == 4:
                if not E.blockaded(g, c) and s16(industry_worth(g, c)) > 13:
                    if col.u8(c, 0x14C) == 0:
                        col.w16(c, 0x115, TRANSPORT_BUILDING)
                        del lst[idx]
                        nm.m[transports_wanted - N.BASE] = (nm.u8(transports_wanted) - 1) & 0xFF
                    else:
                        pl.data[pl.off(p, P_DESIGN5):pl.off(p, P_DESIGN5) + DESIGN_SIZE] = load_support_design(g, pi, p, 2)
                        s = create_ship(g, pi, p, 5, c)
                        if s == -1:
                            no_ships = True
                            weights[4] = 0
                            hit("transport failed")
                        else:
                            hit("transport ship")
                            ships.w8(s, 0x64, SHIP_MODE_QUEUED)
                            col.w16(c, 0x115, -(s + 100))
                            del lst[idx]
                            nm.m[transports_wanted - N.BASE] = (nm.u8(transports_wanted) - 1) & 0xFF
                else:
                    weights[4] = 0
            else:                                            # 2 (refit, weight always 0) cannot be drawn
                raise AssertionError(f"planner draw {ch}")


def _idiv(a: int, b: int) -> int:
    return tdiv(a, b)


def _build_ship_item(g, pi, hooks, p, lst, c, idx, war, reserve, rec_c, rec_i, doom, weights, no_ships) -> bool:
    """Case 0 of the main loop: the nine-way weighted draw of a warship design (slots 0..4, the hull class 5 design) or a
    ground item (0x28, 8, 0x29); returns the new `no_ships` flag and updates weights[0] on a failed ship creation."""
    col, pl, ships = g.colonies, g.players, g.ships
    ai, nm = pi.ai, pi.nm
    star = g.planets.u8(g.planet_of(c), 2)
    cnt = ai.counts(star, p)
    s0, s1, s2 = cnt[0], cnt[1], cnt[2]
    v = s16(industry_worth(g, c))
    net, treasury = pl.i16(p, P_NET), pl.u32(p, P_TREASURY)
    treasury_s = treasury - (1 << 32) if treasury & 0x80000000 else treasury
    if net > 5 and treasury_s > 0x32:
        v += B.isqrt(net) + B.isqrt(B.isqrt(treasury_s))
    f_28 = f_8 = f_29 = False
    w = [0] * 9
    w2 = 2 * war

    def cost(slot: int) -> int:
        return pl.i16(p, P_DESIGN0 + slot * DESIGN_SIZE + 0x5E)

    def prod_cost(item: int) -> int:
        # the original asks for the cost at the FIRST colony of the table (its buildings and its owner's government),
        # not at the colony being planned
        return s16(E.product_cost(g, 0 if QUIRKS["cost_at_colony_zero"] else c, item))

    def bonus() -> int:
        d = pl.i16(p, 0x3C) - pl.i16(p, 0x3A)
        return 2 * d if pl.i16(p, 0x3A) < pl.i16(p, 0x3C) else 0

    if cost(0) <= (w2 + 0x1E) * v:
        w[0] = 2
        if cost(1) <= (w2 + 0x21) * v:
            w[1], w[0] = 16, 1
            if col.u8(c, 0x15F) == 0:
                if pl.u8(p, T_GROUND_A) == 3 and prod_cost(0x29) <= (w2 + 0x1F) * v:
                    w[8] = u16(2 * s0 + 8 + 4 * s1 + 8 * s2 + 8 * rec_i)
                    f_29 = True
                    w[8] = u16(w[8] + bonus())
                if col.u8(c, 0x13E) == 0:
                    if pl.u8(p, T_GROUND_B) == 3 and prod_cost(8) <= (w2 + 0x21) * v:
                        w[7] = u16(3 * s0 + 10 + 5 * s1 + 10 * s2 + 10 * rec_i)
                        f_8 = True
                        w[7] = u16(w[7] + bonus())
                    if col.u8(c, 0x15E) == 0 and pl.u8(p, T_GROUND_C) == 3 and prod_cost(0x28) <= (w2 + 0x23) * v:
                        w[6] = u16(4 * s0 + 0xC + 6 * s1 + 10 * s2 + 10 * rec_i)
                        f_28 = True
                        w[6] = u16(w[6] + bonus())
    if not can_build_large_ships(g, c):
        if f_28:
            w[6] = u16(w[6] + rec_c * 7 + 2)
        if f_8:
            w[7] = u16(w[7] + rec_c * 6 + 2)
        if f_29:
            w[8] = u16(w[8] + rec_c * 5 + 2)
    else:
        hull = nm.i32(N.A_SHIP + 0x38 * p + 0x24)
        if hull >= 2 and (w2 + 0x2D) * v >= cost(2):
            w[2] = 0x20
            w[1] //= 5
            if hull >= 3 and (w2 + 0x37) * v >= cost(3):
                w[3] = 0x40
                w[2] = 5
                if pl.u8(p, T_BIG_A) == 3 and hull >= 4 and cost(4) <= (w2 + 0x30) * v:
                    w[4] = 100
                if pl.u8(p, T_BIG_B) == 3 and hull >= 5:
                    if struct.unpack_from("<h", doom, 0x5E)[0] == 0:
                        hooks.doom_design(p, doom)
                    if struct.unpack_from("<h", doom, 0x5E)[0] <= (w2 + 0x30) * v:
                        w[5] = 0x96
    if nm.i32(N.A_STRENGTH + 12 * p) != 0 and g.rng.rnd(5) == 1:
        w[0] = 0
    hooks.trace.append(("nine", list(w)))
    ch = s16(E.weighted_choice(g, w))
    hooks.stats[f"item draw {ch}"] = hooks.stats.get(f"item draw {ch}", 0) + 1
    wanted = N.A_STRENGTH + 12 * p + 8

    def done_ship(s: int) -> None:
        ships.w8(s, 0x64, SHIP_MODE_QUEUED)
        col.w16(c, 0x115, -(s + 100))
        del lst[idx]

    if ch == -1:
        weights[0] = 0
    elif 0 <= ch <= 5:
        if ch == 5:
            d0 = pl.off(p, P_DESIGN5)
            pl.data[d0:d0 + DESIGN_SIZE] = doom
        s = create_ship(g, pi, p, ch, c)
        if s == -1:
            no_ships = True
            weights[0] = 0
        else:
            done_ship(s)
            nm.w32(wanted, nm.i32(wanted) - s16(N.mean_ship_strength(g, pi.info, pi.strengths, s)))
    elif ch in (6, 7, 8):
        item, sub = {6: (0x28, s0 + s1 + 2 * s2), 7: (8, s0 + 2 * s1 + 3 * s2), 8: (0x29, s0 + 4 * s1 + 6 * s2)}[ch]
        col.w16(c, 0x115, item)
        del lst[idx]
        nm.w32(wanted, nm.i32(wanted) - sub)
    return no_ships


# --- the design refresh and the ship upgrade cheat ---------------------------------------------------------------------
UPGRADE_STARDATE = 0x88DB                    # the cheat works only after this stardate
UPGRADE_BASE = (2, 10, 35, 50, 115)          # by difficulty, added to the desirability of the best refit candidate
REFIT_HEADER, REFIT_ENTRY, REFIT_SIZE = 2, 6, 0xBBA   # list per empire: s16 count, then (s16 ship, s32 desirability)


def refresh_queued_designs(g: "E.Game", hooks: Hooks, p: int, own_colonies: list[int]) -> None:
    """Warships (kind 0) at the head of a colony's queue take the empire's current design of their hull class (the
    hull class 5 takes a fresh hull class 5 design, loaded again while its cost field is 0)."""
    col, ships, pl = g.colonies, g.ships, g.players
    buf = bytearray(DESIGN_SIZE)
    for c in reversed(own_colonies):
        q = col.i16(c, 0x115)
        if q > -100:
            continue
        s = -(q + 100)
        if ships.u8(s, 0x11) != 0:
            continue
        hull = ships.u8(s, 0x10)
        if hull < 5:
            d0 = pl.off(p, P_DESIGN0 + hull * DESIGN_SIZE)
            src = bytes(pl.data[d0:d0 + DESIGN_SIZE])
        else:
            if struct.unpack_from("<h", buf, 0x5E)[0] == 0:
                hooks.doom_design(p, buf)
            src = bytes(buf)
        o = ships.off(s, 0)
        ships.data[o:o + DESIGN_SIZE] = src


def upgrade_cheat(g: "E.Game", pi: PlannerInputs, hooks: Hooks, p: int, refit: bytearray, stardate: int,
                  difficulty: int, population_total: int | None = None) -> None:
    """Late in the game an AI empire with at least two colonies may refit ships in orbit to the newest designs for
    free: a draw against the best candidate's desirability (list sorted, best last) and one against its population."""
    n = struct.unpack_from("<h", refit, 0)[0]
    if stardate <= UPGRADE_STARDATE or n == 0:
        return
    pl, ships = g.players, g.ships
    last = struct.unpack_from("<i", refit, REFIT_HEADER + REFIT_ENTRY * (n - 1) + 2)[0]
    limit = (2 * (UPGRADE_BASE[difficulty] + last)) & 0xFFFFFFFF
    flag = int(g.rng.rnd(900) <= limit)
    if pi.info.s16(p, 0) < 2 or g.rng.rnd(pl.i16(p, 0xA6)) <= 8:
        flag = 0
    k = n
    while k != 0 and flag != 0:
        k -= 1
        base = REFIT_HEADER + REFIT_ENTRY * k
        s = struct.unpack_from("<h", refit, base)[0]
        star = ships.i16(s, 0x65)
        if pi.enroute_human[star * 10 + 3] != 0:
            continue
        if g.stars.u8(star, 0x38) & ~(1 << p) & 0xFFFFFFFF != 0:
            continue
        hull = ships.u8(s, 0x10)
        o = ships.off(s, 0)
        if hull < 5:
            d0 = pl.off(p, P_DESIGN0 + hull * DESIGN_SIZE)
            ships.data[o:o + DESIGN_SIZE] = pl.data[d0:d0 + DESIGN_SIZE]
        else:
            buf = bytearray(DESIGN_SIZE)
            hooks.doom_design(p, buf)
            ships.data[o:o + DESIGN_SIZE] = buf
        count = struct.unpack_from("<h", refit, 0)[0] - 1
        struct.pack_into("<h", refit, 0, count)
        flag -= 1
        length = (count - k) * REFIT_ENTRY
        if length > 0:
            refit[base:base + length] = refit[base + REFIT_ENTRY:base + REFIT_ENTRY + length]
