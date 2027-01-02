// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Single ship actions of a tactical battle for the tests (friend of sim::TacticalBattle).
#include <utility>

#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::sim {

// Passes on the private actions the tests call.
class TacticalTestAccess {
public:
    static void lose_defences(TacticalBattle& tb, int n) { tb.lose_defences(n); }
    static bool sphere_safe(TacticalBattle& tb, int i) { return tb.sphere_safe(i, 0xD); }
    static bool stacks_incoming(TacticalBattle& tb, int i) { return tb.stacks_incoming(i); }
    // ship i, dx pixels beside its place, fires its defence at stack m
    static void point_defence(TacticalBattle& tb, int i, int dx, int m) {
        const auto [ox, oy] = tb.center_offsets(i);
        tb.point_defence(i, tb.ships().u8(i, sf::grid_x) * 20 + ox + dx, tb.ships().u8(i, sf::grid_y) * 20 + oy, m);
    }
    static std::pair<int, int> planet_damage(TacticalBattle& tb, int dmg, int flags) {
        return tb.planet_damage(dmg, 0, flags);
    }
    static int move_ship(TacticalBattle& tb, int i, int x, int y) { return tb.move_ship(i, x, y); }
    static void turn_to_face(TacticalBattle& tb, int i, int x, int y) { tb.turn_to_face(i, x, y); }
    static void move_stacks(TacticalBattle& tb, int side) { tb.move_stacks(side); }
    static void snap_view(TacticalBattle& tb, int x, int y) { tb.snap_view(x, y); }
    static void cloak(TacticalBattle& tb, int i, int change) { tb.tell_cloak(i, change); }
    static void raid(TacticalBattle& tb, int i, int t, int marines) { tb.combat().resolve_raid(i, t, marines); }
    static void capture(TacticalBattle& tb, int i, int t, int marines) {
        tb.combat().resolve_capture(i, t, marines, tb.ships().u8(t, sf::grid_x) * 20,
                                    tb.ships().u8(t, sf::grid_y) * 20);
    }
    // Ship t changes sides, as after a won fight on board.
    static void take(TacticalBattle& tb, int t) { tb.take_ship(t, 0, 0); }
    // Parts of a battle the repairs of damage and special weapons change (damage_fixes_test.cpp).
    static void blast(TacticalBattle& tb, int i, int kind, int units) {
        tb.sphere_fx(i, tb.ships().u8(i, sf::grid_x) * 20, tb.ships().u8(i, sf::grid_y) * 20, kind, units);
    }
    // The black holes of the side counted first (0) or second (1) in a round.
    static void black_holes(TacticalBattle& tb, int phase) { tb.black_holes(phase); }
    // What the computer expects of `units` of a stack weapon at ship t.
    static int expected_stack(TacticalBattle& tb, int t, int weapon, int units, int owner) {
        return tb.expected_stack_damage(t, weapon, units, 0, owner, 0);
    }
    // Fire one mount through the normal stack launch path.
    static void launch(TacticalBattle& tb, int ship, int target) { tb.launch_missile(ship, target, 0, 0); }
    // What the computer sees in the missiles and fighters of a side, and in what they leave of the enemy's beams.
    static std::pair<int, int> stack_strength(TacticalBattle& tb, int side) { return tb.stack_strength(side); }
    // 1 = the computer thinks the missiles and fighters on their way to ship t destroy it.
    static int overkill(TacticalBattle& tb, int t) { return tb.overkill(t); }
    static int expected_slot(TacticalBattle& tb, int a, int t, int band) {
        return tb.expected_slot_damage(a, 0, t, 0, band, false);
    }
    static int average_kills(TacticalBattle& tb, int ship, int weapon, int shots, int stack) {
        return tb.avg_kills(ship, 0, 3, weapon, shots, stack);
    }
    static Combat& combat(TacticalBattle& tb) { return tb.combat(); }
    static int defence_range(TacticalBattle& tb, int ship) { return tb.max_defence_range(ship); }
    static void overwatch(TacticalBattle& tb, int mover, int x, int y) { tb.overwatch(mover, x, y, x, y); }
    static int retreat_blocked(TacticalBattle& tb, int side) { return tb.dissipator_present(side); }
    static void bombard(TacticalBattle& tb) { tb.bombard_planet(); }
    // The stack the computer would shoot at with ship i, -1 none.
    static int stack_aimed_at(TacticalBattle& tb, int i) { return tb.stack_fire_target(i).first; }
    // Stack m has reached ship t.
    static void strike(TacticalBattle& tb, int m, int t) {
        tb.fighter_attack(m, t, tb.ships().u8(t, sf::grid_x) * 20, tb.ships().u8(t, sf::grid_y) * 20, 0);
    }
    static void new_target(TacticalBattle& tb, int m) { tb.retarget_missile(m); }
    static void round_begins(TacticalBattle& tb) { tb.round_begin(); }
    // The attacker's turn; with ship initiative that of all ships.
    static bool side_begins(TacticalBattle& tb) { return tb.side_begin(tb.state().combat.attacker_player, 0); }
    static void turn_begins(TacticalBattle& tb, int i) { tb.turn_start(i); }
    static int stack_step(TacticalBattle& tb, int stack, int x, int y, int step) {
        return tb.move_missile(stack, x, y, step);
    }
    // Steps until stack m, dx pixels beside the middle of ship t, has arrived there (at most 100).
    static int steps_to_hit(TacticalBattle& tb, int m, int t, int dx, int step) {
        const auto [ox, oy] = tb.center_offsets(t);
        const int cx = tb.ships().u8(t, sf::grid_x) * 20 + ox;
        const int cy = tb.ships().u8(t, sf::grid_y) * 20 + oy;
        tb.stacks().w16(m, mf::x, cx + dx);
        tb.stacks().w16(m, mf::y, cy);
        int n = 1;
        while (n < 100 && (tb.move_missile(m, cx, cy, step) & 0xFF) == 0) {
            ++n;
        }
        return n;
    }
    static void turn_start(TacticalBattle& tb, int i) { tb.turn_start(i); }
    // TacticalBattle::play without ship initiative, but `before(owner)` is told whose ship acts next. Returns the
    // winner check of the last round, 0 when there was none after max_rounds.
    template <class F>
    static int play(TacticalBattle& tb, int max_rounds, F before) {
        using Stage = TacticalBattle::Stage;
        tb.s_.auto_attacker = tb.s_.auto_defender = 1;
        for (int rounds = 0; rounds < max_rounds && !tb.stopped();) {
            if (tb.stage_ == Stage::round_start) {
                tb.round_result_ = 0;
                tb.round_begin();
            } else if (tb.stage_ == Stage::ships) {
                before(tb.ships().u8(tb.s_.current, sf::owner));
                (void)tb.step();  // one ship, or the end of the side's turn
            } else if (tb.part_ == 4) {
                tb.round_finish();
                ++rounds;
                if (tb.round_result_ != 0) {
                    return tb.round_result_;
                }
            } else if (tb.part_ > 0 && tb.winner() != 0) {
                if (tb.part_ == 1) {
                    tb.after_part();
                } else {
                    tb.part_ = 4;
                }
            } else {
                tb.s_.fleet_aim = -1;
                if (tb.side_begin(tb.part_ % 2 == 0 ? tb.first_side() : tb.second_side(), tb.part_ / 2)) {
                    tb.stage_ = Stage::ships;
                } else if (!tb.stopped()) {
                    tb.after_part();
                }
            }
        }
        return 0;
    }
    // 1 = the computer would blow ship i up now.
    static int self_destruct(TacticalBattle& tb, int i) { return tb.self_destruct(i); }
    static int turn_direction(int from, int to) { return TacticalBattle::turn_direction(from, to); }
    static int fire_ship(TacticalBattle& tb, int i, int t) {
        const auto at = [&tb](int k, int field) { return tb.ships().u8(k, field) * 20; };
        return tb.fire_ship(i, at(i, sf::grid_x), at(i, sf::grid_y), t, at(t, sf::grid_x), at(t, sf::grid_y), 0);
    }
    // ship i fires its slots at missile or fighter stack m
    static int fire_at_stack(TacticalBattle& tb, int i, int m) {
        return tb.fire_ship(i, tb.ships().u8(i, sf::grid_x) * 20, tb.ships().u8(i, sf::grid_y) * 20, m,
                            tb.stacks().i16(m, mf::x), tb.stacks().i16(m, mf::y), 1);
    }
};

}  // namespace openmoo2::sim
