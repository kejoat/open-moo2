// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of the new-game set-up (leader skill roll, computer players' races, start fleets), built from
// data/rules/<set>/newgame.rules (docs/re/new-game-sim.md, docs/tools/rule-tables.md). Plain data, no I/O.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kSkillEntries = 54;  // leader skill table entries (27 pairs)
inline constexpr std::size_t kPickCount = 31;     // pick bytes per race
inline constexpr std::size_t kCustomLevels = 2;   // hard, impossible
inline constexpr std::size_t kCustomGroup = 17;   // a count and 8 pairs "pick, value"
inline constexpr std::size_t kExtraGroup = 5;     // a count and 2 pairs
inline constexpr std::size_t kCustomRow = 170;    // 2 levels x 5 variants x 17 bytes
inline constexpr std::size_t kExtraRow = 50;      // 2 levels x 5 variants x 5 bytes
inline constexpr std::size_t kRaceRows = 13;
inline constexpr std::size_t kAiRaceRows = 14;  // the race rows of the AI personality roll (13 races + none)
inline constexpr std::size_t kAiRollColumns = 10;
inline constexpr std::size_t kStartBuildingOrder = 42;  // entries of the building list of a new colony

// The ruler names of the player's data stand in groups of so many, one group for each race.
inline constexpr std::int32_t kRulerNameGroup = 8;

// Numbers of the new game and advanced start (newgame.*).
struct NewGameRules {
    std::int32_t races = 0;
    std::int32_t banners = 0;
    std::int32_t names_per_race = 0;
    std::int32_t custom_first_difficulty = 0;
    std::int32_t custom_variants = 0;
    std::int32_t leader_tech_range = 0;
    std::int32_t start_stardate_x10 = 0;
    std::array<std::int32_t, 3> fleet_average{};
    std::int32_t advanced_cap = 0;
    std::int32_t advanced_cap_tech = 0;
    std::int32_t advanced_tech = 0;
    std::int32_t advanced_treasury_add = 0;
    std::int32_t advanced_treasury_unit = 0;
    // technologies of a new empire (docs/re/new-game-state.md "Start technologies")
    std::array<std::int32_t, 6> start_fields{};
    std::array<std::int32_t, 3> start_field_counts{};  // by start level
    std::array<std::int32_t, 7> government_apps{};     // by government, 0 = none
    RuleMatrix<3, 6> excluded_apps{};                  // government 6, pollution-proof, no food; 0 = unused
    // a colony of a new game (docs/re/advanced-start.md "The set-up of a colony")
    std::array<std::int32_t, 3> colony_building_cap{};  // by start level
    std::array<std::int32_t, kStartBuildingOrder> colony_buildings{};
    std::int32_t colony_pop_base = 0;
    std::int32_t colony_pop_factor = 0;
    std::int32_t colony_pop_divisor = 1;
    std::int32_t colony_pop_small_limit = 0;
    std::int32_t colony_pop_home = 0;
    std::int32_t freighter_base = 0;
    std::int32_t freighter_step = 1;
    std::array<std::int32_t, kSkillEntries> skill_mask{};
    std::array<std::int32_t, kSkillEntries> skill_kind{};
    std::array<std::int32_t, 31> pick_remap{};
    RuleMatrix<kRaceRows, kCustomRow> race_custom{};
    RuleMatrix<kRaceRows, kExtraRow> race_extra{};
    RuleMatrix<kAiRaceRows, kAiRollColumns> ai_race_roll{};  // AI personality by race row and roll

    // Set per game, not read from files: fix.ai.character_picks, the characters go by the picks' real values (#829).
    bool fix_character_picks = false;

    // Reads and validates every newgame.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<NewGameRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
