// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The parts of an empire's command points (routine 0xE2000, which fills the player record and, for the box, a text).
#include "openmoo2/sim/command_summary.hpp"

#include "command_support.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::sim {
using namespace econ;

// Command points by source (officer, colonies, bases, technology, government), ships that use them and the cost of
// what is missing.
CommandSummary Economy::command_summary(int player) const {
    const auto& pl = s_.players;
    const auto& col = s_.colonies;
    const auto& ld = s_.leaders;
    CommandSummary out;
    // The last leader first: of two equal ones the original names the one with the higher number.
    for (int lid = kLeaderSlotCount - 1; lid >= 0; --lid) {
        if (ld.i8(lid, 0x3A) != player || ld.u8(lid, 0x39) >= 3 || leader_at_blackout(lid)) {
            continue;
        }
        const int skills = ld.u8(lid, 0x27);
        int points = 0;
        if ((skills & 8) != 0) {
            points = (officer_level(lid) + 1) * 3;
        } else if ((skills & 4) != 0) {
            points = officer_level(lid) * 2 + 2;
        }
        if (points > out.officer_points) {
            out.officer_points = points;
            out.officer = lid;
        }
    }
    // Colonies and their orbital bases.
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (col.i8(c, cOwner) != player || col.u8(c, cInactive) != 0) {
            continue;
        }
        if (pl.u8(player, pFamous) != 0) {
            out.race_points += 2;
        }
        if (has_building(c, 40)) {
            ++out.small_bases;
        } else if (has_building(c, 8)) {
            ++out.middle_bases;
        } else if (has_building(c, 41)) {
            ++out.large_bases;
        }
    }
    const int bases = out.small_bases + out.middle_bases + out.large_bases;
    const int per_base =
        knows(player, techCommand3) ? 3 : (knows(player, techCommand2) ? 2 : (knows(player, techCommand1) ? 1 : 0));
    out.communication_tech =
        per_base == 3 ? techCommand3 : (per_base == 2 ? techCommand2 : (per_base == 1 ? techCommand1 : 0));
    out.communication = per_base * bases;
    const int sum = s16(CommandSummary::kStart + out.small_bases + 2 * out.middle_bases + 3 * out.large_bases +
                        out.communication + out.officer_points + out.race_points);
    out.government_points = pl.u8(player, pGovernment) == 3 ? td(sum, 2) : 0;
    out.total = s16(sum + out.government_points);

    // Ships in service use hull class + 1 points each.
    const auto& sh = s_.ships;
    for (int s = 0; s < s_.num_ships; ++s) {
        if (sh.i8(s, 0x63) != player || sh.i8(s, 0x64) > 2 || sh.u8(s, 0x80) != 0) {
            continue;
        }
        const auto hull = static_cast<std::size_t>(sh.u8(s, 0x10));
        if (sh.u8(s, 0x11) != 0) {
            ++out.noncombat;
        } else if (hull < out.ships.size()) {
            ++out.ships[hull];
        }
        out.used += static_cast<int>(hull) + 1;
    }
    out.rate = pl.u8(player, pKind) == 100 ? 10 : 12 - s_.difficulty;
    out.maintenance = s16(sum_held(s_.ships, static_cast<std::int64_t>(out.rate) * out.missing()));
    return out;
}

// The same for a turn state.
CommandSummary command_summary(TurnState& state, const TurnRules& rules, PlayerId player) {
    if (static_cast<int>(player) >= state.num_players) {
        return {};
    }
    const cmd::EconomyLoan loan(state);
    return Economy(state.economy_shell, rules.economy).command_summary(player);
}

}  // namespace openmoo2::sim
