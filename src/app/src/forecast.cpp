// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/forecast.hpp"

#include <algorithm>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <utility>

#include "openmoo2/app/data_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/sim/battle_forecast.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kShipKindByte = 0x11;  // 0 = a warship
constexpr std::uint8_t kFirstWarTreaty = 4;
constexpr std::uint8_t kBlackHole = 6;  // star class: no planets, its window shows none

// The viewer's sight of a star's fleets, with the ships as slots of the save.
struct SeenFleet {
    int owner = 0;
    std::vector<int> ships{};
};

// What the viewer sees at a star: the fleets, and the system as its window shows it.
struct StarSight {
    std::vector<SeenFleet> fleets{};
    sim::StarSystemView system{};
};

std::optional<StarSight> sight_of(const Session& session, const save::SaveFile& game, std::uint16_t viewer,
                                  std::size_t star) {
    auto state = save::to_game_state(game, session.save_name);
    auto system = save::to_star_system_view(game, static_cast<std::uint16_t>(star), viewer, session.save_name,
                                            session_view_options(session));
    if (!state || !system) {
        return std::nullopt;
    }
    // The map's rule options: a ship that stays hidden there must not show here either.
    const sim::GalaxyView view = sim::galaxy_view(*state, viewer, session_view_options(session));
    StarSight out{.system = std::move(*system)};
    sim::fill_system_fleets(out.system, view);
    // The view numbers only the ships on the map.
    std::vector<int> slot_of;
    for (std::size_t slot = 0; slot < game.ships.size(); ++slot) {
        if (save::counts_on_map(game, slot)) {
            slot_of.push_back(static_cast<int>(slot));
        }
    }
    const auto add = [&](const sim::FleetSight& fleet) {
        const auto same = std::ranges::find(out.fleets, static_cast<int>(fleet.owner), &SeenFleet::owner);
        SeenFleet& side = same != out.fleets.end() ? *same : out.fleets.emplace_back(SeenFleet{.owner = fleet.owner});
        for (const std::uint16_t member : fleet.members) {
            if (member < slot_of.size()) {
                side.ships.push_back(slot_of[member]);
            }
        }
    };
    const auto here = [star](const sim::FleetSight& fleet) {
        return fleet.spot != sim::FleetSpot::in_transit && fleet.star == star;
    };
    for (const sim::FleetSight& fleet : view.fleets) {
        if (here(fleet)) {
            add(fleet);
        }
    }
    // fix.ui.unseen_guard: the guards the box names count, too, where the viewer's own sight has none of that owner.
    if (const auto all = save::known_guards_view(game, viewer, session.save_name, session_view_options(session))) {
        std::set<int> seen;
        for (const SeenFleet& fleet : out.fleets) {
            seen.insert(fleet.owner);
        }
        for (const sim::FleetSight& fleet : all->fleets) {
            if (here(fleet) && all->layout.special(fleet.owner) && !seen.contains(fleet.owner)) {
                add(fleet);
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
    return shown_race(session, game, owner);
}

// "good", "even", "poor" or "unknown".
std::string chance_words(const std::optional<sim::BattleForecast>& forecast, bool de) {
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

// What the minefield takes before the battle.
std::string mine_words(const sim::BattleForecast& f, bool de) {
    if (f.mines_high == 0) {
        return de ? "Minen: wohl kein Schiff verloren" : "Mines: probably no ship lost";
    }
    const std::string lost = f.mines_low == f.mines_high
                                 ? std::format("{}", f.mines_low)
                                 : std::format("{} {} {}", f.mines_low, de ? "bis" : "to", f.mines_high);
    return de ? std::format("Minen: {} von {} {} verloren", lost, f.ships, f.ships == 1 ? "Schiff" : "Schiffen")
              : std::format("Mines: {} of {} {} lost", lost, f.ships, f.ships == 1 ? "ship" : "ships");
}

// A defence building of sim::kSpecialBuildingOrder in our own words.
std::string_view defence_word(std::uint8_t building, bool de) {
    switch (building) {
        case 40:
            return de ? "kleine Basis im Orbit" : "small base in orbit";
        case 8:
            return de ? "mittlere Basis im Orbit" : "medium base in orbit";
        case 41:
            return de ? "große Basis im Orbit" : "large base in orbit";
        case 26:
            return de ? "Raketen am Boden" : "missiles on the ground";
        case 27:
            return de ? "Strahlenwaffen am Boden" : "beams on the ground";
        case 47:
            return de ? "Jäger am Boden" : "fighters on the ground";
        case 42:
            return de ? "großer Strahl am Boden" : "great beam on the ground";
        default:
            return de ? "Abwehr" : "defences";
    }
}

// What was counted for one target: the warships seen, the defences seen, the mines.
std::string counted_words(std::size_t ships, const sim::SystemSlot* colony, bool mined, bool de) {
    std::string out = de ? std::format("{} Schiff{}", ships, ships == 1 ? "" : "e")
                         : std::format("{} ship{}", ships, ships == 1 ? "" : "s");
    if (colony != nullptr) {
        std::string defences;
        for (const std::uint8_t building : colony->special_buildings) {
            defences += defences.empty() ? "" : ", ";
            defences += defence_word(building, de);
        }
        out += "; ";
        out += !defences.empty() ? defences : de ? "keine Abwehr zu sehen" : "no defences to be seen";
    }
    if (mined) {
        out += de ? "; Minen" : "; mines";
    }
    return out;
}

// The words for every fleet and colony of the `sides` at the star. Only what `seen` holds goes in: the colonies of an
// explored star, their defences when the star's window shows them, else "defences unknown".
ForecastWords forecast_words(Session& session, const save::SaveFile& game, const sim::EconomyState& tables,
                             const StarSight& seen, const std::vector<int>& attacker, const std::set<int>& sides,
                             int viewer) {
    const bool de = session.language == Language::german;
    const sim::EmpireLayout& layout = sim::layout_for_slots(game.players.size());
    const bool defences_seen = sim::sees_buildings(seen.system);
    // The battle rules with the switches of this game, as the turn fights with them.
    const auto rules = play_rules(session);
    ForecastWords out;
    std::vector<std::pair<std::string, std::string>> parts;  // target, what was counted
    bool shields = false;
    for (const int owner : sides) {
        const auto fleet = std::ranges::find(seen.fleets, owner, &SeenFleet::owner);
        const std::vector<int> ships = fleet != seen.fleets.end() ? fleet->ships : std::vector<int>{};
        // The colonies of this side by their place in the system; none = the fleet alone.
        std::vector<std::pair<std::size_t, const sim::SystemSlot*>> targets;
        std::size_t place = 0;
        for (const sim::SystemSlot& slot : seen.system.slots) {
            place += slot.present ? 1 : 0;
            if (seen.system.explored && slot.present && slot.colony != sim::kNoColony &&
                static_cast<int>(slot.owner) == owner) {
                targets.emplace_back(place, &slot);
            }
        }
        const bool several = targets.size() > 1;
        if (targets.empty()) {
            targets.emplace_back(0, nullptr);
        }
        std::string mines;
        for (const auto& [number, colony] : targets) {
            const sim::SystemSlot* counted = defences_seen ? colony : nullptr;
            std::optional<sim::BattleForecast> forecast;
            if (met(game, viewer, owner)) {
                forecast = sim::forecast_battle(tables,
                                                {.star = static_cast<int>(seen.system.star),
                                                 .attacker = attacker,
                                                 .defender = ships,
                                                 .colony = counted != nullptr ? static_cast<int>(counted->colony) : -1,
                                                 .minefield = seen.system.explored},
                                                static_cast<int>(game.stars.size()), rules->combat, rules->design,
                                                rules->economy);
            }
            std::string words = chance_words(forecast, de);
            if (colony != nullptr && counted == nullptr) {
                const std::string_view unknown = de ? "Abwehr unbekannt" : "defences unknown";
                words = forecast ? std::format("{}, {}", words, unknown) : std::string{unknown};
            } else if (forecast && !seen.system.explored && seen.system.star_class != kBlackHole &&
                       !layout.special(owner)) {
                words += de ? ", System unerforscht" : ", system unexplored";
            }
            std::string target = side_name(session, game, owner);
            if (several) {
                target += std::format(", {} {}", seen.system.name, save::roman_planet_number(number));
            }
            out.lines.push_back(target + ": " + render::utf8_to_font_text(words));
            if (forecast) {
                const auto warships = std::ranges::count_if(ships, [&game](int slot) { return armed(game, slot); });
                parts.emplace_back(target,
                                   counted_words(static_cast<std::size_t>(warships), counted, forecast->mined, de));
                shields = shields || counted != nullptr;
                mines = forecast->mined ? mine_words(*forecast, de) : std::string{};
            }
        }
        if (!mines.empty()) {
            out.lines.push_back(render::utf8_to_font_text(mines));
        }
    }
    if (out.lines.empty()) {
        return out;
    }
    out.lines.insert(out.lines.begin(), render::utf8_to_font_text(de ? "Grobe Schätzung" : "Rough estimate"));
    out.lines.push_back(render::utf8_to_font_text(forecast_assumption(layout, session.language, sides)));
    for (const auto& [target, counted] : parts) {
        out.parts += out.parts.empty() ? "" : "\n";
        if (parts.size() > 1) {
            out.parts += data_name(session, target) + ": ";
        }
        out.parts += counted;
    }
    if (shields) {
        out.parts += de ? "\nEin Planetenschild ist nicht zu sehen und nicht mitgerechnet."
                        : "\nA planet shield cannot be seen and is not counted.";
    }
    return out;
}

}  // namespace

// First the assumption at the end goes to the box at the pointer, then the heading, then the lines at the end.
ForecastWords fit_rows(const Session& session, ForecastWords words, std::size_t rows,
                       const std::function<std::size_t(const std::vector<std::string>&)>& counted) {
    for (int step = 0; (counted ? counted(words.lines) : words.lines.size()) > rows; ++step) {
        const auto moved = step == 1 ? words.lines.begin() : words.lines.end() - 1;
        words.parts += (words.parts.empty() ? "" : "\n") + data_name(session, *moved);
        words.lines.erase(moved);
    }
    return words;
}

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

// The forecast for the "attack which target" dialog, one line per possible target.
ForecastWords target_forecast(Session& session, const save::SaveFile& game, const sim::EconomyState& tables, int star,
                              int human) {
    if (!session.comforts.battle_forecast || !session.rules || star < 0 || human < 0 ||
        static_cast<std::size_t>(star) >= game.stars.size()) {
        return {};
    }
    const auto seen = sight_of(session, game, static_cast<std::uint16_t>(human), static_cast<std::size_t>(star));
    if (!seen) {
        return {};
    }
    std::vector<int> attacker;
    std::set<int> sides;
    for (const SeenFleet& fleet : seen->fleets) {
        if (fleet.owner == human) {
            std::ranges::copy_if(fleet.ships, std::back_inserter(attacker),
                                 [&game](int slot) { return armed(game, slot); });
        } else {
            sides.insert(fleet.owner);
        }
    }
    for (const sim::SystemSlot& slot : seen->system.slots) {
        if (slot.present && slot.colony != sim::kNoColony && static_cast<int>(slot.owner) != human) {
            sides.insert(static_cast<int>(slot.owner));
        }
    }
    return attacker.empty() ? ForecastWords{} : forecast_words(session, game, tables, *seen, attacker, sides, human);
}

// The same for the marked ships of the fleet panel, against every enemy at the star.
std::vector<std::string> panel_forecast(Session& session, const std::vector<std::uint16_t>& marked, std::size_t star) {
    if (!session.comforts.battle_forecast || !session.rules || !session.save ||
        session.viewer >= session.save->players.size() || star >= session.save->stars.size()) {
        return {};
    }
    // What another person has scrapped, sold or sent away in this turn fights as he sees it.
    const save::SaveFile game = session_view_options(session).orders_of_others_hidden
                                    ? save::as_seen_by(*session.save, session.viewer)
                                    : *session.save;
    std::vector<int> attacker;
    for (const std::uint16_t slot : marked) {
        if (slot < game.ships.size() && armed(game, slot)) {
            attacker.push_back(slot);
        }
    }
    const int human = session.viewer;
    const auto seen = sight_of(session, game, session.viewer, star);
    if (attacker.empty() || !seen) {
        return {};
    }
    const auto enemy = [&game, human](int owner) {
        return owner != human &&
               (is_other(game, owner) ||
                (static_cast<std::size_t>(owner) < game.players.size() &&
                 sim::empire_u8(game.players[static_cast<std::size_t>(human)].raw, save::kPlayerTreatyOffset,
                                static_cast<std::size_t>(owner)) >= kFirstWarTreaty));
    };
    std::set<int> enemies;
    for (const SeenFleet& fleet : seen->fleets) {
        if (enemy(fleet.owner)) {
            enemies.insert(fleet.owner);
        }
    }
    // Colonies only of a star he has explored: the map tells nothing about the others.
    for (const sim::SystemSlot& slot : seen->system.slots) {
        if (seen->system.explored && slot.present && slot.colony != sim::kNoColony &&
            enemy(static_cast<int>(slot.owner))) {
            enemies.insert(static_cast<int>(slot.owner));
        }
    }
    if (enemies.empty()) {
        return {};
    }
    const auto tables = save::to_economy_state(game, session.save_name);
    if (!tables) {
        OPENMOO2_LOG_WARN("app", "battle forecast: {}", tables.error().message);
        return {};
    }
    return forecast_words(session, game, *tables, *seen, attacker, enemies, human).lines;
}

}  // namespace openmoo2::app
