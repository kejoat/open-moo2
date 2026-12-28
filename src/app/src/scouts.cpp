// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/scouts.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <optional>
#include <utility>
#include <variant>

#include "game_inputs.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/explore.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kShipKindByte = 0x11;  // 0 = a warship
constexpr std::uint8_t kModeOrbit = 0, kModeOrdered = 2;
constexpr std::uint8_t kFirstWarTreaty = 4;

// A ship of `empire` that may explore: a warship in orbit, between two stars or ordered to leave.
bool may_explore_for(const Session& session, std::uint16_t ship, std::size_t empire) {
    if (!session.save || ship >= session.save->ships.size()) {
        return false;
    }
    const save::Ship& s = session.save->ships[ship];
    return s.used() && s.owner == empire && s.mode <= kModeOrdered && s.raw[kShipKindByte] == 0;
}

bool may_explore(const Session& session, std::uint16_t ship) {
    return may_explore_for(session, ship, session.viewer);
}

auto find_scout(std::vector<Scout>& scouts, std::uint8_t empire, std::uint16_t ship) {
    return std::ranges::find_if(scouts, [&](const Scout& s) { return s.empire == empire && s.ship == ship; });
}

// The empires at war with the viewer, by number and by colour.
void wars_of(const Session& session, sim::PerEmpire<bool>& owners, sim::PerEmpire<bool>& colours) {
    const save::SaveFile& game = *session.save;
    if (session.viewer >= game.players.size()) {
        return;
    }
    const auto& me = game.players[session.viewer].raw;
    for (std::size_t p = 0; p < std::min<std::size_t>(game.players.size(), owners.size()); ++p) {
        if (p == session.viewer || sim::empire_u8(me, save::kPlayerTreatyOffset, p) < kFirstWarTreaty) {
            continue;
        }
        owners[p] = true;
        const std::uint8_t colour = game.players[p].raw[save::kPlayerColourOffset];
        if (colour < colours.size()) {
            colours[colour] = true;
        }
    }
}

// Gives every waiting scout of the viewer its next star.
// Sends every waiting ship of `ships` (scouts of the viewer) to its next star.
void send(Session& session, ScoutReport& report) {
    if (!session.save || !session.rules) {
        return;
    }
    std::vector<std::uint16_t> waiting;
    for (const Scout& s : session.scouts) {
        if (s.empire == session.viewer && s.ship < session.save->ships.size() &&
            session.save->ships[s.ship].mode == kModeOrbit) {
            waiting.push_back(s.ship);
        }
    }
    if (waiting.empty()) {
        return;
    }
    std::ranges::sort(waiting);
    const auto view = session_galaxy_view(session);
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!view || !state) {
        OPENMOO2_LOG_WARN("app", "scouts: the game cannot be read, no order given");
        return;
    }
    // The trip planner reads the nebula pictures, which are not in a save.
    if (const std::string error = fill_nebulae(session, *state); !error.empty()) {
        OPENMOO2_LOG_WARN("app", "scouts: no order given: {}", error);
        return;
    }
    const auto rules = play_rules(session);
    sim::PerEmpire<bool> war_owner{};
    sim::PerEmpire<bool> war_colour{};
    wars_of(session, war_owner, war_colour);
    const std::vector<bool> dangerous = sim::known_danger(*view, war_owner, war_colour);
    // Where own fleets are on their way already: no second ship goes there.
    std::vector<bool> taken(view->stars.size(), false);
    for (const sim::FleetSight& fleet : view->fleets) {
        if (fleet.owner == session.viewer && fleet.route_to < taken.size()) {
            taken[fleet.route_to] = true;
        }
    }
    const auto viewer = static_cast<sim::PlayerId>(session.viewer);
    for (const std::uint16_t ship : waiting) {
        const std::size_t from = session.save->ships[ship].star_or_trip;
        const sim::ExploreChoice choice =
            sim::choose_explore_star(*view, from, dangerous, taken, [&](std::size_t star) {
                return sim::plan_move(*state, *rules, viewer, {ship}, static_cast<std::uint8_t>(star));
            });
        const auto entry = find_scout(session.scouts, static_cast<std::uint8_t>(viewer), ship);
        if (entry == session.scouts.end()) {
            continue;
        }
        const Scout scout = *entry;
        if (!choice.star && choice.wait) {
            OPENMOO2_LOG_DEBUG("app", "scouts: ship {} waits: nobody can travel now", ship);
            continue;  // tried again at the next turn
        }
        if (!choice.star) {
            OPENMOO2_LOG_DEBUG("app", "scouts: no star left for ship {}, {} guarded", ship, choice.guarded);
            session.scouts.erase(entry);
            ++report.done;
            report.guarded += choice.guarded;
            continue;
        }
        const auto last = session.last_destination;  // the key "to the last destination" means the player's own
        const sim::CommandResult result = issue_command(
            session,
            sim::Command{.player = viewer,
                         .order = sim::MoveShips{.ships = {ship}, .star = static_cast<std::uint8_t>(*choice.star)}});
        session.last_destination = last;
        if (!result.ok()) {
            OPENMOO2_LOG_DEBUG("app", "scouts: ship {} to star {} refused: {}", ship, *choice.star, result.message);
            continue;  // tried again at the next turn
        }
        OPENMOO2_LOG_DEBUG("app", "scouts: ship {} sent to star {}", ship, *choice.star);
        session.scouts.push_back(scout);  // the order ended it, as every order does
        taken[*choice.star] = true;
        ++report.sent;
    }
}

}  // namespace

