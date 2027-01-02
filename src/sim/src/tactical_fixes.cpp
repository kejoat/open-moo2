// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Repairs of the original's faults of movement, boarding and display in a battle (docs/re/original-bugs.md 2.5). Each
// does something only with its option of TacticalOptions; without it the original's rule stays as it is.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::sim {

// The mod's radius, or half the width of the corresponding effect picture.
int TacticalBattle::blast_radius(int kind, bool is_stack) const {
    if (kind < 0 || kind >= static_cast<int>(pictures_.size())) {
        return 0;
    }
    const auto index = static_cast<std::size_t>(kind);
    const int own = (is_stack ? r_.blast_stacks : r_.blast_ships)[index];
    return own == 0 ? pictures_[index].width / 2 : own;
}

// Whether the blast reaches the target. An explicit radius also governs aiming with the legacy reach option off.
std::optional<bool> TacticalBattle::blast_reaches(int w, int i, int t, bool is_stack) const {
    const int kind = w == 0x2C ? 0 : w == 0x24 ? 1 : w == 0x0D ? 2 : -1;
    if (kind < 0) {
        return std::nullopt;
    }
    const auto index = static_cast<std::size_t>(kind);
    const int own = (is_stack ? r_.blast_stacks : r_.blast_ships)[index];
    if (own == 0 && (!options_.sphere_reach || pictures_[index].width <= 0)) {
        return std::nullopt;
    }
    return in_blast_radius(kind, i, t, is_stack);
}

bool TacticalBattle::in_blast_radius(int kind, int source, int target, bool is_stack) const {
    const RecordTable& S = ships();
    const auto middle = [&](int ship) {
        const auto [ox, oy] = center_offsets(ship);
        return std::pair<int, int>{S.u8(ship, sf::grid_x) * 20 + ox, S.u8(ship, sf::grid_y) * 20 + oy};
    };
    const auto [x, y] = middle(source);
    const auto [tx, ty] =
        is_stack ? std::pair<int, int>{stacks().i16(target, mf::x), stacks().i16(target, mf::y)} : middle(target);
    const std::int64_t dx = tx - x, dy = ty - y, half = blast_radius(kind, is_stack);
    return dx * dx + dy * dy <= half * half;
}

// The planet's side in squares: 3, 4, 6, 7 or 8 by its size.
int TacticalBattle::planet_cells() const {
    return std::max(center_offsets(0).first / 10, 1);
}

// fix.combat.jump_reach: whether ship i may jump to the cell; without the option always (the callers' rules decide).
bool TacticalBattle::jump_reaches(int i, int x, int y) const {
    constexpr int kJumpCells = 20;  // by the game's own help
    return !options_.jump_reach || (std::abs(ships().u8(i, sf::grid_x) - x) <= kJumpCells &&
                                    std::abs(ships().u8(i, sf::grid_y) - y) <= kJumpCells);
}

// fix.combat.jump_breaks_beam: after a jump of ship i its holding beam, and those that hold it, let go out of reach.
void TacticalBattle::release_far_beams(int i) {
    const int reach = r_.tractor_reach[0];  // as after a flight (move_ship)
    if (!options_.jump_breaks_beam) {
        return;
    }
    RecordTable& S = ships();
    for (int j = 0; j < count(); ++j) {
        const int held = S.u8(j, sf::tractor_target);
        if (held != 0xFF && (j == i || held == i) && S.u8(j, sf::removed) == 0 && range_to_ship(j, held) > reach) {
            S.w8(j, sf::tractor_target, 0xFF);
            OPENMOO2_LOG_DEBUG("sim", "jump: the beam of ship {} lets ship {} go", j, held);
        }
    }
}

// fix.combat.ship_without_shots: whether a ship without move points and loaded shots should still wait for an order: it
// has no weapon that could ever fire again (so it may want to leave), or it can board somebody now.
bool TacticalBattle::still_of_use(int i) {
    constexpr int kBoarded = 1;  // bit of flag_48
    if (!options_.stay_without_shots) {
        return false;
    }
    if (out_of_ammo(i) != 0) {
        return true;
    }
    if (flag48(i, kBoarded) != 0) {
        return false;
    }
    for (int t = 1; t < count(); ++t) {
        if (check_board({TacticalOrder::Kind::raid, t, 1}) == TacticalRefusal::none) {
            return true;
        }
    }
    return false;
}

