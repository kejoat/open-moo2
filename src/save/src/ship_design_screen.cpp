// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ship design screen's view and editors, made from a save.
#include "openmoo2/save/ship_design_screen.hpp"

#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/economy_state.hpp"

namespace openmoo2::save {
namespace {

// Every refusal of this file.
Unexpected<SaveError> bad(SaveErrorCode code, std::string_view name, const std::string& what) {
    OPENMOO2_LOG_DEBUG("save", "{}: {}", log::untrusted(name), what);
    return Unexpected{SaveError{.code = code, .file = std::string{name}, .message = std::format("{}: {}", name, what)}};
}

// The tables of the design rules for the viewer's empire.
Expected<sim::DesignState, SaveError> design_state(const SaveFile& save, sim::PlayerId viewer, std::string_view name) {
    if (viewer >= save.player_count || viewer >= save.players.size()) {
        return bad(SaveErrorCode::count_out_of_range, name,
                   std::format("viewer {} outside the {} players", viewer, save.player_count));
    }
    auto economy = to_economy_state(save, name);
    if (!economy) {
        return Unexpected{economy.error()};
    }
    sim::DesignState state;
    state.players = std::move(economy->players);
    state.ships = std::move(economy->ships);
    state.num_ships = economy->num_ships;
    state.num_players = economy->num_players;
    state.rng = economy->rng;
    state.stardate = static_cast<int>(full_stardate(save));
    return state;
}

Unexpected<SaveError> bad_slot(std::string_view name, int slot) {
    return bad(SaveErrorCode::value_out_of_range, name,
               std::format("design slot {} is not 0..{}", slot, sim::kDesignScreenSlots - 1));
}

}  // namespace

Expected<sim::ShipDesignView, SaveError> to_ship_design_view(const SaveFile& save, sim::PlayerId viewer, int slot,
                                                             const sim::DesignRules& design,
                                                             const sim::CombatRules& combat, std::string_view name) {
    if (slot < 0 || slot >= sim::kDesignScreenSlots) {
        return bad_slot(name, slot);
    }
    auto state = design_state(save, viewer, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    OPENMOO2_LOG_TRACE("save", "design view of empire {}, slot {}", viewer, slot);
    return sim::make_ship_design_view(design, combat, std::move(*state), static_cast<int>(viewer), slot);
}

Expected<sim::DesignEditor, SaveError> to_design_editor(const SaveFile& save, sim::PlayerId viewer, int slot,
                                                        const sim::DesignRules& design, const sim::CombatRules& combat,
                                                        const std::vector<std::string>& ship_names,
                                                        std::string_view name) {
    if (slot < 0 || slot >= sim::kDesignScreenSlots) {
        return bad_slot(name, slot);
    }
    auto state = design_state(save, viewer, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    state->ship_names = &ship_names;
    OPENMOO2_LOG_TRACE("save", "design editor of empire {}, slot {}, {} ship names", viewer, slot, ship_names.size());
    return sim::DesignEditor(design, combat, std::move(*state), static_cast<int>(viewer), slot);
}

Expected<sim::DesignEditor, SaveError> to_refit_editor(const SaveFile& save, sim::PlayerId viewer, int ship,
                                                       const sim::DesignRules& design, const sim::CombatRules& combat,
                                                       const std::vector<std::string>& ship_names,
                                                       std::string_view name) {
    auto state = design_state(save, viewer, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    if (ship < 0 || ship >= state->num_ships) {
        return bad(SaveErrorCode::value_out_of_range, name,
                   std::format("ship {} outside the {} ship records", ship, state->num_ships));
    }
    state->ship_names = &ship_names;
    OPENMOO2_LOG_TRACE("save", "refit editor of empire {}, ship {}", viewer, ship);
    return sim::DesignEditor::refit(design, combat, std::move(*state), static_cast<int>(viewer), ship);
}

}  // namespace openmoo2::save
