#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The ship actions of the tactical battle with AUTO (issue #187, docs/re/tactical-ai.md): firing, damage, turn start,
speed and bonuses, point defence, lasting damage, on the memory image of the tactical model.

The rules of a shot, of damage and of point defence were modelled and oracle-checked routine by routine in the combat
model (`combat.py`, docs/re/combat.md) on its own small tables. `MemBattle` binds that model to the memory image of a
captured battle (`tactical_model.Mem`): the ship, stack, player and leader tables are views of the image, the globals
the model keeps as attributes are words of the image, and the hooks the combat model leaves to its caller are wired to
the tactical model (geometry, ranges, expected damage) or to the routines below. Every routine is then compared with the
original call by call by `oracle/tactical_check.py`. Only own names; no game data is stored here.
"""
from __future__ import annotations

import struct

import combat as C
import combat_callees as CC
import combat_rules
import ground
from tactical_model import DATA_DELTA, G_RNG, Mem, s16, s32, tdiv

G_PLAYERS, G_LEADERS = 0x18FF98, 0x18B0DC
_RULES: dict = {}


def rules(path=None):
    """The combat rule tables (data/rules/<set>/combat.rules), read once."""
    key = str(path)
    if key not in _RULES:
        _RULES[key] = combat_rules.read_rules(path) if path else combat_rules.read_rules()
    return _RULES[key]


class MemRng:
    """The combat model's generator on the image's random state (0x1b1e34)."""

    def __init__(self, t) -> None:
        """The generator of the battle as the combat model's RNG."""
        self.t = t

    def rnd(self, n: int) -> int:
        return self.t.rnd(n)

    @property
    def state(self) -> int:
        return self.t.m.g32(G_RNG)


class _Records:
    """Record views at base + i * size of the image (any index: the original reads outside its tables, too)."""

    def __init__(self, m: Mem, cls, ptr_va: int, size: int, n) -> None:
        """A table in the battle memory seen as records of the combat model."""
        self.m, self.cls, self.ptr, self.size, self.n = m, cls, ptr_va, size, n

    def __getitem__(self, i: int):
        return self.cls(self.m.b, self.m.g32(self.ptr) + s16(i) * self.size)

    def __len__(self) -> int:
        return self.n() if callable(self.n) else self.n

    def __iter__(self):
        return (self[i] for i in range(len(self)))


class _Globals(dict):
    """`Battle.extra` on the image: address (Ghidra VA) -> (size, value)."""

    def __init__(self, m: Mem) -> None:
        """The combat model's extra globals, read and written in battle memory."""
        super().__init__()
        self.m = m

    def __setitem__(self, va: int, sv: tuple[int, int]) -> None:
        size, v = sv
        a = va + DATA_DELTA
        {1: self.m.w8, 2: self.m.w16, 4: self.m.w32}[size](a, v)

    def __getitem__(self, va: int) -> tuple[int, int]:
        return 2, self.m.u16(va + DATA_DELTA)

    def get(self, va: int, default=None) -> tuple[int, int]:
        return self[va]


def _word(va: int, signed: bool = True, size: int = 2):
    """A property that lives at a global address of the battle memory (or locally without memory)."""
    def get(self):
        if self._m is None:
            return self.__dict__.get(f'_w{va}', 0)
        v = {1: self._m.g8, 2: self._m.g16, 4: self._m.g32}[size](va)
        return v if signed or size != 2 else v & 0xFFFF

    def put(self, v):
        if self._m is None:
            self.__dict__[f'_w{va}'] = v
            return
        {1: self._m.p8, 2: self._m.p16, 4: lambda a, x: self._m.w32(a + DATA_DELTA, x)}[size](va, v)
    return property(get, put)


