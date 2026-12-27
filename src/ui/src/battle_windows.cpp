// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Remake: what the tiles of a battle's bottom panel tell (ui/battle_windows.hpp, #468, #1015).
#include "openmoo2/ui/battle_windows.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <span>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ship_window.hpp"
#include "openmoo2/ui/wide_tactical.hpp"
#include "tactical_text.hpp"

namespace openmoo2::ui {
namespace {

namespace sf = sim::sf;

struct Words {
    Bilingual text{};
    Bilingual brief{};
};
constexpr Bilingual kNobody{"None", "Keine"};
constexpr Words kShields{{"Shields", "Schilde"}, {"Shields", "Schilde"}};
constexpr Words kArmour{{"Armor", "Panzerung"}, {"Armor", "Panzerung"}};
constexpr Words kStructure{{"Structure", "Struktur"}, {"Struct.", "Struktur"}};
constexpr Words kAttack{{"Beam Attack", "Strahlenangriff"}, {"Attack", "Angriff"}};
constexpr Words kDefence{{"Beam Defense", "Strahlenabwehr"}, {"Defense", "Abwehr"}};
constexpr Words kEvasion{{"Missile Evasion", "Raketenabwehr"}, {"Evasion", "Ausweichen"}};
constexpr Words kDistance{{"Distance", "Entfernung"}, {"Distance", "Entf."}};
constexpr Words kMarines{{"Marines", "Marinesoldaten"}, {"Marines", "Soldaten"}};
constexpr Words kTanks{{"Tanks", "Tanks"}, {"Tanks", "Tanks"}};

BattleRow row_of(const Words& words, Language language, std::string value, std::string brief = {}) {
    if (brief.empty()) {
        brief = value;
    }
    return {std::string{words.text.in(language)}, std::string{words.brief.in(language)}, std::move(value),
            std::move(brief)};
}
std::string with_sign(int value) {
    return std::format("{}{}", value > 0 ? "+" : "", value);
}
// Points left of the full number.
BattleRow points(const Words& words, Language language, int now, int full) {
    return row_of(words, language, std::format("{} / {}", now, full), std::to_string(now));
}

bool known(const sim::TacticalState& state, int ship) {
    return ship >= 0 && ship < state.combat.count && ship < state.combat.ships.count();
}

}  // namespace

// ---- contents ------------------------------------------------------------------------------------------------------

bool battle_ship_cloaked(const sim::TacticalState& state, int ship, int viewer) {
    constexpr int kHidden = 4;
    return ship > 0 && known(state, ship) && state.combat.ships.u8(ship, sf::cloak_state) == kHidden &&
           state.combat.ships.u8(ship, sf::owner) != viewer;
}

bool hide_battle_turn(TacticalPanel& panel, const sim::TacticalState& state, int shown, int viewer, Language language) {
    const std::string_view hidden = language == Language::german ? "Getarnt" : "Cloaked";
    const sim::RecordTable& K = state.combat.stacks;
    if (const int m = panel.stack.stack; m >= 0 && m < K.count() && K.u8(m, sim::mf::target_is_stack) == 0 &&
                                         battle_ship_cloaked(state, K.i16(m, sim::mf::target), viewer)) {
        panel.stack.title = hidden;  // fighters on their way home to it
    }
    if (!battle_ship_cloaked(state, shown, viewer)) {
        return false;
    }
    panel.left = {};
    panel.instead = hidden;
    panel.lines.clear();
    panel.systems.clear();
    return true;
}

std::string battle_range_text(std::int64_t low, std::int64_t high, bool brief) {
    constexpr std::int64_t kThousand = 1000;
    const auto number = [brief](std::int64_t v) {
        return brief && v >= kThousand ? std::format("{}k", v / kThousand) : std::to_string(v);
    };
    const std::string a = number(low), b = number(high);
    return a == b ? a : a + "-" + b;
}

std::vector<BattleNumbers> battle_numbers(const sim::TacticalState& state, const sim::TacticalBattle& battle,
                                          const sim::CombatRules& rules, int ship, TacticalTarget target) {
    std::vector<BattleNumbers> out;
    if (!known(state, ship)) {
        return out;
    }
    const sim::RecordTable& S = state.combat.ships;
    const bool stack = target.stack >= 0;
    const bool foe = stack ? state.combat.stacks.i16(target.stack, sim::mf::owner) != S.u8(ship, sf::owner)
                           : known(state, target.ship) && S.u8(target.ship, sf::owner) != S.u8(ship, sf::owner);
    const int at = !foe ? -1 : stack ? target.stack : target.ship;
    for (int k = 0; k < static_cast<int>(kBattleWindowRows); ++k) {
        const int weapon = S.i16(ship, sf::weapon(k, sf::w_id));
        if (weapon == 0) {
            continue;
        }
        const sim::ShotForecast f =
            battle.shot_forecast(ship, weapon, S.u16(ship, sf::weapon(k, sf::w_mods)), at, foe && stack);
        BattleNumbers n{.row = k, .each = "-", .volley = "-", .chance = "-"};
        if (f.damages()) {
            n.each = battle_range_text(f.low, f.high);
            if (const std::int64_t shots = std::int64_t{tactical_slot_shots(state, rules, ship, k)} * f.shots;
                shots > 0) {
                n.volley = battle_range_text(f.low * shots, f.high * shots);
            }
        }
        if (at >= 0 && f.chance >= 0 && battle.slot_reaches(ship, k, at, stack)) {
            n.chance = std::format("{}%", f.chance);
        }
        out.push_back(std::move(n));
    }
    return out;
}

std::vector<int> battle_ships_to_move(const sim::TacticalState& state, int viewer) {
    const sim::RecordTable& S = state.combat.ships;
    constexpr int kEnd = -10;
    int length = 0;
    while (length < sim::kTacticalTurnList && state.turn_list[static_cast<std::size_t>(length)] != kEnd) {
        ++length;
    }
    std::vector<int> out;
    for (int k = 1; k <= length; ++k) {  // from the one after the current ship round to it
        const int at = (std::max(state.turn_ptr, 0) + k) % length;
        const int ship = state.turn_list[static_cast<std::size_t>(at)];
        constexpr int kFree = 0xFF;  // held in stasis it gets no turn (Combat::functional)
        const bool gone = !known(state, ship) || S.u8(ship, sf::removed) != 0 || S.u8(ship, sf::departed) != 0 ||
                          S.u8(ship, sf::stasis_by) != kFree;
        if (gone || ship == state.current || S.u8(ship, sf::owner) != viewer ||
            (ship == 0 && sim::planet_garrison(state).defences.empty())) {
            continue;
        }
        if (std::ranges::find(out, ship) == out.end()) {
            out.push_back(ship);
        }
    }
    return out;
}

std::vector<BattleRow> battle_system_rows(const sim::TacticalState& state, const sim::TacticalBattle* battle,
                                          const sim::CombatRules& rules, const sim::DesignRules* design, int ship,
                                          Language language) {
    std::vector<BattleRow> out;
    if (!known(state, ship)) {
        return out;
    }
    const sim::RecordTable& S = state.combat.ships;
    const bool planet = ship == 0;
    const bool monster = !planet && sim::layout_of(state.combat.players).from_monsters(S.u8(ship, sf::original_owner));
    const int full_shield = S.i16(ship, sf::shield_max);
    if (planet) {
        // No points and no sides: what every hit loses. The first word counts for the defences (with the owner's ship
        // shield), the second one for the colony behind them (TacticalBattle::planet_damage).
        const bool defended = !sim::planet_garrison(state).defences.empty();
        const int less = std::max<int>(S.i16(0, sf::shield_facing + (defended ? 0 : 2)), 0);
        out.push_back(row_of(kShields, language, less > 0 ? std::to_string(less) : std::string{kNobody.in(language)}));
    } else if (full_shield <= 0) {
        out.push_back(row_of(kShields, language, std::string{kNobody.in(language)}));
    } else if (battle != nullptr) {
        out.push_back(points(kShields, language, battle->shield_towards(ship, state.current), full_shield));
    } else {
        out.push_back(row_of(kShields, language, std::to_string(full_shield)));
    }
    if (planet) {
        if (design != nullptr) {
            const int full = sim::planet_structure(state, rules, *design);
            out.push_back(points(kStructure, language, std::max(full - S.i16(0, sf::structure_damage), 0), full));
        }
    } else {
        if (!monster) {
            const int armour = S.i16(ship, sf::armour);
            if (design != nullptr) {
                out.push_back(points(kArmour, language, armour,
                                     sim::combat_ship_window(state, rules, *design, ship).full_armour));
            } else {
                out.push_back(row_of(kArmour, language, std::to_string(armour)));
            }
        }
        const int structure = S.i16(ship, sf::structure_max);
        out.push_back(points(kStructure, language, structure - S.i16(ship, sf::structure_damage), structure));
    }
    out.push_back(row_of(kDefence, language, with_sign(S.i16(ship, sf::beam_defence))));
    if (!planet) {
        out.push_back(row_of(kEvasion, language, std::format("{}%", S.i16(ship, sf::missile_defence))));
    }
    if (battle != nullptr && known(state, state.current)) {
        out.push_back(row_of(kDistance, language, std::to_string(battle->range_to_ship(state.current, ship))));
    }
    return out;
}

std::vector<BattleRow> battle_crew_rows(const sim::TacticalState& state, int ship, Language language) {
    std::vector<BattleRow> out;
    if (!known(state, ship)) {
        return out;
    }
    const sim::RecordTable& S = state.combat.ships;
    out.push_back(row_of(kAttack, language, with_sign(S.i16(ship, sf::beam_attack))));
    out.push_back(row_of(kDefence, language, with_sign(S.i16(ship, sf::beam_defence))));
    if (ship == 0) {
        const sim::PlanetGarrison g = sim::planet_garrison(state);
        out.push_back(row_of(kMarines, language, std::to_string(g.infantry)));
        out.push_back(row_of(kTanks, language, std::to_string(g.tanks)));
        return out;
    }
    out.push_back(row_of(kEvasion, language, std::format("{}%", S.i16(ship, sf::missile_defence))));
    constexpr int kNoMarines = 0xFF;
    if (S.u8(ship, sf::marines) != kNoMarines) {
        out.push_back(row_of(kMarines, language, std::to_string(S.u8(ship, sf::marines))));
    }
    return out;
}

std::optional<std::size_t> battle_window_row(render::Point point) noexcept {
    constexpr std::int32_t kLastRow = 467;
    if (point.y < kTacticalRowY || point.y > kLastRow) {
        return std::nullopt;
    }
    const auto row = static_cast<std::size_t>((point.y - kTacticalRowY) / kTacticalRowH);
    return row < kBattleWindowRows ? std::optional{row} : std::nullopt;
}

}  // namespace openmoo2::ui
