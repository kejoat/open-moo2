// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The build screen's view of a save, the BUY preview and the step to the next colony.
#include "openmoo2/save/build_screen.hpp"

#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/turn_state.hpp"

namespace openmoo2::save {
namespace {

constexpr int kFirstShipCode = -100;
constexpr std::size_t kLeaderNameBytes = 15;  // the leader record starts with the name text

// The error of a build screen that cannot be opened.
SaveError failure(std::string_view name, std::string message) {
    OPENMOO2_LOG_DEBUG("save", "{}: {}", log::untrusted(name), message);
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
    // The names the simulation's view does not hold: star, officers of ships to refit, queued ships.
    const Planet& planet = save.planets[save.colonies[colony].planet];
    view->star_name = save.stars[planet.star].name;
    for (sim::RefitShip& ship : view->refit_ships) {
        if (ship.officer >= 0 && ship.officer < sim::kLeaderSlotCount) {
            const auto record = state->leaders.record(ship.officer);
            for (std::size_t i = 0; i < kLeaderNameBytes && i < record.size() && record[i] != 0; ++i) {
                ship.officer_name.push_back(static_cast<char>(record[i]));
            }
        }
    }
    view->planet_numeral = roman_planet_number(view->planet_place);
    for (const std::int16_t q : view->queue) {
        if (q <= kFirstShipCode) {
            const std::size_t ship = static_cast<std::size_t>(-(q - kFirstShipCode));
            if (ship < save.ships.size()) {
                view->ship_names.emplace_back(q, save.ships[ship].name);
            }
        }
    }
    OPENMOO2_LOG_TRACE("save", "build screen of colony {} for empire {}: {} ships to refit, {} queued ships", colony,
                       viewer, view->refit_ships.size(), view->ship_names.size());
    return std::move(*view);
}

Expected<sim::CommandResult, SaveError> preview_buy(const SaveFile& save, const sim::TurnRules& rules,
                                                    sim::PlayerId viewer, std::uint16_t colony, std::string_view name) {
    const log::Mark mark{"[preview, nothing is changed] "};
    auto state = to_turn_state(save, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    state->movement_shell.nebulae_asked = true;  // only the answer counts, not the trips of this copy
    return sim::preview_buy(*state, rules, viewer, colony);
}

Expected<sim::CommandResult, SaveError> preview_buy_with(const SaveFile& save, const sim::TurnRules& rules,
                                                         sim::PlayerId viewer, const sim::SetBuildQueue& queue,
                                                         std::string_view name) {
    const log::Mark mark{"[preview, nothing is changed] "};
    auto state = to_turn_state(save, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    state->movement_shell.nebulae_asked = true;  // only the answer counts, not the trips of this copy
    if (sim::CommandResult ordered = sim::apply_command(*state, rules, {.player = viewer, .order = queue});
        !ordered.ok()) {
        return ordered;
    }
    return sim::preview_buy(*state, rules, viewer, queue.colony);
}

std::uint16_t next_colony_of_owner(const SaveFile& save, std::uint16_t from, bool forward) {
    const auto count = static_cast<int>(save.header.colony_slot_high_water);
    const auto& colonies = save.colonies;
    if (count <= 0 || from >= colonies.size()) {
        return from;
    }
    const std::uint8_t owner = colonies[from].raw[0];
    int at = from;
    for (int guard = 0; guard <= count + 1; ++guard) {
        at = forward ? (at + 1) % count : (at - 1 < 0 ? count : at - 1);
        if (at == from) {
            return from;
        }
        if (static_cast<std::size_t>(at) < colonies.size() && colonies[static_cast<std::size_t>(at)].raw[0] == owner &&
            colonies[static_cast<std::size_t>(at)].raw[6] == 0) {
            return static_cast<std::uint16_t>(at);
        }
    }
    return from;
}

}  // namespace openmoo2::save
