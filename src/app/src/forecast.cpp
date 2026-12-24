// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/forecast.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <set>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/sim/battle_forecast.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kShipKindByte = 0x11;  // 0 = a warship
constexpr std::uint8_t kFirstWarTreaty = 4;
constexpr std::uint8_t kLastShownMode = 2;  // ships on the map (orbit, in transit, ordered)

// The viewer's sight of a star's fleets, with the ships as slots of the save.
struct SeenFleet {
    int owner = 0;
    std::vector<int> ships{};
};

// The fleets at a star as the viewer sees them.
std::optional<std::vector<SeenFleet>> fleets_at(const save::SaveFile& game, std::uint16_t viewer, std::size_t star,
                                                const std::string& name) {
    auto state = save::to_game_state(game, name);
    if (!state) {
        return std::nullopt;
    }
    const sim::GalaxyView view = sim::galaxy_view(*state, viewer, {});
    // The view numbers only the ships on the map.
    std::vector<int> slot_of;
    for (std::size_t slot = 0; slot < game.ships.size(); ++slot) {
        if (game.ships[slot].mode <= kLastShownMode) {
            slot_of.push_back(static_cast<int>(slot));
        }
    }
    std::vector<SeenFleet> out;
    for (const sim::FleetSight& fleet : view.fleets) {
        if (fleet.spot == sim::FleetSpot::in_transit || fleet.star != star) {
            continue;
        }
        const auto same = std::ranges::find(out, static_cast<int>(fleet.owner), &SeenFleet::owner);
        SeenFleet& side = same != out.end() ? *same : out.emplace_back(SeenFleet{.owner = fleet.owner});
        for (const std::uint16_t member : fleet.members) {
            if (member < slot_of.size()) {
                side.ships.push_back(slot_of[member]);
            }
        }
    }
    return out;
}

bool armed(const save::SaveFile& game, int slot) {
    return game.ships[static_cast<std::size_t>(slot)].raw[kShipKindByte] == 0;
}

// A monster or the invaders.
bool is_other(const save::SaveFile& game, int owner) {
    return sim::layout_for_slots(game.players.size()).special(owner);
}

// Whether the viewer has contact with the owner; monsters count.
bool met(const save::SaveFile& game, int viewer, int owner) {
    return is_other(game, owner) || (static_cast<std::size_t>(viewer) < game.players.size() &&
                                     sim::empire_u8(game.players[static_cast<std::size_t>(viewer)].raw,
                                                    save::kPlayerContactOffset, static_cast<std::size_t>(owner)) != 0);
}

std::string side_name(Session& session, const save::SaveFile& game, int owner) {
    if (is_other(game, owner)) {
        return session.assets ? ui::monster_name(*session.assets, owner) : std::string{};
    }
    return static_cast<std::size_t>(owner) < game.players.size() ? game.players[static_cast<std::size_t>(owner)].race
                                                                 : std::string{};
}

// "good", "even", "poor" or "unknown" for one side.
std::string chance_words(Session& session, const save::SaveFile& game, const sim::EconomyState& tables,
                         const std::vector<int>& attacker, const SeenFleet* defender, int viewer, std::size_t star) {
    const bool de = session.language == Language::german;
    std::optional<sim::BattleForecast> forecast;
    if (defender != nullptr && met(game, viewer, defender->owner)) {
        forecast = sim::forecast_battle(
            tables, {.star = static_cast<int>(star), .attacker = attacker, .defender = defender->ships},
            static_cast<int>(game.stars.size()), session.rules->combat, session.rules->design, session.rules->economy);
    }
    if (!forecast) {
        return de ? "unbekannt" : "unknown";
    }
    switch (forecast->chance) {
        case sim::BattleChance::good:
            return de ? "gute Chancen" : "good chances";
        case sim::BattleChance::poor:
            return de ? "schlechte Chancen" : "poor chances";
        default:
            return de ? "offener Ausgang" : "an even fight";
    }
}

}  // namespace

// Only an empire's ships get its best equipment; monsters and invaders are taken as they stand (#374).
std::string forecast_assumption(const sim::EmpireLayout& layout, Language language, const std::set<int>& enemies) {
    const bool de = language == Language::german;
    const bool empires = std::ranges::any_of(enemies, [&](int owner) { return !layout.special(owner); });
    const bool others = std::ranges::any_of(enemies, [&](int owner) { return layout.special(owner); });
    if (empires && others) {
        return de ? "Reiche mit bester Ausrüstung gerechnet, andere wie sie sind"
                  : "Empires counted with their best equipment, others as they are";
    }
    if (others) {
        return de ? "Gegner so gerechnet, wie er ist" : "Enemy counted as it is";
    }
    return de ? "Gegner mit seiner besten Ausrüstung gerechnet" : "Enemy counted with its best equipment";
}

