// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/moved_settings.hpp"

#include <algorithm>
#include <span>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::app {
namespace {

bool has_rule(std::span<const std::string> rules) {
    return std::ranges::find(rules, sim::kShipInitiativeRule) != rules.end();
}

// Adds the rule at its place: the ids are sorted, what a newer program has off (with a minus, #1030) stands behind
// them.
void add_rule(std::vector<std::string>& rules) {
    if (!has_rule(rules)) {
        const auto at = std::ranges::find_if(
            rules, [](const std::string& id) { return id.starts_with('-') || id > sim::kShipInitiativeRule; });
        rules.insert(at, std::string{sim::kShipInitiativeRule});
    }
}

}  // namespace

bool ship_initiative(const Session& session) {
    return session.game_mode == save::SidecarMode::classic ? session.options.ship_initiative
                                                           : has_rule(active_rule_options(session));
}

GameOptions turn_switches(const Session& session) {
    GameOptions out = session.options;
    out.ship_initiative = ship_initiative(session);
    return out;
}

void set_ship_initiative(save::Sidecar& game, bool on) {
    if (on) {
        add_rule(game.options);
    } else {
        std::erase(game.options, sim::kShipInitiativeRule);
    }
}

void take_over_settings(Session& session) {
    if (session.game_mode == save::SidecarMode::classic || !session.sidecar ||
        session.sidecar->moved_settings >= kMovedSettings) {
        return;
    }
    const bool in_turn = session.turn && session.turn->again && !session.turn->broken;
    const bool on = (in_turn ? session.turn->options : session.options).ship_initiative;
    if (on) {
        set_ship_initiative(*session.sidecar, true);
    }
    session.sidecar->moved_settings = kMovedSettings;
    OPENMOO2_LOG_INFO("app",
                      "a game from before ship initiative was a rule of the game: it goes on with it {}, from {}",
                      on ? "on" : "off", in_turn ? "the turn it was saved in" : "the player's settings");
}

std::vector<std::string> with_moved_settings(const Session& session, std::vector<std::string> rules) {
    if (session.moved_settings < kMovedSettings && session.options.ship_initiative) {
        OPENMOO2_LOG_DEBUG("app",
                           "ship initiative was switched on in the settings: a new game is offered it as a rule");
        add_rule(rules);
    }
    return rules;
}

}  // namespace openmoo2::app