// The facing ship i gets to when it turns towards `facing` with the move points it has (as turn_to_facing pays).
int TacticalBattle::payable_facing(int i, int facing) const {
    const int now = ships().u8(i, 0x23);
    const int per = turn_cost(i);
    const int apart = std::abs(now - facing);
    const int left = ships().i16(i, sf::moves_left);
    if (per == 0 || std::min(apart, 16 - apart) * per <= left) {
        return facing;
    }
    return ((now + turn_direction(now, facing) * ((left + per - 1) / per)) % 16 + 16) % 16;
}

bool TacticalBattle::stacks_chased() const {
    for (int k = 0; k < kTacticalStacks; ++k) {
        if (stacks().i16(k, mf::weapon) > 0 && stacks().u8(k, mf::target_is_stack) != 0) {
            return true;
        }
    }
    return false;
}

// A trial turn or flight puts back the stacks that follow the ship, but not the fighters that follow those stacks, nor
// what they shoot: with such fighters it runs on a copy, and nobody is told of it.
std::pair<int, int> TacticalBattle::try_turn(int i, int f) {
    if (!stacks_chased()) {
        return rotate_until_impact(i, f);
    }
    TacticalState copy = s_;
    return TacticalBattle(copy, r_, t_, pictures_, options_).rotate_until_impact(i, f);
}

TacticalBattle::Impact TacticalBattle::try_flight(int i, int ex, int ey) {
    if (!stacks_chased()) {
        return impact_test(i, ex, ey);
    }
    TacticalState copy = s_;
    return TacticalBattle(copy, r_, t_, pictures_, options_).impact_test(i, ex, ey);
}

// The player turns ship i towards cell (x, y). fix.combat.turn_missile_warning: the turn stops before a missile hits,
// as a flight does; once the player has waved the warning aside, the next turn goes all the way.
void TacticalBattle::human_turn(int i, int x, int y) {
    constexpr int kOff = 0, kOn = 1, kWavedAside = 2;  // the word of the missile warning
    const RecordTable& S = ships();
    const int before = S.u8(i, 0x23);
    if (!options_.turn_warning || s_.impact_test != 1 || S.i16(i, sf::moves_left) == 0) {
        turn_to_face(i, x, y);
        return;
    }
    const int wanted = payable_facing(i, facing16(S.u8(i, sf::grid_x), S.u8(i, sf::grid_y), x, y));
    if (s_.step_word != kWavedAside && wanted != before) {
        if (const auto [hit, facing] = try_turn(i, wanted); hit != 0) {
            OPENMOO2_LOG_DEBUG("sim", "turn: ship {} stops at facing {} of {}, a missile would hit", i, facing, wanted);
            if (facing != before) {
                if (s_.fast_forward == 0) {
                    tell({.kind = TacticalEvent::Kind::turn_begin, .ship = i});
                }
                turn_to_facing(i, facing);
            }
            s_.step_word = kOn;
            s_.refresh = 1;  // the warning stands in the panel
            return;
        }
    }
    turn_to_face(i, x, y);
    if (S.u8(i, 0x23) != before) {
        s_.step_word = kOff;
    }
}

int stack_facing_shown(const TacticalState& state, const RecordTable& stacks, int stack) {
    const RecordTable& K = stacks;
    const RecordTable& S = state.combat.ships;
    const int stored = K.u8(stack, mf::facing);
    const int target = K.i16(stack, mf::target);
    if (!state.true_signs || K.i16(stack, mf::weapon) <= 0) {
        return stored;
    }
    int x = 0;
    int y = 0;
    if (K.u8(stack, mf::target_is_stack) != 0) {
        if (target < 0 || target >= kTacticalStacks || K.i16(target, mf::weapon) <= 0) {
            return stored;
        }
        x = K.i16(target, mf::x);
        y = K.i16(target, mf::y);
    } else {
        if (target <= 0 || target >= state.combat.count) {  // the planet never moves
            return stored;
        }
        const int hull = S.u8(target, sf::hull_class);
        const int middle = hull == 0 ? 10 : hull <= 2 ? 20 : 30;
        x = S.u8(target, sf::grid_x) * 20 + middle;
        y = S.u8(target, sf::grid_y) * 20 + middle;
    }
    if (x == K.i16(stack, mf::x) && y == K.i16(stack, mf::y)) {
        return stored;
    }
    const int way = TacticalBattle::facing16(K.i16(stack, mf::x), K.i16(stack, mf::y), x, y);
    const int off = std::abs(way - stored) % 16;
    return std::min(off, 16 - off) > 1 ? way : stored;
}

}  // namespace openmoo2::sim