// Estimate lines for the "attack which target" dialog, one per possible target.
std::vector<std::string> target_forecast(Session& session, const save::SaveFile& game, const sim::EconomyState& tables,
                                         int star, int human) {
    std::vector<std::string> out;
    if (!session.comforts.battle_forecast || !session.rules || star < 0 || human < 0 ||
        static_cast<std::size_t>(star) >= game.stars.size()) {
        return out;
    }
    const auto at = static_cast<std::size_t>(star);
    const auto viewer = static_cast<std::uint16_t>(human);
    const auto fleets = fleets_at(game, viewer, at, session.save_name);
    const auto system = save::to_star_system_view(game, static_cast<std::uint16_t>(star), viewer, session.save_name);
    if (!fleets || !system) {
        return out;
    }
    std::vector<int> attacker;
    std::set<int> colonies;  // owners of colonies at the star: their planet is the target, not their fleet
    for (const SeenFleet& fleet : *fleets) {
        if (fleet.owner == human) {
            std::ranges::copy_if(fleet.ships, std::back_inserter(attacker),
                                 [&game](int slot) { return armed(game, slot); });
        }
    }
    for (const sim::SystemSlot& slot : system->slots) {
        if (slot.present && slot.colony != sim::kNoColony && static_cast<int>(slot.owner) != human) {
            colonies.insert(static_cast<int>(slot.owner));
        }
    }
    if (attacker.empty()) {
        return out;
    }
    std::set<int> sides = colonies;
    for (const SeenFleet& fleet : *fleets) {
        if (fleet.owner != human) {
            sides.insert(fleet.owner);
        }
    }
    const bool de = session.language == Language::german;
    for (const int owner : sides) {
        const auto found = std::ranges::find(*fleets, owner, &SeenFleet::owner);
        const SeenFleet* defender = found != fleets->end() ? &*found : nullptr;
        std::string words = chance_words(session, game, tables, attacker, defender, human, at);
        if (colonies.contains(owner)) {
            words += de ? " (ohne Planetenabwehr)" : " (planet defences not counted)";
        }
        out.push_back(side_name(session, game, owner) + ": " + render::utf8_to_font_text(words));
    }
    if (!out.empty()) {
        out.insert(out.begin(), render::utf8_to_font_text(de ? "Grobe Schätzung" : "Rough estimate"));
        out.push_back(render::utf8_to_font_text(
            forecast_assumption(sim::layout_for_slots(game.players.size()), session.language, sides)));
    }
    return out;
}

// The same for the marked ships of the fleet panel, against every enemy fleet at the star.
std::vector<std::string> panel_forecast(Session& session, const std::vector<std::uint16_t>& marked, std::size_t star) {
    std::vector<std::string> out;
    if (!session.comforts.battle_forecast || !session.rules || !session.save ||
        session.viewer >= session.save->players.size() || star >= session.save->stars.size()) {
        return out;
    }
    const save::SaveFile& game = *session.save;
    std::vector<int> attacker;
    for (const std::uint16_t slot : marked) {
        if (slot < game.ships.size() && armed(game, slot)) {
            attacker.push_back(slot);
        }
    }
    const int human = session.viewer;
    const auto fleets = fleets_at(game, session.viewer, star, session.save_name);
    if (attacker.empty() || !fleets) {
        return out;
    }
    const auto at_war = [&game, human](int owner) {
        return is_other(game, owner) ||
               sim::empire_u8(game.players[static_cast<std::size_t>(human)].raw, save::kPlayerTreatyOffset,
                              static_cast<std::size_t>(owner)) >= kFirstWarTreaty;
    };
    const auto tables = save::to_economy_state(game, session.save_name);
    if (!tables) {
        OPENMOO2_LOG_WARN("app", "battle forecast: {}", tables.error().message);
        return out;
    }
    std::set<int> enemies;
    for (const SeenFleet& fleet : *fleets) {
        if (fleet.owner != human && at_war(fleet.owner)) {
            enemies.insert(fleet.owner);
            out.push_back(
                side_name(session, game, fleet.owner) + ": " +
                render::utf8_to_font_text(chance_words(session, game, *tables, attacker, &fleet, human, star)));
        }
    }
    if (!out.empty()) {
        out.insert(out.begin(), render::utf8_to_font_text(session.language == Language::german ? "Grobe Schätzung"
                                                                                               : "Rough estimate"));
        out.push_back(render::utf8_to_font_text(
            forecast_assumption(sim::layout_for_slots(game.players.size()), session.language, enemies)));
    }
    return out;
}

}  // namespace openmoo2::app