// Whether the viewer's ship explores by itself.
bool is_scout(const Session& session, std::uint16_t ship) noexcept {
    return std::ranges::any_of(session.scouts,
                               [&](const Scout& s) { return s.empire == session.viewer && s.ship == ship; });
}

void forget_lost_scouts(Session& session) {
    if (!session.save) {
        return;
    }
    std::erase_if(session.scouts, [&session](const Scout& s) {
        return !may_explore_for(session, s.ship, s.empire) || scout_name(session.save->ships[s.ship].name) != s.name;
    });
}

// The exploring key: starts the chosen ships, or ends it when all of them explore already.
ScoutReport toggle_scouts(Session& session, const std::vector<std::uint16_t>& ships) {
    ScoutReport report;
    if (!session.comforts.scouts || !session.save || !session.rules) {
        return report;
    }
    forget_lost_scouts(session);
    std::vector<std::uint16_t> chosen;
    for (const std::uint16_t ship : ships) {
        if (may_explore(session, ship)) {
            chosen.push_back(ship);
        }
    }
    if (chosen.empty()) {
        return report;
    }
    const auto viewer = static_cast<std::uint8_t>(session.viewer);
    if (std::ranges::all_of(chosen, [&session](std::uint16_t ship) { return is_scout(session, ship); })) {
        for (const std::uint16_t ship : chosen) {
            session.scouts.erase(find_scout(session.scouts, viewer, ship));
            ++report.stopped;
        }
        OPENMOO2_LOG_DEBUG("app", "scouts: {} ships stop exploring", report.stopped);
        return report;
    }
    for (const std::uint16_t ship : chosen) {
        if (!is_scout(session, ship)) {
            session.scouts.push_back(
                {.empire = viewer, .ship = ship, .name = scout_name(session.save->ships[ship].name)});
            ++report.started;
        }
    }
    OPENMOO2_LOG_DEBUG("app", "scouts: {} ships start exploring", report.started);
    send(session, report);
    report.going = static_cast<int>(
        std::ranges::count_if(chosen, [&session](std::uint16_t ship) { return is_scout(session, ship); }));
    return report;
}

// The scouts' orders at the start of a turn.
ScoutReport run_scouts(Session& session) {
    ScoutReport report;
    if (!session.save || session.scouts.empty()) {
        return report;
    }
    // Also with the switch off: the slot of a lost ship may get another one of its design (#1469).
    forget_lost_scouts(session);
    if (!session.comforts.scouts) {
        return report;
    }
    send(session, report);
    return report;
}

