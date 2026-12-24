# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the combat model (original/tools/combat.py) with made-up component numbers (no game data).

The byte-exact comparison with the original routines is original/tools/oracle/check_combat.py; the last test
runs a short version of it when the oracle venv (Unicorn) and the owner's 1.31 EXE are present.
Run: py -3 -I -m unittest discover original/tools/tests
"""
import random
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS))
import combat as C  # noqa: E402


class FixedRng:
    """Returns the queued values for rnd(n) (checks that each is within 1..n), then n (the highest roll: a hit
    lands on the structure when no system has points)."""

    def __init__(self, values):
        self.values = list(values)
        self.state = 0

    def rnd(self, n):
        """Returns the scripted values and records the requests."""
        v = self.values.pop(0) if self.values else n
        assert 1 <= v <= n, (v, n)
        return v


def battle(n=4, rng_values=()):
    """A small synthetic battle."""
    rules = C.Rules()
    rules.weapons[3] = C.Weapon(kind=0, flags=0, dmin=1, dmax=4)
    rules.weapons[9] = C.Weapon(kind=0, flags=0, dmin=5, dmax=20)
    rules.weapons[27] = C.Weapon(kind=0, flags=0x402, dmin=100, dmax=100)
    b = C.Battle(n, rules, n_missiles=2)
    b.rng = FixedRng(rng_values)
    for i, s in enumerate(b.ships):
        s.owner = i % 2
        s.stasis_by = s.black_hole_by = s.tractor_target = 0xFF
        s.marines = 0xFF
        s.structure_max = 100
        s.drive, s.drive_max, s.drive_hp, s.base_speed = 1, 10, 10, 6
    return b


class GeometryAndTables(unittest.TestCase):
    def test_distance_and_band(self):
        self.assertEqual(C.grid_distance(0, 0, 6, 2), 7)        # 6 + 2 / 2
        self.assertEqual(C.grid_distance(0, 0, 3, 3), 4)        # 3 + 3 / 2
        self.assertEqual([C.range_band(d) for d in (0, 1, 3, 4, 6, 7)], [0, 1, 1, 2, 2, 3])

    def test_facing(self):
        self.assertEqual([C.Battle.facing_shield(b) for b in (0, 45, 46, 135, 136, 225, 226, 315, 316)],
                         [0, 0, 3, 3, 2, 2, 1, 1, 0])

    def test_beam_modifiers(self):
        b = battle()
        self.assertEqual(b.beam_modifiers(1, 4, 0, 3), (-30, 70))       # band 4: -30 to hit, 70 % damage
        self.assertEqual(b.beam_modifiers(1, 4, 2, 3), (-10, 140))      # long mount: band 2, +50 %
        self.assertEqual(b.beam_modifiers(1, 3, 4, 3), (-30, 0))        # defence mount: band 6, +25, -50 %
        self.assertEqual(b.beam_modifiers(1, 8, 0x20, 3), (-85, 100))   # no dissipation
        C.set_bit(b.ships[1].specials, C.SP_RANGE_THIRD)
        self.assertEqual(b.beam_modifiers(1, 8, 0, 3)[0], -10)          # band 8 / 3 = 2


class BeamFire(unittest.TestCase):
    def test_variable_damage(self):
        # weapon 9: 5..20 at band 0: threshold 40; roll 70 with attack = defence: 5 + 16 x 30 / 60 = 13
        b = battle(rng_values=[70])
        flags, done, shield, refl = b.beam_fire(1, 2, 9, 0, 0)
        self.assertEqual((flags, done), (2, 13))
        self.assertEqual(b.ships[2].structure_damage, 13)

    def test_miss_and_auto_hit(self):
        b = battle(rng_values=[39])
        self.assertEqual(b.beam_fire(1, 2, 9, 0, 0)[1], 0)              # 39 < 40: miss
        b = battle(rng_values=[96])
        b.ships[1].beam_attack = -500
        self.assertEqual(b.beam_fire(1, 2, 9, 0, 0)[1], 20)             # above 95 always hits for the maximum

    def test_always_max_flag(self):
        b = battle(rng_values=[1])
        self.assertEqual(b.beam_fire(1, 2, 27, 0, 0)[1], 100)

    def test_auto_fire_three_shots(self):
        b = battle(rng_values=[100, 100, 100])
        self.assertEqual(b.beam_fire(1, 2, 3, 0x80, 0)[1], 12)


class ShipDamage(unittest.TestCase):
    def test_shield_level_and_facing_points(self):
        b = battle()
        t = b.ships[2]
        t.shield_type, t.shield_hp = 3, 10                              # level 5 in the default rules
        t.shield_facing[0] = 4
        flags, done, taken = b.ship_damage(2, 12, 0, 0, 0, 0, 0, 0)
        self.assertEqual((done, taken, t.shield_facing[0], t.structure_damage), (3, 4, 0, 3))

    def test_quarter_and_armour(self):
        b = battle()
        t = b.ships[2]
        C.set_bit(t.specials, C.SP_DAMAGE_QUARTER)
        t.armour = 5
        b.ship_damage(2, 30, 0, 0, 0, 0, 0, 0)                          # 30 / 4 = 7: 5 on armour, 2 structure
        self.assertEqual((t.armour, t.structure_damage), (0, 2))

    def test_energy_store_takes_a_quarter(self):
        b = battle()
        t = b.ships[2]
        C.set_bit(t.specials, C.SP_ENERGY_STORE)
        self.assertEqual(b.ship_damage(2, 3, 0, 0, 0, 0, 0, 0)[1], 2)  # at least 1 is stored
        self.assertEqual(t.absorbed_energy, 1)


class TurnEffects(unittest.TestCase):
    def test_recharge(self):
        b = battle()
        s = b.ships[1]
        s.shield_type, s.shield_hp, s.shield_max = 1, 5, 10
        for f, v in enumerate((10, 0, 9, 10)):
            s.shield_facing[f] = v
        b.recharge_shields()                                            # 30 % of 10 = 3 points
        self.assertEqual(list(s.shield_facing), [10, 2, 10, 10])

    def test_anti_missile_chances(self):
        self.assertEqual([C.s16(70 - (C.tdiv((r + 2) * 10, 3) - 1)) - 1 for r in range(7)],
                         [64, 60, 57, 54, 50, 47, 44])

    def test_slowing_beams(self):
        b = battle()
        b.ships[1].hull_class = 2                                       # needs 3 beams to stop
        o = b.ships[2]
        o.tractor_target, o.weapon_id[0], o.weapon_count[0] = 1, C.W_SLOWING, 2
        self.assertEqual(b.current_speed(1), 2)                         # 6 - 2 x 6 / 3
        o.weapon_count[0] = 3
        self.assertEqual(b.current_speed(1), 0)


class AutoResolve(unittest.TestCase):
    def test_damage_and_death(self):
        b = battle()
        q = b.q[1]
        q.shield, q.hit_points, q.damage = 2, 20, 0                     # level 3
        b.q_damage(1, 10)
        self.assertEqual((q.damage, q.state), (7, 0))
        q.shield = 7
        b.q_damage(1, 60)
        self.assertEqual((q.damage, q.state), (22, 1))


class Minefield(unittest.TestCase):
    def test_strikes_by_hull_class_and_keeps_the_shield(self):
        b = battle(n=4, rng_values=[20, 1, 21, 20, 201])                # hit (75 points), missed, hit (275 points)
        b.rules.net_chance = [20] * 9
        b.attacker_count = 3
        for i in (1, 2, 3):
            b.q[i].shield, b.q[i].hit_points = 5, 100
        self.assertEqual(b.q_minefield(), 0)
        self.assertEqual([(q.damage, q.state, q.shield) for q in b.q[1:4]], [(75, 0, 5), (0, 0, 5), (275, 2, 5)])
        self.assertEqual(b.attacker_count, 2)

    def test_tells_when_nobody_is_left(self):
        b = battle(n=2, rng_values=[100, 201])
        b.rules.net_chance = [100] * 9
        b.attacker_count, b.q[1].hit_points = 1, 100
        self.assertEqual((b.q_minefield(), b.attacker_count), (1, 0))


class PlanetAndRounds(unittest.TestCase):
    def test_colony_damage_removes_defences_in_order(self):
        b = battle(3)
        b.colony_slot = 1
        b.colony_flags = 0b0111                       # defences 1, 2 and 4 standing
        b.q[0].state, b.q[0].damage, b.q[0].missile_defence = 0, 130, 50
        strengths = {0x2A: 30, 0x1A: 40, 0x1B: 20}
        b.remove_building = lambda colony, kind: strengths[kind]
        b.q_colony_damage()
        # 130 -> 100 (bit 4, kind 0x2a), -> 60 (bit 1), -> 40 (bit 2, defence -10), remainder 40 % 20 = 0
        self.assertEqual((b.q[0].damage, b.colony_flags, b.q[0].missile_defence, b.q[0].state), (0, 0, 40, 1))

    def test_round_loop_ends_when_a_side_is_gone(self):
        b = battle(3)
        b.count, b.attacker_count = 3, 1
        b.attacker_player = 0
        for i, q in enumerate(b.q):
            q.owner, q.state, q.hit_points, q.damage = i % 2, 0, 10, 0
        b.q[0].owner = 1
        b.q[0].state = 2
        b.q[1].owner, b.q[2].owner = 0, 1
        b.q[1].state = b.q[2].state = 0
        b.q[2].damage = 10                                # already at its hit points: dies after the first round
        b.q[2].state = 1
        self.assertEqual(b.q_rounds(5), 1)                # attacker 1, defender 0 after the round
        self.assertEqual((b.turn, b.q[2].state), (1, 2))

    def test_battery_hits_are_lost_without_a_strongest_enemy(self):
        b = battle(3)
        b.count, b.attacker_count, b.attacker_player, b.colony_flags, b.turn = 2, 1, 0, 4, 49
        b.colony_slot = 0
        b.remove_building = lambda colony, kind: 40
        for i, q in enumerate(b.q):
            q.owner, q.state, q.hit_points, q.damage, q.shield = 1 - i % 2, 0, 1000, 0, 0
            q.missile_weapon = q.beam_weapon = q.special_weapon = q.bomb_weapon = 0
        b.q[1].hit_points, b.q[1].damage = 50, 60         # came worn out, but nothing has hit it yet
        self.assertEqual(b.q_target_strongest(0), -1)
        self.assertEqual(b.q_rounds(100), -1)             # both sides are left after round 50
        self.assertEqual((b.q[1].damage, b.q[1].state), (60, 0))

    def test_planet_hit_through_defences(self):
        b = battle(3)
        P = b.ships[0]
        P.owner, P.shield_facing[0], P.shield_facing[1], P.structure_damage = 0, 4, 2, 0
        b.best_armour = lambda owner: 1
        b.armour_bonus = [0, 0, 0, 0, 0, 0, 0]            # 100 points per defence kind destroyed
        b.colony_slot = -1
        b.planet_defences = lambda: 1                     # defences standing: reduced by the barrier (4)
        P.shield_type = 1
        self.assertEqual(b.planet_damage_real(10, 0, 0), (6, 1))
        self.assertEqual(P.structure_damage, 6)
        b.planet_defences = lambda: 0                     # no defences: the shield (2) takes its part, no structure hit
        P.shield_type = 0
        self.assertEqual(b.planet_damage_real(10, 0, 0), (8, 0))


class SpecialWeaponsFightersLeaders(unittest.TestCase):
    def test_leader_bonuses_keep_the_largest_available(self):
        b = battle(2)
        b.officer_level = lambda o: o          # level = officer number
        b.leaders[1].skills_a, b.leaders[2].skills_a = 0x40, 0x80        # helm: plain, improved
        b.leaders[2].skills_b = 0x08                                      # ordnance improved
        b.leaders[3].skills_a = 0x40
        b.leaders[3].unavailable = 1                                      # not available: ignored
        for ship, leader in enumerate((1, 2, 3, -1)):
            import struct
            struct.pack_into("<h", b.ship_tab, ship * 0x81 + 0x74, leader)
        self.assertEqual(b.leader_combat_bonuses([0, 1, 2, 3], 4, [0, 0, 0, 0, 0]), [22, 22, 0, 0, 0])
        self.assertEqual(b.leader_combat_bonuses([0, 1, 2, 3], 1, [20, 0, 0, 0, 0]), [20, 0, 0, 0, 0])

    def test_gyro_adds_structure_damage_up_to_the_maximum(self):
        b = battle(3, [1, 2])
        b.rules.weapons[0x22] = C.Weapon(kind=5, flags=0, dmin=1, dmax=4)
        b.ordnance = [100] * 16
        T = b.ships[2]
        T.hull_class, T.structure_max, T.structure_damage = 1, 5, 0
        b.special_gyro(1, 2, 2)          # rolls 1 and 2 -> (1 + 2) x (hull class + 1) = 6, capped at 5
        self.assertEqual(T.structure_damage, 5)

    def test_hold_branch_keeps_shots_when_no_hold_was_made(self):
        b = battle(3)
        A = b.ships[1]
        A.weapon_id[0], A.weapon_shots[0] = C.W_SLOWING, 3
        b.special_weapon(1, 0, 0, 2, 0, 0)           # held target: speed recomputed, shots cleared
        self.assertEqual((A.tractor_target, A.weapon_shots[0]), (2, 0))
        A.tractor_target, A.weapon_shots[0] = 0xFF, 0
        b.special_weapon(1, 0, 0, 2, 0, 0)           # no shots: no hold, no hold target: the slot is left alone
        self.assertEqual((A.tractor_target, A.weapon_shots[0]), (0xFF, 0))

    def test_fighter_bomb_damage_formula(self):
        b = battle(3, [50, 50])
        b.rules.weapons[7] = C.Weapon(kind=3, flags=0, dmin=10, dmax=20)
        b.fighter_bomb_weapon[0] = 7
        calls = []
        b.ship_damage = lambda t, d, f, m, w, dbl, byp, drv: (calls.append((t, d, f, m, w)), (2, d, 0))[1]
        b.missiles[0].count, b.missiles[0].ship, b.missiles[0].target = 2, 0, 2
        b.ships[0].owner = 0
        self.assertEqual(b.fighter_bomb(0, 3), (30, 0))
        self.assertEqual(calls[0], (2, (100 // 20 + 50) * 10 // 100 + 10, 3, 0, 0))     # 15

    def _fighter_battle(self, weapon, shots):
        """A battle with fighters of the given weapon."""
        b = battle(4)
        b.rules.weapons[weapon] = C.Weapon(kind=4, flags=0, dmin=1, dmax=1)
        b.fighter_beam_weapon[0] = 3
        b.fighter_bomb_weapon[0] = 9
        M = b.missiles[0]
        M.weapon, M.owner, M.ship, M.target, M.target_is_missile = weapon, 0, 1, 2, 0
        M.count, M.shots, M.state = 3, shots, 1
        b.ships[2].shield_facing[0], b.ships[2].shield_facing[1] = 9, 4
        b.ships[2].shield_facing[2], b.ships[2].shield_facing[3] = 4, 7
        log = []
        b.fighter_beam = lambda m, f, am: (log.append(("beam", f)), (0, 0))[1]
        b.fighter_bomb = lambda m, f: (log.append(("bomb", f)), (0, 0))[1]
        b.capture = lambda *a: log.append(("capture",) + a)
        b.kill_missile = lambda m: log.append(("kill", m))
        b.retarget_missile = lambda m: log.append(("retarget", m))
        return b, log

    def test_weakest_shield_is_first_lowest_below_200(self):
        b, _ = self._fighter_battle(31, 2)
        self.assertEqual(b.weakest_shield(2), 1)
        for f in range(4):
            b.ships[2].shield_facing[f] = 250
        self.assertEqual(b.weakest_shield(2), 0)

    def test_fighter_weapon_31_beam_uses_a_shot_and_no_bomb(self):
        b, log = self._fighter_battle(31, 2)
        b.resolve_missile(0, 5, 6)
        self.assertEqual(log, [("beam", 1)])
        self.assertEqual((b.missiles[0].shots, b.missiles[0].state), (1, 0))

    def test_fighter_weapon_29_beam_free_then_bomb(self):
        b, log = self._fighter_battle(29, 2)
        b.resolve_missile(0, 5, 6)
        self.assertEqual(log, [("beam", 1), ("bomb", 1)])
        self.assertEqual(b.missiles[0].shots, 1)

    def test_fighter_weapon_30_only_bombs_and_capture_28_boards(self):
        b, log = self._fighter_battle(30, 1)
        b.resolve_missile(0, 5, 6)
        self.assertEqual(log[0], ("bomb", 1))
        b, log = self._fighter_battle(28, 1)
        b.resolve_missile(0, 5, 6)
        self.assertEqual(log[0], ("capture", 1, 2, 3, 5, 6))

    def test_fighters_without_shots_fly_home_unless_capture(self):
        b, log = self._fighter_battle(31, 1)
        b.ships[1].owner = 0
        b.resolve_missile(0, 5, 6)
        self.assertEqual((b.missiles[0].state, b.missiles[0].target), (1, 1))     # back to the launcher
        b, log = self._fighter_battle(28, 1)
        b.ships[1].owner = 0
        b.resolve_missile(0, 5, 6)
        self.assertEqual(log[-1], ("kill", 0))

    def test_fighters_with_shots_left_retarget_at_an_undefended_planet(self):
        b, log = self._fighter_battle(31, 3)
        b.missiles[0].target = 0
        b.resolve_missile(0, 5, 6)
        self.assertIn(("retarget", 0), log)

    def test_weapon_range_and_target_rules(self):
        b = battle(4)
        b.rules.weapons[4] = C.Weapon(kind=3)
        b.rules.weapons[0x21] = C.Weapon(kind=5)
        b.ships[1].weapon_id[0], b.ships[1].weapon_mods[0] = 3, 0
        b.range_to_ship = lambda a, t: 8
        self.assertEqual(b.weapon_in_range(0, 1, 2, 0), 1)
        b.range_to_ship = lambda a, t: 9
        self.assertEqual(b.weapon_in_range(0, 1, 2, 0), 0)
        b.ships[1].weapon_mods[0] = 2                     # a long-range mount halves the band
        self.assertEqual(b.weapon_in_range(0, 1, 2, 0), 1)
        self.assertEqual(b.target_legal(4, 0, 2, 0), 0)    # a bomb only at the planet slot
        self.assertEqual(b.target_legal(4, 0, 0, 0), 1)
        self.assertEqual(b.target_legal(0x21, 0, 2, 0), 0)


class OracleCheck(unittest.TestCase):
    def test_against_original(self):
        try:
            import unicorn  # noqa: F401
        except ImportError:
            self.skipTest("Unicorn not installed (oracle venv)")
        from oracle import check_combat
        exe = check_combat.default_exe()
        if not exe.is_file():
            self.skipTest("1.31 EXE not installed")
        for name, fn in check_combat.CHECKS.items():
            w = check_combat.World(str(exe))
            total, bad = fn(w, 50, random.Random(name))
            self.assertEqual(bad, [], name)


if __name__ == "__main__":
    unittest.main()
