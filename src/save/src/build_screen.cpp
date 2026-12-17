// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/build_screen.hpp"

#include <format>

#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/turn_state.hpp"

namespace openmoo2::save {
namespace {

constexpr int kFirstShipCode = -100;

SaveError failure(std::string_view name, std::string message) {
    return SaveError{.code = SaveErrorCode::value_out_of_range,
                     .file = std::string{name},
                     .offset = 0,
                     .message = std::format("{}: {}", name, message)};
}

}  // namespace

Expected<sim::BuildScreenView, SaveError> to_build_screen_view(const SaveFile& save, const sim::TurnRules& rules,
                                                               sim::PlayerId viewer, std::uint16_t colony,
                                                               std::string_view name) {
    auto state = to_turn_state(save, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    if (colony >= save.colonies.size() || !save.colonies[colony].used()) {
        return Unexpected{failure(name, std::format("build screen: colony slot {} holds no colony", colony))};
    }
    // Tactical Combat off is a byte of the game's settings (header + 0xD8 + 0x2E; save.md).
    bool tactical_off = true;
    if (save.header.raw.size() > kTacticalOffOffset) {
        tactical_off = save.header.raw[kTacticalOffOffset] != 0;
    }
    auto view = sim::build_screen_view(*state, rules, viewer, colony, tactical_off);
    if (!view) {
        return Unexpected{failure(name, view.error())};
    }
    const Planet& planet = save.planets[save.colonies[colony].planet];
    view->star_name = save.stars[planet.star].name;
    view->planet_numeral = roman_planet_number(view->planet_place);
    for (const std::int16_t q : view->queue) {
        if (q <= kFirstShipCode) {
            const std::size_t ship = static_cast<std::size_t>(-(q - kFirstShipCode));
            if (ship < save.ships.size()) {
                view->ship_names.emplace_back(q, save.ships[ship].name);
            }
        }
    }
    return std::move(*view);
}

Expected<sim::CommandResult, SaveError> preview_buy(const SaveFile& save, const sim::TurnRules& rules,
                                                    sim::PlayerId viewer, std::uint16_t colony, std::string_view name) {
    auto state = to_turn_state(save, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    return sim::preview_buy(*state, rules, viewer, colony);
}

}  // namespace openmoo2::save