class MemBattle(C.Battle):
    """The combat model on the image of a tactical battle (see the module text)."""

    count = _word(0x1918C0)
    nebula = _word(0x1918CA)
    attacker_player = _word(0x1918AC)
    defender_player = _word(0x19188E)
    colony_slot = _word(0x191878)
    cur_x = _word(0x1918F0)
    cur_y = _word(0x1918F2)
    combat_init = _word(0x175853, signed=False)
    stardate = _word(0x18AFD8, size=4)
    num_stars = _word(0x19199A)
    ship_damage_mode = _word(0x191CB4, size=1)

    def __init__(self, t, rules_path=None) -> None:
        """The auto-resolve model's Battle, working on the tactical memory image."""
        self._m = None
        import copy
        base, ground_rules, armour = rules(rules_path)
        super().__init__(1, copy.copy(base), MemRng(t), n_missiles=1, n_players=1, n_leaders=1)
        m = self._m = t.m
        self.t = t
        self.ground_rules, self.armour_bonus = ground_rules, list(armour)
        self.rules.hit_radius = [m.g16(0x175881 + 2 * k) for k in range(9)]
        self.ships = _Records(m, C.Ship, 0x18A864, C.SHIP_REC, lambda: m.count())
        self.missiles = _Records(m, C.Missile, 0x18AB14, C.MISSILE_REC, 300)
        self.players = _Records(m, C.Player, G_PLAYERS, C.PLAYER_REC, 8)
        self.leaders = _Records(m, C.Leader, G_LEADERS, C.LEADER_REC, 67)
        self.extra = _Globals(m)
        self.ordnance = C._Array(m.b, 0x191224 + DATA_DELTA, 'h', 16, 2)
        self.fighter_bomb_weapon = C._Array(m.b, 0x191242 + DATA_DELTA, 'h', 9, 2)
        self.fighter_beam_weapon = C._Array(m.b, 0x191254 + DATA_DELTA, 'h', 9, 2)
        tables = CC.TechTables.read(lambda va: m.u16(va + DATA_DELTA), lambda va: m.g8(va))
        self.tech = CC.TechLookups(tables, _PlayerBytes(m))
        self._wire(t)

    # tables behind pointers that some routines index as flat buffers
    @property
    def player_buf(self):
        return _Flat(self._m, G_PLAYERS)

    @player_buf.setter
    def player_buf(self, _v) -> None:
        pass

    @property
    def missile_buf(self):
        return _Flat(self._m, 0x18AB14)

    @missile_buf.setter
    def missile_buf(self, _v) -> None:
        pass

    @property
    def leader_buf(self):
        return _Flat(self._m, G_LEADERS)

    @leader_buf.setter
    def leader_buf(self, _v) -> None:
        pass

    def _wire(self, t) -> None:
        """The hooks of the combat model: the tactical model's routines, this class's own ones, or (not modelled yet)
        the original routine through `t._orig` (checks only)."""
        for own in ('destroy_ship', 'retarget_missiles_at'):     # the class's own routines replace the stand-ins
            self.__dict__.pop(own, None)
        self.officer_level = self.officer_level_real
        self.best_drive, self.best_computer, self.best_armour = self.tech.drive, self.tech.computer, self.tech.armour
        self.range_to_ship = t.range_to_ship
        self.range_to_missile = t.range_to_stack
        self.bearing = t.bearing
        self.bearing_xy = t.bearing_xy
        self.facing16 = t.facing16
        self.center_offsets = t.center_offsets
        self.range_to_xy = t.range_to_xy
        self.expected_damage = t.expected_slot_damage
        self.chase_time = t.move_cost
        self.planet_defences = t.colony_defences
        self.planet_damage = self.planet_damage_real
        self.final_fire = self.final_fire_real
        self.kill_missile = self.kill_missile_real
        self.retarget_missile = self.retarget_real
        self.beam_weapon = self.beam_fire
        self.fire_bomb = lambda i, t, k: self.planet_salvo(i, k)   # 0x3a6ca (ship, slot)
        self.fire_at = self.fire_ship
        self.rules.explosion_front = [[s16(self._m.u16(0xAB756 + 0x6000 + 2 * (25 * k + f) + DATA_DELTA)) for f in range(25)]
                                      for k in range(5)]
        self.being_captured = t.being_captured
        self.sphere_effect = lambda a, x, y, kind, shots: self.sphere_fx(a, x, y, kind, shots)
        self.retreat_ship = self.retreat_ship_real
        self.set_capturing = self.set_capturing_real
        self.pre_weapon_specials = self.pre_weapon_specials_real
        self.fire_missile = self.launch_missile              # 0x3c892 from the fire loop
        self.launch_fx = self.launch_fx_real
        self.will_damage = t.will_damage
        # 0x27f9f (the safety test of a sphere weapon) is asked for every slot, its answer only used for weapon 13
        self.safe_to_fire = lambda i, sphere, w, saved: t._orig(0x27F9F, i, sphere, w, saved) & 0xFF if sphere else 0
        self.target_alive = self.target_alive_real
        self.take_ship = self.take_ship_real
        self.capture = self.resolve_capture                  # 0x37da8: boarding by fighters of weapon 28
        self.destroy_defences = self._destroy_defences
        self.bomb_hits = self._bomb_hits
        self.net_wait = lambda f: t._orig(0x3FBFE, f)

    @staticmethod
    def _destroy_defences(n: int) -> None:
        """Not in the model yet: a colony losing defences."""
        raise NotImplementedError('a colony losing defences to planet-slot damage (0x3a19e) is not in the model yet')

    @staticmethod
    def _bomb_hits(record) -> None:
        """Not in the model yet: colony damage records."""
        raise NotImplementedError('colony damage records of planet-slot hits (0xdd2f2) are not in the model yet')

    def officer_level_real(self, officer: int) -> int:
        """0x94951: a leader's level 0..5 from its experience (+0x24; 1000 gives 5 only for an empire with the famous
        trait, player byte +0x8bd); leader 66 counts as not famous."""
        m = self._m
        lid = s16(officer)
        rec = m.g32(G_LEADERS) + lid * C.LEADER_REC
        famous = False
        if lid != 66:
            owner = struct.unpack('<b', bytes([m.u8(rec + 0x3A)]))[0]
            famous = m.u8(m.g32(G_PLAYERS) + owner * C.PLAYER_REC + 0x8BD) != 0
        e = m.i16(rec + 0x24)
        level = 0 if e < 60 else 1 if e < 150 else 2 if e < 300 else 3 if e < 500 else (5 if e >= 1000 and famous else 4)
        return min(level, 5)


    # --- screen state that the rules read: the view and its snap (docs/re/tactical-ai.md 10) ------------------------
    def effects_on(self) -> bool:
        """Word 0x1918f6 = 1 (combat effects drawn) and not fast-forward (0x1918e0)."""
        return self._m.g16(0x1918F6) == 1 and self._m.g16(0x1918E0) == 0

    def on_screen(self, x: int, y: int) -> int:
        """0x3d259: cell (x, y) inside the 32 x 18 cells of the view."""
        m = self._m
        vx, vy = m.g16(0x1918F0), m.g16(0x1918F2)
        return 1 if vx <= s16(x) < vx + 0x20 and vy <= s16(y) < vy + 0x12 else 0

    def completely_on_screen(self, i: int) -> int:
        """0x339a7: the ship's corner cell and its far corner are on screen (planet slot: by planet size, the Antares
        battle as size 2; ships by hull class: +1 for classes 1..2, +2 for 3..5, where the second test replaces the
        first)."""
        m, t = self._m, self.t
        i = s16(i)
        r = m.rec(i)
        x, y = m.u8(r + 0x21), m.u8(r + 0x22)
        v = self.on_screen(x, y)
        if not v:
            return 0
        if i == 0:
            if m.g16(0x19188E) == 8:
                size = 2
            else:
                col = m.g16(0x191878)
                planet = m.i16(m.g32(0x18AB18) + col * 0x169 + 2)
                size = m.u8(m.g32(0x18B0D4) + planet * 0x11 + 5)
            if size <= 4:
                d = (2, 3, 5, 6, 7)[size]
                v &= self.on_screen(x + d, y + d)
        hull = m.u8(r + 0x25)
        if 1 <= hull <= 2:
            v &= self.on_screen(x + 1, y + 1)
        elif 3 <= hull <= 5:
            v = self.on_screen(x + 2, y + 2)
        return v

    def move_stacks(self, side: int) -> None:
        """0x44ea4 (phase 0 of a side's turn): the side's missile and fighter stacks fly. Passes are repeated until a pass
        leaves every flying stack at its aim point: a stack aimed at a ship (target kind 0) with weapon and flight points
        flies (without the initiative option) when its target belongs to `side`, or in the defender's turn when it is
        aimed at its own launcher of another side (fighters coming home); with the option when its turn counter is not
        0xff. It moves by its speed byte toward the target's centre (0x3ceb7); a stack that arrives (fighters only in
        state 1) is noted with its target. After the pass the noted stacks whose target did not change resolve (0x3d2df)
        when the target is present and belongs to another side or is the stack's own launcher; else they are removed.
        The aim point of a resolve is the target ship's centre, or the position of the stack with the target's number when
        the stack record with the **note's index** is aimed at a stack (a quirk: the index of the wrong table is read).
        Afterwards every stack's turn counter +0x17: a live non-fighter stack whose counter is not 0xff and that is aimed
        at a ship counts up when it belongs to `side` or (without the initiative option) is the defender's turn and the
        stack's firing ship and its target ship are one ship of another side; a counter of 0xff of any other stack
        becomes 0."""
        m = self._m
        side = s16(side)
        side16 = side & 0xFFFF
        init = m.g16(0x175853)
        defender = m.g16(0x19188E)
        settled = 0
        while not settled:
            settled = 1
            arrived: list[tuple[int, int]] = []
            for k in range(300):
                M = self.missiles[k]
                tgt = M.target
                if not (M.weapon > 0 and M.flight > 0 and M.target_is_missile == 0):
                    continue
                if init != 0:
                    fly = M.shots != 0xFF
                else:
                    fly = self.ships[tgt].owner == side16 or (
                        side == defender and M.ship == tgt and self.ships[M.ship].owner != side16)
                if not fly:
                    continue
                if M.target_is_missile == 0:
                    ox, oy = self.center_offsets(tgt)
                    S = self.ships[tgt]
                    x, y = s16(ox + S.grid_x * 20), s16(oy + S.grid_y * 20)
                else:
                    x, y = self.missiles[tgt].x, self.missiles[tgt].y
                hit = self.move_missile(k, x, y, M.speed & 0xFF) & 0xFF
                if x != M.x or y != M.y:
                    settled = 0
                if hit == 1 and (self.rules.weapons[s16(M.weapon)].kind != 4 or M.state == 1):
                    arrived.append((k, M.target))
            for c, (k, tgt) in enumerate(arrived):
                M = self.missiles[k]
                t = M.target
                if t != tgt:
                    continue
                T = self.ships[t]
                if T.removed != 0 or (M.owner == T.owner and t != M.ship):
                    self.kill_missile(k)
                    continue
                if self.missiles[c].target_is_missile == 0:
                    ox, oy = self.center_offsets(t)
                    x, y = s16(ox + T.grid_x * 20), s16(oy + T.grid_y * 20)
                else:
                    x, y = self.missiles[t].x, self.missiles[t].y
                self.resolve_missile(k, x, y)
        for k in range(300):
            st = m.stack(k)
            w = m.i16(st)
            tgt = m.i16(st + 6)
            if w > 0 and self.t.w_kind(w) != 4 and m.u8(st + 0x17) != 0xFF and m.u8(st + 8) == 0:
                if init != 0 or self.ships[tgt].owner == side16:
                    m.w8(st + 0x17, m.u8(st + 0x17) + 1)
                elif side == defender and m.i16(st + 4) == tgt and self.ships[m.i16(st + 4)].owner != side16:
                    m.w8(st + 0x17, m.u8(st + 0x17) + 1)
            elif m.u8(st + 0x17) == 0xFF:
                m.w8(st + 0x17, 0)

    # --- missile, torpedo and fighter stacks with the effects on (docs/re/tactical-ai.md 14) -------------------------
    def target_alive_real(self, k: int) -> int:
        """0x3d299: the target of stack k is alive: a stack with units, the planet slot, or a ship that is not dead."""
        M = self.missiles[k]
        if M.target_is_missile != 0:
            return 1 if self.missiles[M.target].count > 0 else 0
        if M.target == 0:
            return 1
        return 1 if self.is_dead(M.target) == 0 else 0

    def launch_fx_real(self, k: int, x: int, y: int, flag: int) -> None:
        """0xaf37e: the launch animation of stack k (effects on) moves it toward the aim point (x, y) in steps of 12
        pixels (36 in network play or with word 0x19187e = 1) for 3 steps (weapons 19 and 40: until it arrives, and
        their flight points become 10000); a target that is gone (a stack without units, a removed ship) makes the
        stack look for a new one; an arrival resolves the stack at (x, y) (0x3d2df)."""
        m = self._m
        M = self.missiles[k]
        first = M.target
        step = 9 if m.g16(0x19187E) == 1 or m.g16(0x1918CE) != 0 else 3
        limit = 8
        if M.weapon in (0x13, 0x28):
            limit = 10000
            M.flight = 10000
        i = 0
        hit = 0
        while s16(i) < limit and hit == 0:
            hit = self.move_missile(k, x, y, step * 4) & 0xFF
            if s16(flag) == 1:
                if self.missiles[first].count <= 0:
                    self.retarget_missile(k)
                    hit = 0
            elif self.ships[M.target].removed != 0:
                self.retarget_missile(k)
                hit = 0
            if hit:
                self.resolve_missile(k, x, y)
            i += step

    def resolve_missile(self, m_: int, x: int, y: int) -> None:
        """0x3d2df with the effects on (the rules of combat.Battle.resolve_missile, checked by the combat oracle with the
        effects off, plus the screen parts that change rule state): the step word 0x1918da is cleared first; after a
        missile or torpedo volley that did damage (damage done + shield damage above 0) to a ship the view snaps to the
        aim point when the target is not fully on screen, which fills the grid again; a destroyed target is destroyed at
        its own cell. The animations (missile field, fighter attack, damage numbers) change no rule state."""
        m = self._m
        m.p16(0x1918DA, 0)
        M = self.missiles[m_]
        if M.state != 1:
            return
        t = M.target
        if M.ship == t and M.target_is_missile == 0:
            units = tdiv(M.count, 4)
            k = 0
            while units != 0 and k < 8:
                sh = self.ships[M.ship]
                if sh.weapon_id[k] == M.weapon and sh.weapon_ammo[k] == 0:
                    sh.weapon_ammo[k] = 1
                    sh.weapon_shots[k] = 0
                    if units < sh.weapon_count[k]:
                        sh.weapon_count[k] = units
                        units = 0
                    else:
                        units = s16(units - sh.weapon_count[k])
                k += 1
            self.kill_missile(m_)
            return
        if not self.target_alive(m_):
            return
        flag = M.target_is_missile
        ev = 0
        facing = 0
        fighter = self.rules.weapons[s16(M.weapon)].kind == 4
        if flag == 0:
            if self.has_special(t, C.SP_MISSILE_FIELD):
                i = 0
                while i < M.count:
                    if self.rnd(100) < 50:
                        M.count = M.count - 1
                    i += 1
            self.final_fire(t, x, y, m_)
            if fighter:
                facing = self.weakest_shield(t)
            else:
                facing = self.facing_shield(self.bearing_xy(t, M.x, M.y))
                ev = self.missile_evasion(t, M.owner, M.mods, M.weapon)
        if M.count <= 0:
            self.kill_missile(m_)
            return
        if M.mods & 0x200:
            M.count = M.count << 2
        done = shield_done = 0
        if fighter:
            self._fighter_attack_fx(m_, t, x, y, facing)
        else:
            dmg = self.missile_damage_per_hit(m_)
            mods = s16(M.mods)
            drive_first = M.mods & 0x2000
            i = 0
            while i < M.count:
                roll = self.rnd(100)
                if self.has_special(t, C.SP_MISS_CHANCE) and self.rnd(100) < 30:
                    roll = -1000
                if self.ships[t].cloak_state == 1 and self.rnd(100) < 50:
                    roll = -1000
                if s16(roll) > ev:
                    for f in (range(4) if M.mods & 0x100 else (facing,)):
                        r = self.ship_damage(t, dmg, f, mods, 0, 0, 0, drive_first)
                        done, shield_done = s16(done + r[1]), s16(shield_done + r[2])
                i += 1
            self.kill_missile(m_)
        if done + shield_done > 0 and flag == 0 and self.effects_on():
            if not self.completely_on_screen(t):
                self.snap_view(tdiv(s16(x), 20), tdiv(s16(y), 20))
        if flag == 0:
            dead = self.is_dead(t)
            if dead:
                ox, oy = self.center_offsets(t)
                self.t.destroy_ship(t, s16(x - ox), s16(y - oy), dead)
        if fighter:
            M = self.missiles[m_]
            if M.shots == 0:
                if self.ships[M.ship].owner == (M.owner & 0xFFFF) and self.functional(M.ship) and M.weapon != 0x1C:
                    M.target_is_missile = 0
                    M.state = 1
                    M.target = M.ship
                    return
                self.kill_missile(m_)
            elif M.target == 0 and M.target_is_missile == 0 and s16(self.planet_defences()) == 0:
                self.retarget_missile(m_)

    def special_all_facings(self, a: int, t: int, shots: int) -> None:
        """0xad98a: with the effects on the view first snaps to the target when it is not fully on screen (which fills
        the grid again); then the hit of combat.Battle.special_all_facings."""
        if self.effects_on() and not self.completely_on_screen(t):
            T = self.ships[t]
            self.snap_view(T.grid_x, T.grid_y)
        C.Battle.special_all_facings(self, a, t, shots)

    def _fighter_attack_fx(self, m_: int, t: int, x: int, y: int, facing: int) -> None:
        """The fighter part of 0x3d2df: boarding (28), beams (29 without using a shot, 31), bombs while shots are left
        (not 31); then (not after a boarding) the attack animation 0x3e1a4 with the effects on, which first snaps the view
        to the target when it is not on screen (a ship not fully on screen, or the cell of a target stack)."""
        M = self.missiles[m_]
        w = s16(M.weapon)
        M.state = 0
        if w == 28:
            self.capture(M.ship, t, s16(M.count), x, y)
            M.shots = M.shots - 1
            return
        if w != 30:
            self.fighter_beam(m_, facing, M.target_is_missile)
            if w != 29:
                M.shots = M.shots - 1
        if M.shots != 0 and w != 31:
            self.fighter_bomb(m_, facing)
            M.shots = M.shots - 1
        if self.effects_on():         # 0x3e1a4, the attack animation, first centres the view on the target
            M = self.missiles[m_]
            if M.target_is_missile == 0:
                if not self.completely_on_screen(M.target):
                    T = self.ships[M.target]
                    self.snap_view(T.grid_x, T.grid_y)
            else:
                st = self.missiles[M.target]
                gx, gy = tdiv(s16(st.x), 20), tdiv(s16(st.y), 20)
                if not self.on_screen(gx, gy):
                    self.snap_view(gx, gy)

    def partly_on_screen(self, i: int) -> int:
        """0x33b19: the ship's corner cell or its far corner (by planet size or hull class, as in 0x339a7) is on
        screen."""
        m = self._m
        i = s16(i)
        r = m.rec(i)
        x, y = m.u8(r + 0x21), m.u8(r + 0x22)
        v = self.on_screen(x, y)
        if i == 0:
            if m.g16(0x19188E) == 8:
                size = 2
            else:
                col = m.g16(0x191878)
                planet = m.i16(m.g32(0x18AB18) + col * 0x169 + 2)
                size = m.u8(m.g32(0x18B0D4) + planet * 0x11 + 5)
            if size > 4:
                return v
            d = (2, 3, 5, 6, 7)[size]
        else:
            hull = m.u8(r + 0x25)
            if 1 <= hull <= 2:
                d = 1
            elif 3 <= hull <= 5:
                d = 2
            else:
                return v
        return v | self.on_screen(x + d, y + d)

    def retreat_ship_real(self, i: int) -> None:
        """0x45964: a ship that ordered a retreat leaves at the start of its turn. With the effects on (and not fast
        forward) the view snaps to it when no corner is on screen, and it flies off the map (0x32d94): the view snaps
        to it again, it turns towards its side's edge (facing 8 for the attacker, 0 for the defender) one step at a
        time with the enemies' point defence firing at every step (0x3f628), and when it survives the departure
        animation runs (no rules). Then the state part (combat.Battle.retreat_ship): unless it is dead it is removed
        (5), its retreat flag becomes 2, stacks aimed at it look for new targets and what it held is let go."""
        m = self._m
        i = s16(i)
        if self.effects_on():
            S = self.ships[i]
            if not self.partly_on_screen(i):
                self.snap_view(S.grid_x, S.grid_y)
            self.snap_view(S.grid_x, S.grid_y)
            facing = 8 if S.owner == (m.g16(0x1918AC) & 0xFFFF) else 0
            if m.u8(m.rec(i) + 0x23) != facing:
                px = s16(S.grid_x * 20 - s16(self.cur_x * 20))
                py = s16(S.grid_y * 20 - s16(self.cur_y * 20))
                self.rotate(i, facing, px, py)
            if self.is_dead(i) == 0:
                m.p16(0x1918FC, i)
        C.Battle.retreat_ship(self, i)

    def snap_view(self, x: int, y: int) -> None:
        """0x49d09: the view is centred on cell (x, y) (top-left = x - 16, y - 9, clamped to 0..49 / 0..50); the layer
        offsets move with it (screen only); then the click fields are rebuilt (screen only) and **the grid is filled again
        for the current ship**, which the computer player's next move reads."""
        m = self._m
        nx = min(max(s16(x - 0x10), 0), 0x31)
        ny = min(max(s16(y - 9), 0), 0x32)
        dx, dy = s16(m.g16(0x1918F0) - nx), s16(m.g16(0x1918F2) - ny)
        for va, mul, wrap in ((0x19188C, dx * 0xA0, 0x280), (0x19188A, dy * 0xA0, 0x1E0), (0x191886, dx * 0x50, 0x280),
                              (0x191884, dy * 0x50, 0x1E0), (0x191880, dx * 0x14, 0x280), (0x191882, dy * 0x14, 0x1E0)):
            v = s16(m.g16(va) - mul)
            while v < 0:
                v = s16(v + wrap)
            m.p16(va, v % wrap)
        m.p16(0x1918F0, nx)
        m.p16(0x1918F2, ny)
        self.t.screen_fields()
        self.t.fill_grid(m.g16(0x1918F8))

    # --- firing (0x38b5e) with the effects on (docs/re/tactical-ai.md 10) ---------------------------------------------
    def fire_ship(self, i: int, dx: int, dy: int, t: int, x: int, y: int, flag: int) -> int:
        """0x38b5e: ship `i` fires its armed slots at target `t` (a stack with flag 1), see combat.Battle.fire_ship. With
        the effects on (the played game) a slot fires only when the target lies in its arc (the arc of the bearing to the
        target; with effects off every arc), and before a beam slot fires at a target that is not fully on screen the view
        snaps to it (which fills the grid again). Destroyed ships are removed with their positions (x, y), the firer at
        (dx, dy). Returns 1 when the last slot holding a weapon fired (0 when none held one: the original returns an
        unset value there, docs/re/original-bugs.md U2). The units beams hit leave the stack only with the effects on (Q17)."""
        m = self._m
        i, t, flag = s16(i), s16(t), s16(flag)
        I = self.ships[i]
        fx = self.effects_on()
        if flag != 0:
            st = self.missiles[t]
            arc = self.t.arc_of_bearing(self.t.bearing_xy(i, st.x, st.y))
        else:
            arc = self.t.arc_of_bearing(self.t.bearing(i, t))
        if m.g16(0x1918F6) == 0:
            arc = 0xF
        acted = 0
        done = 0
        beam_kills = [0] * 8                 # units hit per slot: the beam animation (0xa8197) takes them off the stack

        def apply_beam_kills() -> None:
            for j, kills in enumerate(beam_kills):
                if kills > 0:
                    M = self.missiles[t]
                    M.count = M.count - kills
                    if M.count <= 0:
                        self.kill_missile(t)
                beam_kills[j] = 0
        self.pre_weapon_specials(i, t, flag)
        ok = False
        if flag == 1 or not self.in_stasis(t):
            ok = (flag != 0 and self.missiles[t].count > 0) or (flag == 0 and self.is_dead(t) == 0)
        if ok:
            k = 0
            while k < 8 and done == 0 and self.is_dead(i) == 0:
                total = 0
                wid = I.weapon_id[k]
                if wid != 0:
                    kind = self.rules.weapons[wid].kind
                    acted = 0
                    ammo = I.weapon_ammo[k]
                    if (self.weapon_is_on(i, k) and I.weapon_arc[k] & arc and
                            ((kind != 2 and ammo != 0) or (kind == 2 and ammo == 0)) and
                            self.t.weapon_in_range(k, i, t, flag, 0) and
                            self.t.target_legal(wid, I.weapon_mods[k], t, flag)):
                        if I.weapon_shots[k] == 0 and I.weapon_fired[k] == 1:
                            I.weapon_fired[k] = 0
                            I.weapon_shots[k] = I.weapon_count[k]
                        if I.cloak_state == 1:
                            self.t.cloak_effect(i, 2)
                            I.cloak_state = 2
                        elif I.cloak_state == 4:
                            self.t.cloak_effect(i, 5)
                            I.cloak_state = 6
                        if fx and kind == 0:
                            if flag != 0:
                                snap = not self.on_screen(tdiv(s16(x), 20), tdiv(s16(y), 20))
                                if snap:
                                    self.snap_view(tdiv(s16(x), 20), tdiv(s16(y), 20))
                            elif not self.completely_on_screen(t):
                                T = self.ships[t]
                                self.snap_view(T.grid_x, T.grid_y)
                        if kind != 0:
                            apply_beam_kills()       # the beams fired so far are shown first
                        more = 1
                        while done == 0 and I.weapon_shots[k] != 0 and more == 1:
                            if self.is_dead(i) != 0:
                                break
                            if kind == 0:
                                fl, hit_total, _shield, refl = self.beam_weapon(i, t, wid, I.weapon_mods[k], flag)
                                if s16(refl) > 0:
                                    fac = self.facing_shield(self.t.bearing(t, i))
                                    self.ship_damage(i, refl, fac, 0, self.rules.weapons[wid].flags, 0, 0, 0)
                                total = s16(total + hit_total)
                                I.weapon_shots[k] = I.weapon_shots[k] - 1
                            elif kind in (1, 2, 4):
                                self.fire_missile(i, t, k, flag)
                                if kind == 2:
                                    I.weapon_ammo[k] = self.rules.weapons[wid].reload
                                else:
                                    I.weapon_ammo[k] = I.weapon_ammo[k] - 1
                                I.weapon_shots[k] = 0
                            elif kind == 3:
                                total = s16(self.fire_bomb(i, t, k))
                                I.weapon_shots[k] = 0
                                I.weapon_ammo[k] = I.weapon_ammo[k] - 1
                            elif kind == 5:
                                self.special_weapon(i, dx, dy, t, k, flag, 1 if fx else 0)
                                if I.weapon_id[k] == 0x20:
                                    more = 0
                            acted = 1
                            m.p8(0x19357C, 1)
                            if I.weapon_fired[k] == 2:
                                I.weapon_fired[k] = 0
                            if flag != 0:
                                M = self.missiles[t]
                                if s16(M.count - total) <= 0 or M.weapon == 0:
                                    done = 1
                            else:
                                done = self.is_dead(t) & 0xFF
                        if I.cloak_state == 3:
                            I.cloak_state = 2
                        if I.cloak_state == 7:
                            I.cloak_state = 6
                        if kind == 0 and flag != 0 and fx:
                            beam_kills[k] = total
                k += 1
        apply_beam_kills()
        dead = s16(self.is_dead(i))
        if dead > 0:
            self.t.destroy_ship(i, dx, dy, dead)
        if done != 0 and flag == 0 and self.ships[t].removed == 0:
            self.t.destroy_ship(t, x, y, done)
        m.p16(0x1918F4, -1)
        return acted

    def retarget_missiles_at(self, i: int) -> None:
        """0x3891e: stacks aimed at ship `i` (target kind 0): its own stacks aimed at itself are removed, the others pick
        new targets."""
        i = s16(i)
        for k in range(300):
            M = self.missiles[k]
            if M.weapon > 0 and M.target_is_missile == 0:
                if M.ship == i and M.target == i:
                    self.kill_missile(k)
                elif M.target == i:
                    self.retarget_missile(k)

    def set_capturing_real(self, i: int) -> None:
        """0x388e7: bit 4 of the flag bytes +0x48 (being captured) is set (hypothesis from the call pattern: a shared
        bit-set routine with bit 4; not yet met in a checked battle)."""
        r = self._m.rec(i)
        self._m.w8(r + 0x48, self._m.u8(r + 0x48) | 0x10)

    def pre_weapon_specials_real(self, i: int, t: int, flag: int) -> None:
        """0x3b332: before a ship fires at a ship within range band 7, its energy store (special 10) discharges at the
        target (0x3b077) when it holds energy (+0x45) and the store's special slot works (byte +0xb8 + slot = 1; the slot
        is the number of installed specials with a lower bit)."""
        m = self._m
        i, t, flag = s16(i), s16(t), s16(flag)
        if flag != 0:          # at a stack: the range to it is taken but nothing discharges
            return
        rng = s16(self.t.range_to_ship(i, t))
        r = m.rec(i)
        slot = 0
        for b in range(0x27):
            if b == 10 and rng < 8 and m.i16(r + 0x45) > 0 and m.u8(r + 0xB8 + slot) == 1:
                self.energy_discharge(i, t)
            if (m.u8(r + 0x4C + (b >> 3)) >> (b & 7)) & 1:
                slot += 1

    def board_kind(self, a: int, t: int) -> int:
        """0x2c129: whether the current ship should board target `t` with ship `a`'s marines (0 no, 1 / 2 the kind of
        boarding). The target must be a functional player ship (not the planet slot, not cloaked, state 4) of another
        side than the current ship, `a` a player ship that has not boarded yet (flag +0x48 bit 1), the current ship must
        have marines, the range at most 1 (4 with the transporter special 35); without the transporter the target must
        be immobile (speed 0; computing it clears a stopped ship's retreat order); with it the target must be at range
        1 and immobile or have its facing shield down (special 13 keeps it up). Only this test is modelled; the strength
        comparison after it (boarding info 0xec767) still runs as original code."""
        m = self._m
        a, t = s16(a), s16(t)
        if t == -1:
            return 0
        rng = s16(self.t.range_to_ship(a, t))
        reach = 4 if self.has_special(a, 0x23) else 1
        T, A = self.ships[t], self.ships[a]
        C_ = self.ships[m.g16(0x1918F8)]
        ok = not (T.owner > 8 or A.owner > 8 or not self.t.functional(t) or T.cloak_state == 4 or
                  self.t.flag48(a, 1) or t == 0 or T.owner == C_.owner or rng > reach)
        if ok and reach != 4 and s16(self.current_speed(t)) > 0:
            ok = False
        if ok and C_.marines == 0:
            ok = False
        if ok and reach == 4 and not (rng == 1 and T.speed <= 0):
            f = self.facing_shield(self.t.bearing(t, a))
            if T.shield_facing[f] > 0 or self.has_special(t, 0xD):
                ok = False
        if not ok:
            return 0
        own = A.owner
        enemy = m.g16(0x19188E) if own == (m.g16(0x1918AC) & 0xFFFF) else m.g16(0x1918AC)
        if m.g16(0x1918AC) > 8 or m.g16(0x19188E) > 8 or self.t.flag48(a, 1):
            return 0
        if own == 8:
            return 1
        mine, theirs = self.boarding_strengths(own, 1, 0, enemy, 1, 0)
        ours = s16(mine + self._fleet_leader_bonus(own, 'commando') + self.crew_boarding_bonus(a))
        defence = s16(self._fleet_leader_bonus(enemy, 'commando') + self._fleet_leader_bonus(enemy, 'security')
                      + self.has_special(t, 0x1D) * 0x14 + self.crew_boarding_bonus(t) + theirs)
        if ours <= defence - 20:
            return 0
        if self.player_buf[own * C.PLAYER_REC + 0x8B8] != 0:
            return 2
        if A.marines < T.marines or ours <= defence - 10:
            return 1
        return 2

    def boarding_strengths(self, a_player: int, a_count: int, a_bonus: int, b_player: int, b_count: int,
                           b_bonus: int) -> tuple[int, int]:
        """The strength word of troop class 1 of both side blocks of a boarding set up by 0xec767 (`ground.py`)."""
        sa, sb = ground.board_setup(self.ground_rules, bytes(self.player_buf), a_player, a_count, a_bonus, b_player,
                                    b_count, b_bonus)
        return s16(sa[4] | sa[5] << 8), s16(sb[4] | sb[5] << 8)

    def ai_board(self, a: int, t: int, kind: int) -> None:
        """0x2bf73: ship `a` boards ship `t` (kind 1 = a raid, 2 = a capture, from `board_kind`). Half the marines of
        `a` (at least 1) leave the ship; with the transporter special 35 and the target not at range 1 and immobile,
        a target with special 7 lets only a third of them through (none: no boarding). A raid gives the survivors
        back; a capture marks `a` as having boarded (flag bit 1) and `t` as being captured (bit 4). The network
        message of a network battle is not modelled (it raises)."""
        m = self._m
        a, t, kind = s16(a), s16(t), s16(kind)
        if kind == 0:
            return
        rng = s16(self.t.range_to_ship(a, t))
        tp = 4 if self.has_special(a, 0x23) else 1
        A = self.ships[a]
        n = s16(A.marines // 2) or 1
        A.marines = (A.marines - n) & 0xFF
        if tp == 4 and not (rng == 1 and self.ships[t].speed <= 0) and self.has_special(t, 7):
            n = tdiv(n, 3)
            if n <= 0:
                kind = 0
        if m.g16(0x1918CE) and kind in (1, 2) and m.g16(0x191908) != m.g16(0x19199C):
            raise NotImplementedError('the boarding message of a network battle (0x42b0f) is not modelled')
        if kind == 1:
            self._set_flag48(a, 1)
            n = self.resolve_raid(a, t, n)
            A.marines = (A.marines + n) & 0xFF
        elif kind == 2:
            self._set_flag48(a, 1)
            self._set_flag48(t, 4)
            T = self.ships[t]
            self.resolve_capture(a, t, n, T.grid_x * 20, T.grid_y * 20)
        m.p16(0x1918E8, 0)
        if m.g16(0x1918CE):
            raise NotImplementedError('the network wait of a network battle (0x3fbfe) is not modelled')

    def _set_flag48(self, i: int, bit: int) -> None:
        """Sets bit "bit" of the ship's flags at +0x48."""
        r = self._m.rec(i) + 0x48 + (bit >> 3)
        self._m.w8(r, self._m.u8(r) | 1 << (bit & 7))

    def take_ship_real(self, t: int, x: int, y: int, _flag: int) -> None:
        """0x38312: the boarders take ship `t`. Its officer leaves the game (0x941c6: the leader record is freed and
        the campaign ship loses its officer); the being-captured bit is cleared. A ship with the destroying special 24
        blows up (destruction how 4) on rnd(10) below 6. Otherwise it changes sides (the other side of the battle),
        stacks aimed at it look for new targets, what it held is let go (0x4588c), and it leaves the battle (departed)
        unless the new owner is a player with the trait byte +0x8b8; retreat order and slowing beam end. The ship turn
        list moves one entry down (a -1 in front) and the list pointer and word 0x1918ea count up."""
        m = self._m
        t = s16(t)
        r = m.rec(t)
        ld = m.i16(r + 0xAD)
        if ld > -1:
            L = m.g32(G_LEADERS) + ld * 0x3B
            place = m.i16(L + 0x35)
            if place > -1:
                if m.u8(L + 0x23) == 1:
                    raise NotImplementedError('a governor as a ship officer (0x941c6 colony branch)')
                m.w16(m.g32(0x18FF9C) + place * 0x81 + 0x74, 0xFFFF)
            m.w8(L + 0x39, 0xFE)
            m.w8(L + 0x37, 0)
            m.w16(L + 0x35, 0xFFFF)
            m.w16(r + 0xAD, 0xFFFF)
            cs = m.i16(r + 0x1E)
            if cs != -1:
                m.w16(m.g32(0x18FF9C) + cs * 0x81 + 0x74, 0xFFFF)
        m.w8(r + 0x48, m.u8(r + 0x48) & ~0x10)
        if self.has_special(t, 0x18) and self.rnd(10) < 6:
            self.destroy_ship(t, s16(x), s16(y), 4)
            return
        new = m.g16(0x19188E) if m.u8(r + 0x20) == (m.g16(0x1918AC) & 0xFFFF) else m.g16(0x1918AC)
        m.w8(r + 0x20, new)
        self.retarget_missiles_at(t)
        self.end_held_effects(t)
        if s16(new) >= 8 or self.player_buf[s16(new) * C.PLAYER_REC + 0x8B8] == 0:
            m.w8(r + 0xB0, 1)
        m.w8(r + 0x4B, 0)
        m.w8(r + 0x42, 0xFF)
        lst = 0x18A96C + DATA_DELTA
        n = 0
        while m.i16(lst + 2 * n) != -10:
            n += 1
        for d in range(n, -1, -1):
            m.w16(lst + 2 * d + 2, m.u16(lst + 2 * d))
        m.w16(lst, 0xFFFF)
        m.p16(0x1918D8, m.g16(0x1918D8) + 1)
        m.p16(0x1918EA, m.g16(0x1918EA) + 1)

    def engineer_bonus(self, side: int) -> int:
        """0x35e0c: the best engineering bonus (0x3607a) of the officers of the side's ships that take part."""
        best = 0
        for j in range(s16(self.count)):
            S = self.ships[j]
            if S.owner == (side & 0xFFFF) and S.departed == 0 and S.removed == 0 and s16(S.leader) > -1:
                v = s16(self.leader_engineer(S.leader))
                if v > best:
                    best = v
        return best

    def repair_all(self) -> None:
        """0x4cfe7 (end of round): every present ship not in stasis repairs a percentage: the best engineering bonus of
        its side (+10 for a player with the trait byte +0x8b0) plus 20 with special 3."""
        m = self._m
        att, dfd = m.g16(0x1918AC), m.g16(0x19188E)
        pa, pd = self.engineer_bonus(att), self.engineer_bonus(dfd)
        if att < 8 and self.player_buf[att * C.PLAYER_REC + 0x8B0]:
            pa += 10
        if dfd < 8 and self.player_buf[dfd * C.PLAYER_REC + 0x8B0]:
            pd += 10
        for i in range(s16(self.count)):
            S = self.ships[i]
            if S.removed or S.departed or self.t.in_stasis(i):
                continue
            b = 20 if self.has_special(i, 3) else 0
            b = s16(b + (pa if S.owner == (att & 0xFFFF) else pd))
            if b > 0:
                self.repair_ship(i, b)

    def repair_ship(self, i: int, pct: int) -> None:
        """0x35821: ship `i` repairs `pct` percent. The planet slot lowers its structure damage by pct % of it (at least
        1), or with no damage its structure word +0xaa. A ship: pct % (at least 1) of its full structure (its own hull
        and armour: from the campaign ship 0x58425, or the hull table; bases by base kind) comes off the structure
        damage, a rest off the armour damage (capped by the structure value); then pct / 2 % of its full internal space
        (at least 1) repairs drive, computer, weapons, shield and specials in this order (a special slot that gets
        any repair is set to full: original behaviour)."""
        m = self._m
        r = m.rec(i)
        if i == 0:
            for off in (0xC0, 0xAA):
                v = m.i16(r + off)
                if v > 0:
                    d = max(tdiv(pct * v, 100), 1)
                    m.w16(r + off, v - d)
                    return
            return
        cs = m.i16(r + 0x1E)
        total = m.i16(r + 0xAA)
        arm = m.i16(0x177642 + DATA_DELTA + m.u8(r + 0x33) * 0xF)
        if cs > -1:
            ship = m.g32(0x18FF9C) + cs * 0x81
            hp = m.i16(0x178024 + DATA_DELTA + m.u8(ship + 0x10) * 0x24)
            a2 = m.i16(0x177642 + DATA_DELTA + m.u8(ship + 0x16) * 0xF)
            cx = s16(tdiv(a2 * hp, 100) + hp)
            if (m.u8(ship + 0x17 + 1) >> 6) & 1:
                cx = s16(cx * 3)
        else:
            if m.u8(r + 0x31) == 0:
                hull = m.u8(r + 0x25)
                base = m.i16(0x1780FC + DATA_DELTA)
                if hull == 2:
                    cx = tdiv(arm * base, 100) + base
                elif hull == 3:
                    cx = tdiv(arm * base, 100) + m.i16(0x178120 + DATA_DELTA)
                elif hull == 4:
                    cx = tdiv(arm * base, 100) + m.i16(0x178144 + DATA_DELTA)
                else:
                    cx = i                      # the original leaves the caller's register (the ship index)
            else:
                hp = m.i16(0x178024 + DATA_DELTA + m.u8(r + 0x25) * 0x24)
                cx = tdiv(arm * hp, 100) + hp
            if self.has_special(i, 0xE):
                cx *= 3
            cx = s16(cx)
        total = s16(total + cx)
        d = s16(tdiv(pct * total, 100))
        if d < 1:
            d = 1
        m.w16(r + 0xC0, m.i16(r + 0xC0) - d)
        if m.i16(r + 0xC0) < 0:
            over = m.i16(r + 0xC0)
            m.w16(r + 0xC0, 0)
            m.w16(r + 0xC2, m.i16(r + 0xC2) - over)
            if cx < m.i16(r + 0xC2):
                m.w16(r + 0xC2, cx)
        space = s16(tdiv(m.i16(r + 0xCA), 2) + m.i16(r + 0xCC)
                    + sum(m.i16(r + 0xCE + 2 * k) for k in range(8))
                    + sum(m.i16(r + 0xEE + 2 * k) for k in range(8)) + m.i16(r + 0xFE))
        left = tdiv(pct * space, 200)
        if left <= 1:
            left = 1
        left = s16(left)

        def fix(cur: int, mx: int, full: bool = False) -> None:
            nonlocal left
            hp, top = m.i16(r + cur), m.i16(r + mx)
            if hp < top:
                c = s16(top - hp)
                if c > left:
                    c = left
                left = s16(left - c)
                m.w16(r + cur, top if full else hp + c)
        if left > 0:
            fix(0x100, 0xCA)
        if left > 0:
            fix(0x102, 0xCC)
        k = 0
        while k < 8 and left > 0:
            fix(0x104 + 2 * k, 0xCE + 2 * k)
            k += 1
        if left > 0:
            fix(0x134, 0xFE)
        k = 0
        while k < 8 and left > 0:
            fix(0x124 + 2 * k, 0xEE + 2 * k, True)
            k += 1

    def self_destruct(self, i: int) -> int:
        """0x28168: whether the computer player blows up ship `i` (1) at the end of its turn, so that it cannot be
        captured. Only a player ship (not the planet slot) with a drive. The score adds up the threats: enemy ships at
        range 1 (20 each) or 2 (10), own ships near by (-20 / -10), enemy missiles (+1 each) and fighters (+5) within
        range band 2 against own ones; enemy marines that can reach the ship (half of each ship's marines: at range 1..2
        when it is immobile or the enemy has the transporter special 35, at range 3..6 with that special) weigh in when
        they outnumber the ship's marines, scaled by the boarding strength difference. One roll rnd(100) below the score
        blows the ship up when its speed is 0."""
        m = self._m
        i = s16(i)
        S = self.ships[i]
        if S.owner > 8 or i == 0 or S.drive == 0:
            return 0
        own = S.owner
        enemy = m.g16(0x19188E) if own == (m.g16(0x1918AC) & 0xFFFF) else m.g16(0x1918AC)
        theirs = mine = 0
        n_players = m.g16(0x191998)
        if s16(enemy) < n_players:
            bonus_e = s16(self._fleet_leader_bonus(enemy, 'commando'))
            bonus_o = s16(self._fleet_leader_bonus(own, 'commando') + self._fleet_leader_bonus(own, 'security')
                          + self.has_special(i, 0x1D) * 0x14 + self.crew_boarding_bonus(i))
            theirs, mine = self.boarding_strengths(enemy, 5, bonus_e, own, 5, bonus_o)
        near_own = near_enemy = marines = 0
        for j in range(1, s16(self.count)):
            J = self.ships[j]
            if J.removed or j == i or self.t.in_stasis(j):
                continue
            r = s16(self.t.range_to_ship(i, j))
            theirs += self.crew_boarding_bonus(j)
            if J.owner == own:
                near_own += 2 if r <= 1 else 1 if r == 2 else 0
                continue
            tp = self.has_special(j, 0x23) & 0xFF
            if r <= 2:
                near_enemy += 2 if r <= 1 else 1
                if tp == 0 and S.speed != 0:
                    continue
            elif r >= 7 or tp == 0:
                continue
            marines += J.marines // 2
        mis_own = fig_own = mis_enemy = fig_enemy = 0
        for k in range(300):
            st = m.stack(k)
            w = m.i16(st)
            if w <= 0 or self.t.w_kind(w) == 2:
                continue
            if s16(self.t.range_to_xy(i, m.i16(st + 9), m.i16(st + 0xB))) >= 3:
                continue
            n = m.u16(st + 0xF)
            fighters = self.t.w_kind(w) == 4
            if m.u16(st + 2) == own:
                if fighters:
                    fig_own += n
                else:
                    mis_own += n
            elif fighters:
                fig_enemy += n
            else:
                mis_enemy += n
        score = mis_enemy + fig_enemy * 5 - fig_own * 5 - mis_own + near_enemy * 20 - near_own * 10
        if marines > 0 and s16(enemy) < n_players:
            diff = s16(theirs - mine)
            mine_m = S.marines
            if diff > 50:
                marines *= 10
            elif diff >= 40:
                marines *= 7
            elif diff >= 30:
                marines *= 4
            elif diff >= 20:
                marines *= 3
            elif diff >= 10:
                marines *= 2
            elif diff < -50:
                mine_m *= 10
            elif diff <= -40:
                mine_m *= 7
            elif diff <= -30:
                mine_m *= 4
            elif diff <= -20:
                mine_m *= 3
            elif diff <= -10:
                mine_m *= 2
            if marines > s16(mine_m):
                score += (marines - mine_m) * (10 if self.player_buf[s16(enemy) * C.PLAYER_REC + 0x8B8] else 5)
        score = s16(score)
        if score > 0 and self.rnd(100) < score and S.speed == 0:
            return 1
        return 0

    # --- movement: flight (0x3ee0f), turning (0x3fa61, 0x3f628) ------------------------------------------------------
    @staticmethod
    def interpolate(cx: int, cy: int, sx: int, sy: int, ex: int, ey: int, step: int) -> tuple[int, int]:
        """0x1344b0: the next point of the line (sx, sy) -> (ex, ey) from the current point: `step` pixels along the
        longer axis (not beyond the end), the other axis on the line (truncated)."""
        if s16(step) <= 0 or (cx == ex and cy == ey):
            return cx, cy
        dx, dy = abs(s16(ex - sx)), abs(s16(ey - sy))
        if s16(dx) > s16(dy):
            cx = s16(cx + step) if ex > sx else s16(cx - step)
            cx = min(cx, ex) if ex > sx else max(cx, ex)
            cy = s16(sy + s16(tdiv((cx - sx) * (ey - sy), ex - sx)))
        else:
            cy = s16(cy + step) if ey > sy else s16(cy - step)
            cy = min(cy, ey) if ey > sy else max(cy, ey)
            cx = s16(sx + s16(tdiv((cy - sy) * (ex - sx), ey - sy)))
        return cx, cy

    def turn_cost(self, i: int) -> int:
        """Move points per facing step: 1 with special 18, 0 with special 17, else 2."""
        return 1 if self.has_special(i, 0x12) else 0 if self.has_special(i, 0x11) else 2

    @staticmethod
    def turn_direction(facing: int, target: int) -> int:
        """+1 or -1: the shorter way from facing to target (16 steps; at 8 apart -1)."""
        d = s16(facing - target)
        if d < 0:
            return 1 if abs(d) <= 8 else -1
        return 1 if d > 8 else -1

    def _stacks_follow(self, i: int, cx: int, cy: int, base_step: int) -> list[int]:
        """Stacks aimed at ship `i` fly toward its centre (cx, cy) with a step of base_step x their speed / the ship's
        speed (5 without speed, at least 2); returns the stacks that arrived."""
        I = self.ships[i]
        hit = []
        for k in range(300):
            M = self.missiles[k]
            if M.weapon > 0 and M.target == i:
                stp = tdiv(base_step * M.speed, I.speed) if I.speed != 0 else 5
                stp = max(s16(stp), 2)
                if self.move_missile(k, cx, cy, stp) & 0xFF:
                    hit.append(k)
        return hit

    def rotate(self, i: int, facing: int, px: int, py: int) -> None:
        """0x3f628: ship `i` turns one facing step at a time (the shorter way) to `facing`; at every step the stacks
        aimed at it follow (speed step 5) and resolve when they arrive, and the enemy point defence may fire at it
        (0x36ed1 with start = end = its position (px, py) + the view)."""
        m = self._m
        i, facing = s16(i), s16(facing)
        I = self.ships[i]
        f = struct.unpack('<b', bytes([m.u8(m.rec(i) + 0x23)]))[0]
        ox, oy = self.center_offsets(i)
        cx, cy = s16(ox + I.grid_x * 20), s16(oy + I.grid_y * 20)
        d = self.turn_direction(f, facing)
        saved = m.g16(0x1918FC)
        m.p16(0x1918FC, i)
        while m.u8(m.rec(i) + 0x23) != facing & 0xFFFF and I.removed == 0:
            f = f + d
            if f < 0:
                f += 16
            f = f - 16 * int(f / 16)
            m.w8(m.rec(i) + 0x23, f)
            hit = self._stacks_follow(i, cx, cy, 5)
            for k in hit:
                if I.removed == 0 and self.missiles[k].target == i:
                    self.resolve_missile(k, cx, cy)
            if self.is_dead(i) == 0:
                x = s16(m.g16(0x1918F0) * 20 + px)
                y = s16(m.g16(0x1918F2) * 20 + py)
                self.overwatch(i, x, y, x, y)
        m.p16(0x1918FC, saved)

    def turn_to_face(self, i: int, x: int, y: int) -> None:
        """0x3fa61: with move points left the ship turns toward cell (x, y), paying the turn cost per step; with too
        few points it turns as far as they reach and its points become 0. Then the grid is filled again."""
        m = self._m
        i = s16(i)
        I = self.ships[i]
        if I.moves_left == 0:
            return
        per = self.turn_cost(i)
        f = self.t.facing16(I.grid_x, I.grid_y, s16(x), s16(y))
        cur = m.u8(m.rec(i) + 0x23)
        d = self.turn_direction(cur, f)
        n = s16(cur - f)
        if n < 0:
            n += 16
        if n > 8:
            n = 16 - n
        if I.moves_left < n * per:
            v = tdiv(I.moves_left + per - 1, per) * d + cur
            if s16(v) < 0:
                v += 16
            v = s16(v)
            f = v - 16 * int(v / 16)
            I.moves_left = 0
        else:
            I.moves_left = I.moves_left - n * per
        self.rotate(i, f, (I.grid_x - m.g16(0x1918F0)) * 20, (I.grid_y - m.g16(0x1918F2)) * 20)
        self.t.fill_grid(i)

    def move_ship(self, i: int, x: int, y: int) -> int:
        """0x3ee0f: ship `i` flies to cell (x, y) (it must be marked legal, 2000, else nothing happens and 0 is
        returned): the move cost is computed, it turns into the flight direction (0x3f628), then flies in pixel steps of
        2 (6 in network play, 12 with word 0x19187e = 1) along the line; at every step the stacks aimed at it follow and
        resolve, and at every third step (from the first) the enemy point defence may fire (0x36ed1, not while it is
        cloaked, state 4). Ships it holds with slowing beams, and the ship itself, let go when the range grows above 4.
        Returns the move cost (the caller pays it). Teleporting and the missile impact warning with stacks under way are
        not modelled."""
        m = self._m
        i, x, y = s16(i), s16(x), s16(y)
        I = self.ships[i]
        warn = m.g16(0x1918DA) > 0
        saved_cc = m.g16(0x1918CC)
        ex, ey = s16(x * 20), s16(y * 20)
        if (self.has_special(i, 0x21) or self.has_special(i, 0x16)) and not self.t.flag48(i, 0):
            raise NotImplementedError('teleporting (0x3ee0f with specials 33 / 22) is not in the model yet')
        ox, oy = self.center_offsets(i)
        held = [i] if I.tractor_target != 0xFF else []
        for j in range(self.count):
            if self.ships[j].tractor_target == i & 0xFFFF and self.ships[j].removed == 0:
                held.append(j)
        m.p16(0x1918CC, 0)
        if m.grid(x, y) != 2000:
            return 0
        sx, sy = s16(I.grid_x * 20), s16(I.grid_y * 20)
        step = 6 if m.g16(0x1918CE) != 0 else 12 if m.g16(0x19187E) == 1 else 2
        m.p16(0x1918FC, i)
        if m.g16(0x1918E0) == 0:          # the screen pass before the flight leaves these two words set
            m.p16(0x1918F4, 0x29A)
            m.p16(0x191904, 1)
        facing = m.u8(m.rec(i) + 0x23)
        impact = 0
        if m.g16(0x1918C4) == 1 and m.g16(0x1918C2) == 0 and m.g16(0x1918DA) != 2:
            impact, ex, ey, facing = self.impact_test(i, ex, ey, facing)
            if impact == 1 or ex != s16(x * 20) or ey != s16(y * 20):
                m.p16(0x1918DA, 1)
        if impact:
            per = self.turn_cost(i)
            cost = s16(per * ((s16(facing) + 0x10 - m.u8(m.rec(i) + 0x23)) % 16))
        else:
            cost = s16(self.t.move_cost(i, tdiv(ex, 20), tdiv(ey, 20)))
        if cost > 0:
            facing = self.t.facing16(I.grid_x, I.grid_y, tdiv(ex, 20), tdiv(ey, 20))
            if warn:
                m.p16(0x1918DA, 0)
        if m.u8(m.rec(i) + 0x23) != facing & 0xFFFF:
            self.rotate(i, facing, s16(sx - m.g16(0x1918F0) * 20), s16(sy - m.g16(0x1918F2) * 20))
        if I.removed == 0 and impact == 0 and (sx, sy) != (ex, ey):
            cx, cy, n = sx, sy, 0
            while (cx, cy) != (ex, ey):
                if self.is_dead(i):
                    break
                cx, cy = self.interpolate(cx, cy, sx, sy, ex, ey, step)
                hit = self._stacks_follow(i, s16(cx + ox), s16(cy + oy), step)
                for k in hit:
                    if I.removed == 0 and self.missiles[k].target == i:
                        self.resolve_missile(k, s16(cx + ox), s16(cy + oy))
                if self.is_dead(i) == 0 and I.cloak_state != 4 and n % 3 == 0:
                    self.overwatch(i, cx, cy, ex, ey)
                n += 1
        I.grid_x = tdiv(ex, 20) & 0xFF
        I.grid_y = tdiv(ey, 20) & 0xFF
        m.p16(0x1918FC, -1)
        m.p16(0x1918F8, i)
        m.p16(0x1918CC, saved_cc)
        for j in held:
            J = self.ships[j]
            if J.removed == 0 and s16(self.t.range_to_ship(j, J.tractor_target)) > 4:
                J.tractor_target = 0xFF
        return cost

    # --- the missile impact test of a move (0x3eaa5 with 0x3e7a9, 0x3ea09) --------------------------------------------
    def legal_square(self, ship: int, x: int, y: int, ex: int, ey: int) -> int:
        """0x3ea09: the cell of pixel point (x, y), rounded toward the end point (ex, ey), is a legal move (2000) or holds
        `ship` itself."""
        m = self._m
        x, y = s16(x), s16(y)
        gx = (x + 20 if x > s16(ex) else x) - (x - 20 * int(x / 20))
        gy = (y + 20 if y > s16(ey) else y) - (y - 20 * int(y / 20))
        v = m.grid(tdiv(s16(gx), 20), tdiv(s16(gy), 20))
        return 1 if v == 2000 or v == s16(ship) else 0

    def _follow_saved(self, i: int, cx: int, cy: int, base: int, saved: dict) -> int:
        """Stacks aimed at ship i (not its own) fly toward (cx, cy) with a step of base x their speed / the ship's speed
        (5 without speed, at least 2); their position and flight points are saved first. 1 when one that can harm the
        ship and is in flight (state 1) arrives."""
        I = self.ships[i]
        hit = 0
        for k in range(300):
            M = self.missiles[k]
            if M.weapon > 0 and M.target == i and M.ship != i:
                stp = s16(tdiv(base * (M.speed & 0xFF), I.speed)) if I.speed != 0 else 5
                if stp < 2:
                    stp = 2
                if k not in saved:
                    saved[k] = (M.x, M.y, M.flight)
                if self.move_missile(k, cx, cy, stp) & 0xFF and self.t.will_damage(i, k) and self.missiles[k].state == 1:
                    hit = 1
        return hit

    def _restore_saved(self, saved: dict) -> None:
        """Puts back the missile records saved before a trial."""
        for k in range(300):
            if k in saved:
                M = self.missiles[k]
                M.x, M.y, M.flight = saved[k]

    def rotate_until_impact(self, i: int, f: int) -> tuple[int, int]:
        """0x3e7a9: the turn of ship i to facing f is tried step by step (the shorter way) with the stacks aimed at it
        following (step 5 x their speed / the ship's speed); when one that would harm it arrives the turn stops one step
        before. Returns (1 when stopped, the facing reached). The stacks' positions and flight points are put back
        (their facings and anything a follow-up resolve did stay)."""
        m = self._m
        i = s16(i)
        cur = struct.unpack('<b', bytes([m.u8(m.rec(i) + 0x23)]))[0]
        ox, oy = self.center_offsets(i)
        I = self.ships[i]
        cx, cy = s16(ox + I.grid_x * 20), s16(oy + I.grid_y * 20)
        d = s16(cur - f)
        if d < 0:
            dr = 1 if abs(d) <= 8 else -1
        else:
            dr = 1 if d > 8 else -1
        saved: dict = {}
        hit = 0
        while cur != s16(f) and hit == 0:
            cur = (cur + dr) & 0xFF
            cur = struct.unpack('<b', bytes([cur]))[0]
            if cur < 0:
                cur += 16
            cur = cur - 16 * int(cur / 16)
            hit = self._follow_saved(i, cx, cy, 5, saved)
        if hit:
            cur -= dr
            if cur < 0:
                cur += 16
            cur = cur - 16 * int(cur / 16)
            f = cur
        self._restore_saved(saved)
        return hit, f

    def impact_test(self, i: int, ex: int, ey: int, facing: int) -> tuple[int, int, int, int]:
        """0x3eaa5 (the missile impact warning of a move): the move of ship i to the cell corner (ex, ey) is tried
        first as a turn to the flight direction (0x3e7a9), then along the line in steps of 2 pixels (12 in network play
        or with word 0x19187e) with the stacks aimed at it following; the last point whose cell is legal for the
        current ship is kept. When a stack that would harm it arrives, the move ends at that last point (rounded to its
        cell toward the end point; the start when it never left it). The stacks' positions and flight points are put
        back. Returns (1 when the turn was stopped, else 0; end x, end y; facing reached)."""
        m = self._m
        i = s16(i)
        ex, ey = s16(ex), s16(ey)
        ox, oy = self.center_offsets(i)
        I = self.ships[i]
        sx, sy = s16(I.grid_x * 20), s16(I.grid_y * 20)
        step = 12 if m.g16(0x19187E) == 1 or m.g16(0x1918CE) != 0 else 2
        cx, cy = sx, sy
        f = self.t.facing16(sx, sy, ex, ey)
        impact = ret = 0
        if f != m.u8(m.rec(i) + 0x23):
            impact, f = self.rotate_until_impact(i, f)
            ret = impact
        lx, ly = cx, cy
        saved: dict = {}
        while impact == 0 and (cx, cy) != (ex, ey):
            if self.legal_square(m.g16(0x1918F8), cx, cy, ex, ey):
                lx, ly = cx, cy
            cx, cy = self.interpolate(cx, cy, sx, sy, ex, ey, step)
            if self._follow_saved(i, s16(cx + ox), s16(cy + oy), step, saved):
                impact = 1
        if impact:
            if (lx, ly) == (sx, sy):
                cx, cy = lx, ly
            else:
                cx = s16((lx + 20 if lx > ex else lx) - (lx - 20 * int(lx / 20)))
                cy = s16((ly + 20 if ly > ey else ly) - (ly - 20 * int(ly / 20)))
        self._restore_saved(saved)
        return ret, cx, cy, f

    # --- small checks of the computer player's ship turn ----------------------------------------------------------
    def out_of_ammo(self, i: int) -> int:
        """0x294df: 1 when no slot can still fire (beams, torpedoes and specials always can; missiles, bombs of the
        attacker and fighters with ammunition left; the anti-missile weapon 0x21 like a missile); 0 with special 37 or
        38. A fighter slot without ammunition asks whether fighters of the ship are under way (not modelled)."""
        m = self._m
        i = s16(i)
        if self.has_special(i, 0x25) or self.has_special(i, 0x26):
            return 0
        out = 1
        k = 0
        r = m.rec(i)
        while k < 8 and out == 1:
            sl = r + 0x52 + 11 * k
            w = m.i16(sl)
            if w != 0 and m.u8(sl + 2) != 0:
                kind = self.rules.weapons[w].kind
                ammo = m.i16(sl + 6)
                if kind == 1 or (kind == 5 and w == 0x21):
                    if ammo > 0:
                        out = 0
                elif kind == 3:
                    if ammo > 0 and m.u8(r + 0x20) == m.g16(0x1918AC) & 0xFFFF:
                        out = 0
                elif kind == 4:
                    if ammo > 0:
                        out = 0
                    else:            # 0x29480: fighters of the ship under way count as ammunition
                        out = 0 if any(self.missiles[q].ship == i and self.rules.weapons[s16(self.missiles[q].weapon)]
                                       .kind == 4 for q in range(300)) else 1
                elif kind in (0, 2, 5):
                    out = 0
            k += 1
        return out

    def stasis_count(self, side: int) -> int:
        """0x2864a: enemy ships present (the planet slot only with colony defences) minus those held in stasis; when
        none is free the smallest held one of the enemy is released (0x285c6)."""
        m = self._m
        side = s16(side)
        enemy = m.g16(0x19188E) if side == m.g16(0x1918AC) else m.g16(0x1918AC)
        n = held = 0
        for j in range(0 if s16(self.t.colony_defences()) > 0 else 1, self.count):
            S = self.ships[j]
            if S.removed == 0 and S.departed == 0 and S.owner != side & 0xFFFF:
                n += 1
                if self.in_stasis(j):
                    held += 1
        if s16(n) - s16(held) < 1:
            self.release_smallest(enemy)
        return s16(n - held)

    def release_smallest(self, owner: int) -> None:
        """0x285c6: the held ship of `owner` with the smallest hull class (the first on ties) is released."""
        best, low = -1, 100
        for j in range(1, self.count):
            S = self.ships[j]
            if S.removed == 0 and S.departed == 0 and S.owner == owner & 0xFFFF and self.in_stasis(j) and \
                    S.hull_class < low:
                low, best = S.hull_class, j
        if best != -1:
            self.release_stasis(best)

    # --- destruction (0x39e15) and its explosion (0xaec7b, 0xade18) ---------------------------------------------------
    EFFECT_PICTURES = {0: ('CMBTSFX.LBX', 0x34), 1: ('CMBTSFX.LBX', 0x34), 2: ('CMBTSFX.LBX', 6),
                       3: ('SPHERSFX.LBX', 0), 4: ('SPHERSFX.LBX', 1)}

    def destroy_ship(self, i: int, x: int, y: int | None = None, how: int | None = None) -> None:
        """0x39e15: ship `i` is destroyed (how 1 structure, 3 drive, 4 with the destroying special 24): its retreat order
        ends, stacks aimed at it pick new targets, the effects it holds end; with the effects on the destruction
        animation runs (an explosion with damage around for how 3 and 4, docs/re/tactical-ai.md 9) and marks it removed,
        else it is removed at once (5). A destroyed monster of side 11 hands the other side-11 ships to the enemy."""
        m = self._m
        i = s16(i)
        S = self.ships[i]
        if y is None:       # the combat model's callers pass (ship, how): the ship's own cell (hypothesis, unchecked)
            x, y, how = S.grid_x * 20, S.grid_y * 20, x
        other = m.g16(0x19188E) if S.owner == m.g16(0x1918AC) & 0xFFFF else m.g16(0x1918AC)
        S.retreating = 0
        self.t.retarget_missiles_at(i)
        self.end_held_effects(i)
        if self.effects_on():
            if S.removed == 0:
                self.destroy_fx(i, x, y, how)
        else:
            S.removed = 5
        if S.original_owner == 0xB:
            for j in range(1, self.count):
                if self.ships[j].owner == 0xB and j != i:
                    self.ships[j].owner = other & 0xFF

    def destroy_fx(self, i: int, x: int, y: int, how: int) -> None:
        """0xaec7b (rules part): the view snaps to a ship not fully on screen; a player ship (original owner up to 9)
        destroyed with how 1 plays a small explosion (no draws); any other how explodes through the spherical effect
        with kind = how and the damage of 0x38656; then the ship is removed (5). Monster explosions are not modelled."""
        m = self._m
        S = self.ships[i]
        if not self.completely_on_screen(i):
            self.snap_view(tdiv(s16(x), 20), tdiv(s16(y), 20))
        if S.original_owner > 9:
            raise NotImplementedError('the explosion of a monster (0xaec7b) is only in the C++ port (tactical_play.cpp)')
        if s16(how) == 1:
            m.p16(0x1918FC, m.g16(0x1918FC))
            self.rnd(3)                   # 0xaec0b: the sound of the small explosion (from the game's stream)
            S.removed = 5                 # (during the small explosion, from half its frames on)
            # the grid is filled again for the current ship; the screen rebuild after it (0x2c601: click fields, the
            # same grid again, redraw words) changes no rule state
            self.t.fill_grid(m.g16(0x1918F8))
            return
        self.sphere_fx(i, x, y, s16(how), self.explosion_shots(i))
        S.removed = 5

    def explosion_shots(self, i: int) -> int:
        """0x38656: damage of a ship's explosion: the hull class's explosion value (hull table word +12) x 5, x 3 with the
        destroying special 24."""
        m = self._m
        v = s16(m.g16(0x17802A + m.u8(m.rec(i) + 0x25) * 0x24) * 5)
        return s16(v * 3) if self.has_special(i, 24) else v

    def effect_picture(self, kind: int) -> tuple[int, int]:
        """(width, frame count) of the effect picture of a kind: the player's own data (docs/re/tactical-ai.md 9)."""
        import tactical_data
        return tactical_data.effect_picture(*self.EFFECT_PICTURES[kind])

    def sphere_fx(self, a: int, x: int, y: int, kind: int, shots: int) -> None:
        """0xade18 with the effects on or off: combat.Battle.sphere_effect plus, with the effects on, the view snap to the
        firing ship and the animation that shakes the hit ships with rnd(5) draws (docs/re/tactical-ai.md 9)."""
        m = self._m
        a = s16(a)
        fx = self.effects_on()
        if fx and not self.completely_on_screen(a):
            A = self.ships[a]
            self.snap_view(A.grid_x, A.grid_y)
        ox, oy = self.center_offsets(a)
        cx = s16(s16(x + ox) - s16(self.cur_x * 20))
        cy = s16(s16(y + oy) - s16(self.cur_y * 20))
        if kind == 3:
            self.rnd(10)
        width, frames = self.effect_picture(kind) if 0 <= kind <= 4 else (0, 0)
        r2 = s32(s16(tdiv(width, 2)) * s16(tdiv(width, 2)))
        hits = []
        for i in range(1, s16(self.count)):
            S = self.ships[i]
            if S.removed == 0 and not self.in_stasis(i) and i != a and S.removed != 5:
                ox2, oy2 = self.center_offsets(i)
                px = s16((S.grid_x - self.cur_x) * 20 + ox2)
                py = s16((S.grid_y - self.cur_y) * 20 + oy2)
                ax, ay = abs(s16(px - cx)), abs(s16(py - cy))
                d2 = s32(s16(ax) * s16(ax) + s16(ay) * s16(ay))
                if d2 <= r2:
                    stage = tdiv(max(ax, ay) if ax != ay else ax, 20)
                    hits.append((i, d2, stage))
        if fx:
            m.p16(0x1918FC, a)
            step = 2 if (m.g16(0x1918CE) != 0 or m.g16(0x19187E) == 1) else 1
            front = self.rules.explosion_front
            f = 0
            A = self.ships[a]
            while f <= s16(frames):
                if kind in (3, 4) and A.removed != 5:
                    # 0xadd40 draws the exploding ship fading out; at 1 % or less it is removed (5) during the
                    # animation, so explosions it sets off later in this one do not hit it again
                    pct = s16(100 - 10 * f if kind == 3 else 100 - 8 * (f - 4))
                    if min(pct, 99) <= 1:
                        A.removed = 5
                r = front[kind][f] if 0 <= kind <= 4 and f < 25 else 0
                rr = s32(r * r)
                for i, d2, stage in hits:
                    hull = self.ships[i].hull_class
                    shake = False
                    if kind in (0, 1, 2):
                        shake = ((f < 5 and stage == 1) or (0 < f < 7 and stage == 2) or (4 < f < 13 and stage == 3) or
                                 (f > 8 and stage == 4))
                    if not shake and kind not in (0, 1):
                        shake = d2 <= rr + hull * 25 and (r <= 0x54 or d2 <= rr - 625)
                    if shake:
                        self.rnd(5)
                        self.rnd(5)
                f += step
            m.p16(0x1918FC, -1)
        self._sphere_rules(a, kind, shots, cx, cy, r2, hits)

    def _sphere_rules(self, a, kind, shots, cx, cy, r2, hits) -> None:
        """The damage part of 0xade18 (combat.Battle.sphere_effect, oracle-checked with the effects off)."""
        wpn = self.SPHERE_WEAPON[kind] if kind < 3 else 0

        def damage(d2: int) -> tuple[int, int]:
            if kind < 3:
                W = self.rules.weapons[wpn]
                tot = 0
                for _ in range(s16(shots)):
                    tot = s16(tot + self.rnd(W.dmax - W.dmin + 1) + W.dmin - 1)
                return s16(tdiv(s16(self.ordnance[self.ships[a].owner]) * tot, 100)), 0
            return s16(shots), s16(tdiv(d2 * 100, r2))
        for j in range(300):
            M = self.missiles[j]
            if M.weapon > 0 and self.rules.weapons[M.weapon].kind != 2:
                if self.rules.weapons[M.weapon].kind == 4 and self.rnd(2) == 1:
                    continue
                mx = s16(s16(M.x - s16(self.cur_x * 20)) - cx)
                my = s16(s16(M.y - s16(self.cur_y * 20)) - cy)
                d2 = s16(abs(mx)) ** 2 + s16(abs(my)) ** 2
                if d2 <= r2:
                    dmg, loss = damage(d2)
                    eff = tdiv(dmg * (100 - s16(loss)), 100)
                    hp = self.missile_hits(M.weapon, M.owner, s16(M.mods))
                    chance = tdiv(s16(eff) * 0x19, s16(hp))
                    for _ in range(s16(M.count)):
                        if self.rnd(100) <= s16(chance):
                            M.count = M.count - 1
                    if M.count == 0:
                        self.kill_missile(j)
        for i, d2, _stage in hits:
            dmg, loss = damage(d2)
            dd = tdiv(dmg * (100 - s16(loss)), 100)
            if dd < 2:
                dd = 1
            S = self.ships[i]
            tot = 0
            for _ in range(S.hull_class + 1):
                first = self.rnd(s16(dd))
                v = 1 if first < 2 else self.rnd(s16(dd))
                tot = s16(tot + v)
            if kind == 2:
                S.structure_damage = S.structure_damage + s16(dd)
            else:
                fac = self.facing_shield(self.t.bearing(i, a))
                self.ship_damage(i, tot, fac, 0, 0, 0, 0, 0)
        for i, _d2, _stage in hits:
            S = self.ships[i]
            if S.removed == 0:
                dead = self.is_dead(i)
                if dead != 0:
                    self.t.destroy_ship(i, S.grid_x * 20, S.grid_y * 20, dead)


class _Flat:
    """A flat byte view of a table behind a pointer (index 0 = the pointer's target)."""

    def __init__(self, m: Mem, ptr_va: int) -> None:
        """A part of the battle memory behind a pointer, used like a bytearray."""
        self.m, self.ptr = m, ptr_va

    def __getitem__(self, k):
        base = self.m.g32(self.ptr)
        if isinstance(k, slice):
            return bytes(self.m.b[base + k.start:base + k.stop])
        return self.m.b[base + k]

    def __setitem__(self, k: int, v: int) -> None:
        self.m.b[self.m.g32(self.ptr) + k] = v & 0xFF

    def __len__(self) -> int:
        return 8 * C.PLAYER_REC

    def __iter__(self):
        return (self[k] for k in range(len(self)))


class _PlayerBytes(_Flat):
    """The player table of the battle memory."""
    def __init__(self, m: Mem) -> None:
        super().__init__(m, G_PLAYERS)


__all__ = ['MemBattle', 's32', 'tdiv']