// An order of the player for a scout ends its exploring; a new name is taken over.
void scouts_ordered(Session& session, const sim::Command& command) {
    if (session.scouts.empty()) {
        return;
    }
    const auto end = [&session, player = command.player](std::uint16_t ship) {
        std::erase_if(session.scouts, [&](const Scout& s) { return s.empire == player && s.ship == ship; });
    };
    const auto end_all = [&end](const std::vector<std::uint16_t>& ships) { std::ranges::for_each(ships, end); };
    if (const auto* move = std::get_if<sim::MoveShips>(&command.order)) {
        end_all(move->ships);
    } else if (const auto* scrap = std::get_if<sim::ScrapShips>(&command.order)) {
        end_all(scrap->ships);
    } else if (const auto* unload = std::get_if<sim::UnloadTransports>(&command.order)) {
        end_all(unload->ships);
    } else if (const auto* portal = std::get_if<sim::PortalAttack>(&command.order)) {
        end_all(portal->ships);
    } else if (const auto* queue = std::get_if<sim::SetBuildQueue>(&command.order)) {
        for (const sim::RefitOrder& refit : queue->refits) {
            end(refit.ship);
        }
    } else if (const auto* rename = std::get_if<sim::RenameShip>(&command.order)) {
        const auto entry = find_scout(session.scouts, static_cast<std::uint8_t>(command.player), rename->ship);
        if (entry != session.scouts.end() && session.save && rename->ship < session.save->ships.size()) {
            entry->name = scout_name(session.save->ships[rename->ship].name);
        }
    }
}

// What the box says about a report; empty = nothing happened.
std::string scout_words(const Session& session, const ScoutReport& report) {
    const bool de = session.language == Language::german;
    const auto ships = [de](int n) {
        return n == 1 ? std::string{de ? "1 Schiff" : "1 ship"} : std::format("{} {}", n, de ? "Schiffe" : "ships");
    };
    const auto exploring = [&](int n) {
        return de ? std::format("{} {} selbstständig", ships(n), n == 1 ? "erkundet" : "erkunden")
                  : std::format("{} exploring by {}", ships(n) + (n == 1 ? " is" : " are"),
                                n == 1 ? "itself" : "themselves");
    };
    if (report.done > 0) {
        std::string text = de ? std::format("Erkundung: Für {} ist kein Stern mehr übrig, der sicher erreichbar ist.",
                                            ships(report.done))
                              : std::format("Exploring: no star is left that {} can reach safely.", ships(report.done));
        if (report.guarded > 0) {
            text += de ? " Bewachte Sterne wurden ausgelassen." : " Guarded stars were left out.";
        }
        if (report.going > 0) {  // the others of the same key press (#1702)
            text += std::format(" {}.", exploring(report.going));
        }
        return text;
    }
    if (report.stopped > 0) {
        return de ? std::format("{}: Erkundung beendet", ships(report.stopped))
                  : std::format("{}: exploring ended", ships(report.stopped));
    }
    if (report.started > 0) {
        return exploring(report.started);
    }
    return {};
}

// At the turn's start only "no star left" is told.
void tell_scouts(Session& session, const ScoutReport& report) {
    if (report.done > 0) {
        OPENMOO2_LOG_DEBUG("app", "a report box about a scout is queued");
        session.pending_reports.push_back(render::utf8_to_font_text(scout_words(session, report)));
    }
}

// Scouts as sidecar lines, and back.
std::vector<std::string> scout_lines(const Session& session) {
    std::vector<std::string> lines;
    for (const Scout& s : session.scouts) {
        lines.push_back(format_scout(s));
    }
    return lines;
}

void restore_scouts(Session& session) {
    session.scouts.clear();
    if (!session.sidecar) {
        return;
    }
    // One entry for a ship, the last one (#1064).
    std::map<std::pair<std::uint8_t, std::uint16_t>, std::size_t> known;
    std::size_t left_out = 0;
    for (const std::string& line : session.sidecar->scouts) {
        const auto scout = parse_scout(line);
        if (!scout) {
            ++left_out;
            continue;
        }
        const auto [at, fresh] = known.try_emplace({scout->empire, scout->ship}, session.scouts.size());
        if (fresh) {
            session.scouts.push_back(*scout);
        } else {
            session.scouts[at->second] = *scout;
            ++left_out;
        }
    }
    if (left_out > 0) {
        OPENMOO2_LOG_WARN("app", "exploring ships: {} lines are not understood or name a ship twice", left_out);
    }
}

}  // namespace openmoo2::app
