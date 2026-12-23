# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the stack, strategic-combat and sphere-effect models (original/tools/combat.py, #105 part 4b) with made-up
numbers (no game data). The byte-exact comparison with the original routines is original/tools/oracle/check_stacks.py,
check_strategic.py and check_sphere.py; the last test runs short versions of them when the oracle venv (Unicorn) and the
owner's 1.31 EXE are present.
Run: py -3 -I -m unittest discover original/tools/tests
"""
import random
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS))
import combat as C  # noqa: E402


def battle(n_missiles=300):
    """A small synthetic battle."""
    r = C.Rules()
    r.weapons[28] = C.Weapon(kind=4)
    r.weapons[14] = C.Weapon(kind=1)
    r.weapons[20] = C.Weapon(kind=2, dmax=40)
    b = C.Battle(4, r, n_missiles=n_missiles)
    b.center_offsets = lambda i: (0, 0)
    b.facing16 = lambda x1, y1, x2, y2: 3
    return b


class Launch(unittest.TestCase):
    def test_record_is_filled_from_the_slot(self):
        b = battle()
        S = b.ships[1]
        S.owner, S.grid_x, S.grid_y = 2, 3, 4
        S.weapon_id[0], S.weapon_count[0], S.weapon_mods[0] = 14, 5, 0x20
        b.missile_speed = lambda w, m, o: 6
        log = []
        b.resolve_missile = lambda m, x, y: log.append((m, x, y))
        b.ships[2].grid_x, b.ships[2].grid_y = 10, 1
        b.launch_missile(1, 2, 0, 0)
        M = b.missiles[0]
        self.assertEqual((M.weapon, M.owner, M.ship, M.target, M.count, M.mods), (14, 2, 1, 2, 5, 0x20))
        self.assertEqual((M.x, M.y, M.flight, M.state, M.facing), (60, 80, 120, 1, 3))
        self.assertEqual(log, [(0, 200, 20)])

    def test_fighters_have_four_times_the_count(self):
        b = battle()
        S = b.ships[1]
        S.weapon_id[0], S.weapon_count[0] = 28, 3
        b.missile_speed = lambda w, m, o: 6
        b.resolve_missile = lambda m, x, y: None
        b.launch_missile(1, 2, 0, 0)
        self.assertEqual(b.missiles[0].count, 12)

    def test_no_free_record(self):
        b = battle(2)
        for M in b.missiles:
            M.weapon = 14
        b.ships[1].weapon_id[0] = 14
        b.launch_missile(1, 2, 0, 0)
        self.assertEqual(b.next_missile_id(), -1)


class Flight(unittest.TestCase):
    def test_step_toward_longer_axis(self):
        self.assertEqual(C.Battle.step_toward(0, 0, 100, 50, 10), (10, 5))
        self.assertEqual(C.Battle.step_toward(0, 0, -20, -80, 8), (-2, -8))

    def test_arrived_returns_one(self):
        b = battle()
        M = b.missiles[0]
        M.weapon, M.x, M.y, M.target_is_missile = 14, 40, 40, 1
        self.assertEqual(b.move_missile(0, 40, 40, 5), 1)

    def test_moves_and_flight_shrinks(self):
        b = battle()
        M = b.missiles[0]
        M.weapon, M.x, M.y, M.flight, M.target_is_missile = 14, 0, 0, 100, 1
        b.ordnance = [100] * 16
        self.assertEqual(b.move_missile(0, 100, 0, 30), 0)
        self.assertEqual((M.x, M.flight), (30, 70))

    def test_never_overshoots_by_more_than_three(self):
        b = battle()
        M = b.missiles[0]
        M.weapon, M.x, M.y, M.flight, M.target_is_missile = 14, 0, 0, 100, 1
        b.move_missile(0, 10, 0, 50)
        self.assertEqual(M.x, 7)


class Removal(unittest.TestCase):
    def test_stacks_aimed_at_a_removed_stack_pick_a_new_target(self):
        b = battle()
        calls = []
        b.retarget_missile = lambda m: calls.append(m)
        b.missiles[5].target, b.missiles[5].target_is_missile = 1, 1
        b.missiles[5].weapon = 14
        b.missiles[1].weapon = 14
        b.kill_missile_real(1)
        self.assertEqual(b.missiles[1].weapon, 0)
        self.assertEqual(calls, [])                      # the model calls its own retarget method, which found no ship

    def test_fighter_without_enemy_returns_to_its_launcher(self):
        b = battle()
        b.count = 1
        M = b.missiles[0]
        M.weapon, M.ship, M.target = 28, 1, 2
        b.ships[1].owner = 0
        b.retarget_real(0)
        self.assertEqual((M.target, M.target_is_missile), (1, 0))


class Formation(unittest.TestCase):
    def test_counts_pick_points(self):
        b = battle()
        b.rules.formation = [[(k * 2, k * 2 + 1) for k in range(8)] for _ in range(16)]
        b.missiles[0].facing = 0
        xs, ys = b.formation_points(0, 8)
        self.assertEqual(xs[:8], [0, 2, 4, 6, 8, 10, 12, 14])
        xs, ys = b.formation_points(0, 9)
        self.assertEqual(xs[:9], [0, 0, 2, 4, 6, 8, 10, 12, 14])
        b.stardate = 3
        xs, _ = b.formation_points(0, 3)
        self.assertEqual(xs[:3], [0, 6, 14])
        b.stardate = 4
        xs, _ = b.formation_points(0, 3)
        self.assertEqual(xs[:3], [0, 2, 10])
        self.assertEqual(b.formation_points(0, 12), ([0] * 9, [0] * 9))


class Strategic(unittest.TestCase):
    def test_monster_against_player_slot_removes_the_fleet(self):
        b = battle()
        b.num_stars = 40
        b.ship_tab[0x63] = 9                        # ship 0: owner 9 (a monster)
        b.ship_tab[0x81 + 0x63] = 8                 # ship 1: owner 8 (no player)
        removed = []
        b.sc_kill_ship = removed.append
        self.assertEqual(b.strategic_combat([0], 1, [1], 1, 5, -1, 0, 0), 1)
        self.assertEqual(removed, [1])
        b.ship_tab[0x63], b.ship_tab[0x81 + 0x63] = 8, 9
        removed.clear()
        self.assertEqual(b.strategic_combat([0], 1, [1], 1, 5, -1, 0, 0), -1)
        self.assertEqual(removed, [0])


class Sphere(unittest.TestCase):
    def test_ship_inside_the_radius_is_hit(self):
        b = battle()
        b.sphere_width = lambda kind: 40
        b.draw_xy = lambda i: (30, 0) if i == 2 else (300, 300)
        b.rules.weapons[0xD] = C.Weapon(kind=5, dmin=5, dmax=5)
        b.count = 4
        b.ordnance = [100] * 16
        for s in b.ships:
            s.structure_max = 100
            s.stasis_by = 0xFF
        b.sphere_effect(0, 20, 0, 2, 1)             # kind 2: damage straight to the structure
        self.assertEqual(b.ships[2].structure_damage, 5)
        self.assertEqual(b.ships[3].structure_damage, 0)


class OracleCheck(unittest.TestCase):
    def test_against_original(self):
        try:
            import unicorn  # noqa: F401
        except ImportError:
            self.skipTest("Unicorn not installed (oracle venv)")
        from oracle import check_combat, check_sphere, check_stacks, check_strategic
        exe = check_combat.default_exe()
        if not exe.is_file():
            self.skipTest("1.31 EXE not installed")
        for name, fn in check_stacks.CHECKS.items():
            w = check_combat.World(str(exe), n_missiles=check_stacks.N_STACKS)
            check_stacks.setup_world(w)
            total, bad = fn(w, 20, random.Random(name))
            self.assertEqual(bad, [], name)
        w = check_combat.World(str(exe))
        self.assertEqual(check_strategic.check_strategic(w, 20, random.Random("s"))[1], [])
        w = check_combat.World(str(exe), n_missiles=300)
        self.assertEqual(check_sphere.check_sphere(w, 20, random.Random("p"))[1], [])


if __name__ == "__main__":
    unittest.main()
