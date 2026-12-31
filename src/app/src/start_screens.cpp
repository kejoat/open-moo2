// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the switches of the command line may open in a loaded game (start_screens.hpp).
#include "openmoo2/app/start_screens.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <string_view>
#include <utility>

#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/save/races_screen.hpp"

namespace openmoo2::app {
namespace {

// The first given switch that shows or changes a game; empty = none.
std::string_view first_direct_switch(const Options& o) {
    for (const auto& [given, name] :
         {std::pair{!o.orders.empty(), "--order"}, std::pair{o.turns > 0, "--turns"},
          std::pair{o.colony >= 0, "--colony"}, std::pair{o.colonies, "--colonies"},
          std::pair{o.research, "--research"}, std::pair{o.planets, "--planets"}, std::pair{o.leaders, "--leaders"},
          std::pair{o.fleets, "--fleets"}, std::pair{o.info >= 0, "--info"}, std::pair{o.report >= 0, "--report"},
          std::pair{o.audience >= 0, "--audience"}, std::pair{o.diplomacy, "--diplomacy"},
          std::pair{o.ship_design, "--ship-design"}}) {
        if (given) {
            return name;
        }
    }
    return {};
}

// Whether the player has met this living empire, as on the races screen.
bool has_met(const Session& session, int empire) {
    const auto rules = play_rules(session);
    const auto races = save::to_races_view(*session.save, session.viewer, rules->economy, rules->research,
                                           rules->diplomacy, rules->espionage);
    return races && std::ranges::any_of(races->rows, [empire](const sim::RaceRow& row) {
               return row.empire == empire && row.contact && !row.eliminated;
           });
}

}  // namespace

std::string start_needs_player(const Options& options, const Session& session) {
    const std::string_view name = first_direct_switch(options);
    if (!name.empty() && !session.save) {  // the question of alone_question.hpp has the game, also in a headless run
        return std::format(
            "{} does not work with this save: it is a network game, and first the question whether you go on alone has "
            "to be answered",
            name);
    }
    // Only a hot seat asks who sits there; any other save opens the map of its current player at once.
    if (options.headless || name.empty() || !played_by_seats(session) || human_at_computer(session)) {
        return {};
    }
    return std::format(
        "{} does not work with this save: several people play it, and first one of them has to say who "
        "sits at the computer",
        name);
}

std::string start_not_shown(const Options& options, const Session& session) {
    if (options.headless || !session.save) {
        return {};
    }
    if (options.colony >= 0) {
        const auto& colonies = session.save->colonies;
        const auto slot = static_cast<std::size_t>(options.colony);
        if (slot >= colonies.size() || !colonies[slot].used() || colonies[slot].owner != session.viewer) {
            return std::format("--colony: colony {} is not one of yours", options.colony);
        }
    }
    for (const int empire : {options.report, options.audience}) {
        if (empire >= 0 && !has_met(session, empire)) {
            return std::format("--report and --audience: empire {} is not one you have met", empire);
        }
    }
    return {};
}

}  // namespace openmoo2::app
