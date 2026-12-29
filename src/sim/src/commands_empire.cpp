// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The orders of the galaxy map's right panel (docs/re/galaxy-map.md "The boxes behind the panel values", issue #243):
// the tax rate and the scrapping of freighters. Both end with the original's recalculation of the empire (0xE2D72), so
// the panel shows the new numbers at once.
#include <algorithm>
#include <format>

#include "command_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"

namespace openmoo2::sim {

namespace {
// Offsets in the player record.
constexpr int kEliminated = 0x24;
constexpr int kTaxRate = 0x31;           // u8, percent
constexpr int kFreighters = 0x36;        // s16, all freighters of the empire
constexpr int kTransports = 0x40;        // s16, colonists on their way between star systems
constexpr int kTransportFreighters = 5;  // freighters a transported colonist takes

// A refused order.
CommandResult refused(CommandRefusal why, std::string message) {
    OPENMOO2_LOG_DEBUG("sim", "empire order refused ({}): {}", to_string(why), message);
    return {.refusal = why, .message = std::move(message)};
}

bool plays(const TurnState& ts, PlayerId player) {
    return static_cast<int>(player) < ts.num_players && ts.players.u8(player, kEliminated) == 0;
}

// The empire's colonies and sums anew.
void recalculate(TurnState& ts, const TurnRules& rules, PlayerId player) {
    const cmd::EconomyLoan loan(ts);
    Ai(ts.economy_shell, rules.economy, rules.ai).player_calculations(player);
}
}  // namespace

// Freighters that no transported colonist occupies.
int freighters_to_scrap(const RecordTable& players, PlayerId player) {
    return std::max(0, players.i16(player, kFreighters) - players.i16(player, kTransports) * kTransportFreighters);
}

int freighters_to_scrap(const TurnState& ts, PlayerId player) {
    return plays(ts, player) ? freighters_to_scrap(ts.players, player) : 0;
}

bool is_empire_order(const Command& command) {
    return std::holds_alternative<SetTaxRate>(command.order) || std::holds_alternative<ScrapFreighters>(command.order);
}

CommandResult apply_empire_command(TurnState& ts, const TurnRules& rules, const Command& command) {
    const PlayerId player = command.player;
    if (!plays(ts, player)) {
        return refused(CommandRefusal::unknown_player,
                       std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    if (const auto* tax = std::get_if<SetTaxRate>(&command.order)) {
        if (tax->percent > kTaxRateMax || tax->percent % kTaxRateStep != 0) {
            return refused(CommandRefusal::bad_tax_rate,
                           std::format("tax rate {} % is not one of 0 to {} in steps of {}", tax->percent, kTaxRateMax,
                                       kTaxRateStep));
        }
        const int old = ts.players.u8(player, kTaxRate);
        ts.players.w8(player, kTaxRate, tax->percent);
        recalculate(ts, rules, player);
        OPENMOO2_LOG_DEBUG("sim", "empire {}: tax rate {} % (was {} %)", player, tax->percent, old);
        return {.refusal = CommandRefusal::none,
                .message = std::format("empire {}: tax rate {} % (was {} %)", player, tax->percent, old)};
    }
    const int count = std::get<ScrapFreighters>(command.order).count;
    const int most = freighters_to_scrap(ts, player);
    const int all = ts.players.i16(player, kFreighters);
    if (count < 1 || count > most) {
        return refused(
            CommandRefusal::bad_freighters,
            std::format("empire {} cannot scrap {} freighters (at most {} of its {})", player, count, most, all));
    }
    ts.players.w16(player, kFreighters, all - count);
    recalculate(ts, rules, player);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: {} freighters scrapped, {} left", player, count, all - count);
    return {.refusal = CommandRefusal::none,
            .message = std::format("empire {}: {} freighters scrapped, {} left", player, count, all - count)};
}

}  // namespace openmoo2::sim
