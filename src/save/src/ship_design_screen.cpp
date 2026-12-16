// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/ship_design_screen.hpp"

#include <format>

#include "openmoo2/save/economy_state.hpp"

namespace openmoo2::save {

Expected<sim::ShipDesignView, SaveError> to_ship_design_view(const SaveFile& save, sim::PlayerId viewer, int slot,
                                                             const sim::DesignRules& design,
                                                             const sim::CombatRules& combat, std::string_view name) {
    if (viewer >= save.player_count || viewer >= save.players.size()) {
        return Unexpected{
            SaveError{.code = SaveErrorCode::count_out_of_range,
                      .file = std::string{name},
                      .message = std::format("{}: viewer {} outside the {} players", name, viewer, save.player_count)}};
    }
    if (slot < 0 || slot >= sim::kDesignScreenSlots) {
        return Unexpected{SaveError{
            .code = SaveErrorCode::value_out_of_range,
            .file = std::string{name},
            .message = std::format("{}: design slot {} is not 0..{}", name, slot, sim::kDesignScreenSlots - 1)}};
    }
    auto economy = to_economy_state(save, name);
    if (!economy) {
        return Unexpected{economy.error()};
    }
    sim::DesignState state;
    state.players = economy->players;
    state.ships = economy->ships;
    state.num_ships = economy->num_ships;
    state.num_players = economy->num_players;
    state.rng = economy->rng;
    return sim::make_ship_design_view(design, combat, std::move(state), static_cast<int>(viewer), slot);
}

}  // namespace openmoo2::save
