// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The orders of the ship design screen (#246, docs/design/commands.md): a design for one of the empire's five slots,
// and the design a refitted ship got on the screen. The rules are those of design_order.cpp.
#include <format>
#include <utility>

#include "command_design.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/design_editor.hpp"

namespace openmoo2::sim::cmd {
namespace {

constexpr int kEliminatedByte = 0x24;

// The design routines' view of a turn state; the player table is lent, not copied.
DesignState design_state(const TurnState& ts) {
    DesignState ds;
    ds.num_ships = ts.num_ships;
    ds.num_players = ts.num_players;
    ds.stardate = static_cast<int>(ts.stardate);
    ds.tactical_off = ts.options.tactical_combat_off;
    return ds;
}

// The ship's own design in the scratch slot of the player, as the original prepares the screen for a refit.
void ship_to_scratch(RecordTable& players, const RecordTable& ships, int player, int ship) {
    constexpr int kDesigns = 0x326;
    for (int k = 0; k < kDesignRecord; ++k) {
        players.w8(player, kDesigns + kDesignRecord * kDesignScratchSlot + k, ships.u8(ship, k));
    }
}

}  // namespace

CommandResult store_design_order(TurnState& ts, const TurnRules& rules, PlayerId player, const StoreDesign& o) {
    const auto no = [](CommandRefusal why, std::string text) {
        OPENMOO2_LOG_DEBUG("sim", "design order refused ({}): {}", to_string(why), text);
        return CommandResult{.refusal = why, .message = std::move(text), .bc = 0, .production = 0};
    };
    if (static_cast<int>(player) >= ts.num_players || ts.players.u8(player, kEliminatedByte) != 0) {
        return no(CommandRefusal::unknown_player,
                  std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    if (ts.options.tactical_combat_off != 0) {
        return no(CommandRefusal::bad_design, "the game designs the ships itself (Tactical Combat is off)");
    }
    if (o.slot >= kDesignScreenSlots) {
        return no(CommandRefusal::bad_design,
                  std::format("design slot {} does not exist (0..{})", o.slot, kDesignScreenSlots - 1));
    }
    DesignState ds = design_state(ts);
    ds.players = ts.players;
    if (const auto why = check_design(rules.design, ds, player, o.slot, o.design)) {
        return no(CommandRefusal::bad_design, std::format("design slot {}: {}", o.slot, *why));
    }
    store_design(rules.design, ds, player, o.slot, o.design);
    std::swap(ts.players, ds.players);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: design slot {} holds a new design of hull class {}", player, o.slot,
                       o.design.hull);
    return {.refusal = CommandRefusal::none,
            .message = std::format("design slot {}: hull class {} stored", o.slot, o.design.hull),
            .bc = 0,
            .production = 0};
}

// A refit keeps the ship's hull class.
std::optional<std::string> check_refit_design(const RecordTable& players, const RecordTable& ships, const TurnState& ts,
                                              const DesignRules& rules, int player, int ship, const DesignSpec& spec) {
    DesignState ds = design_state(ts);
    ds.players = players;
    ship_to_scratch(ds.players, ships, player, ship);
    constexpr int kHull = 0x10;
    return check_design(rules, std::move(ds), player, kDesignScratchSlot, spec, ships.u8(ship, kHull));
}

void store_refit_design(RecordTable& players, const RecordTable& ships, const TurnState& ts, const DesignRules& rules,
                        int player, int ship, const DesignSpec& spec) {
    OPENMOO2_LOG_DEBUG("sim", "empire {}: refit design of ship {} stored", player, ship);
    ship_to_scratch(players, ships, player, ship);
    DesignState ds = design_state(ts);
    std::swap(ds.players, players);
    store_design(rules, ds, player, kDesignScratchSlot, spec);
    std::swap(ds.players, players);
}

}  // namespace openmoo2::sim::cmd
