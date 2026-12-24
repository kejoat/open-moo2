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

namespace openmoo2::sim {  // fix.combat.sphere_reach: whether the blast of weapon w round ship i reaches the target,
                           // measured as the blast itself
// is; nothing for other weapons, without the option, or when the size of the blast is not known.
std::optional<bool> TacticalBattle::blast_reaches(int w, int i, int t, bool is_stack) const {
    const int kind = w == 0x2C ? 0 : w == 0x24 ? 1 : w == 0x0D ? 2 : -1;
    if (!options_.sphere_reach || kind < 0 || pictures_[static_cast<std::size_t>(kind)].width <= 0) {
        return std::nullopt;
    }
    const RecordTable& S = ships();
    const auto middle = [&](int ship) {
        const auto [ox, oy] = center_offsets(ship);
        return std::pair<int, int>{S.u8(ship, sf::grid_x) * 20 + ox, S.u8(ship, sf::grid_y) * 20 + oy};
    };
    const auto [x, y] = middle(i);
    const auto [tx, ty] = is_stack ? std::pair<int, int>{stacks().i16(t, mf::x), stacks().i16(t, mf::y)} : middle(t);
    const std::int64_t dx = tx - x, dy = ty - y, half = pictures_[static_cast<std::size_t>(kind)].width / 2;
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
    constexpr int kBeamReach = 4;  // as after a flight (move_ship)
    if (!options_.jump_breaks_beam) {
        return;
    }
    RecordTable& S = ships();
    for (int j = 0; j < count(); ++j) {
        const int held = S.u8(j, sf::tractor_target);
        if (held != 0xFF && (j == i || held == i) && S.u8(j, sf::removed) == 0 && range_to_ship(j, held) > kBeamReach) {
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

}  // namespace openmoo2::sim
