// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of the ship design, built from data/rules/<set>/design.rules plus the research chain of
// research.rules (docs/re/ship-design.md, docs/tools/rule-tables.md). Plain data, no I/O; see economy_rules.hpp for the
// pattern. Components are rows (hull class, weapon id, special bit, shield / computer / drive / armour type); which
// technology gives which component is in the tables, the arithmetic stays in the code.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/battle_rule_defaults.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"
#include "openmoo2/sim/kept16.hpp"
#include "openmoo2/sim/research_rules.hpp"

namespace openmoo2::sim {

inline constexpr int kDesignHulls = 9;
inline constexpr int kDesignWeapons = 46;
inline constexpr int kDesignSpecials = 40;
inline constexpr int kDesignShields = 6;
inline constexpr int kDesignComputers = 6;
inline constexpr int kDesignDrives = 7;
inline constexpr int kDesignArmours = 7;
inline constexpr int kDesignWeaponMods = 15;
inline constexpr int kDesignFuels = 6;
inline constexpr int kDesignAiWeightRows = 48;
inline constexpr int kDesignAiDevices = 12;
inline constexpr int kDesignAiWishes = 83;
// Stable identifiers stored in the ship record for each rack choice.
inline constexpr auto kDesignRacks = battle_rule_defaults::rack_shots.values;

// Weapon behaviour rows used by the Remake design screen and ship calculations.
struct DesignBattleValues {
    std::array<std::int32_t, 5> rack_shots = battle_rule_defaults::rack_shots.values;
    std::array<std::int32_t, 5> rack_cost = battle_rule_defaults::rack_cost.values;
    std::array<std::int32_t, 5> rack_space = battle_rule_defaults::rack_space.values;
    std::array<std::int32_t, 2> arc_cost = battle_rule_defaults::arc_cost.values;
    std::array<std::int32_t, 2> arc_space = battle_rule_defaults::arc_space.values;
    std::array<std::int32_t, 4> speed_bonus = battle_rule_defaults::speed_bonus.values;
};

// The design.* tables and the research columns the design routines read.
inline constexpr int kClassicFastShipsParsecs = 2;

struct DesignRules : DesignBattleValues {
    std::int32_t fast_ships_parsecs = kClassicFastShipsParsecs;
    bool fix_fighter_space = false;         // fix.ai.fighter_space (#1032; set per game, likewise)
    bool fix_heavy_mount = false;           // fix.ai.heavy_mount (#1740; likewise)
    bool fix_design_rival = false;          // fix.ai.design_rival (#1742; likewise)
    bool fix_largest_class_simple = false;  // fix.design.largest_class_simple (#834; set per game, likewise)
    bool fix_miniaturization_loop = false;  // fix.design.miniaturization_loop (set per game, not read from files)
    bool fix_tech_of_player_zero = false;   // fix.design.tech_of_player_zero (likewise)
    bool fix_own_prices = false;            // fix.design.own_prices (likewise)
    bool refit_price_shown = false;         // opt.ui.refit_price_shown: the refit editor names the queue's price
    // The Remake's design screen (#2313): its numbers count the traits of the race, as those of the finished ship do;
    // the parsecs a race with fast ships flies farther (0 = not told). Set for the screen alone, never in Classic.
    bool race_traits_shown = false;
    std::int32_t race_parsecs = 0;
    bool one_by_one = false;  // opt.research.repeat_each_tech (#1692; set per game, likewise)
    // The game has numbers of its own (mods): a sum of a design stops at 32767 (#1984). Set per game, likewise.
    bool stop_sums = false;
    // columns: cost, space, hit points, combat scale, beam / missile / special / bomb counts, auto-resolve hit points
    RuleMatrix<kDesignHulls, 9> hull{};
    // columns: technology, kind, base space, base cost, rank, top damage
    RuleMatrix<kDesignWeapons, 6> weapon{};
    // columns: technology, space x6, cost x6, exclusion list x5, a sixth word, effect kind, effect value
    RuleMatrix<kDesignSpecials, 21> special{};
    // columns: technology, space x6, cost x6, level
    RuleMatrix<kDesignShields, 14> shield{};
    // columns: technology, cost x6, attack percent
    RuleMatrix<kDesignComputers, 8> computer{};
    // columns: technology, space x6, cost x6, combat speed full hull x6, empty hull x6, parsecs per turn
    RuleMatrix<kDesignDrives, 26> drive{};
    // columns: technology, hit point bonus percent, cost percent
    RuleMatrix<kDesignArmours, 3> armour{};
    // columns: group, cost percent change, space percent change
    RuleMatrix<kDesignWeaponMods, 3> weapon_mod{};
    // columns: technology, range in parsecs
    RuleMatrix<kDesignFuels, 2> fuel{};
    RuleMatrix<kDesignAiWeightRows, 12> ai_weights{};  // row = 6 x table + hull class
    RuleMatrix<kDesignAiDevices, 2> ai_devices{};      // id, kind (0 special bit, 1 other)
    RuleMatrix<kDesignWeapons, 3> weapon_flags{};      // flag byte A, flag byte B, allowed modifier mask
    RuleMatrix<kDesignAiWishes, 3> ai_wish{};          // list, id, kind
    std::array<std::int32_t, 6> ai_hull_min{};
    std::array<std::int32_t, 5> ai_refit_chance{};  // by difficulty: base chance in 900 of the AI's late-game refit
    std::int32_t unmapped_next = 0;
    // economy.government_ship_price, which the economy reads too: what a government makes of a price, in twelfths.
    std::array<std::int32_t, 8> government_ship_price{12, 12, 12, 12, 12, 12, 12, 12};
    // The research chain the miniaturization level follows (research.rules).
    std::array<std::int32_t, kResearchFields> field_next{};
    std::array<std::int32_t, kResearchFields> field_tier{};
    std::array<std::int32_t, kResearchFields> field_cost{};  // the weapon box sorts its list by it
    std::array<std::int32_t, kResearchApps> app_field{};
    std::array<std::int32_t, kResearchApps> app_kind{};
    std::array<std::array<std::int32_t, 4>, kResearchFields> field_apps{};  // only `one_by_one` asks for them

    // Ships built before installing a mod can have rack counts other than the five editor choices.
    [[nodiscard]] int shots_for_rack(int id) const noexcept;
    [[nodiscard]] int cost_for_rack(int id) const noexcept;
    [[nodiscard]] int space_for_rack(int id) const noexcept;

    // Reads and validates every design.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<DesignRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
