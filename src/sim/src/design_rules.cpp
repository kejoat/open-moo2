// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Loads the ship design tables (design_rules.hpp) from the rule file and checks that their ids stay inside them.
#include "openmoo2/sim/design_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

// All design.* tables; the research columns are taken from the research tables.
Expected<DesignRules, std::string> DesignRules::from_rule_file(const RuleFile& f) {
    DesignRules r;
    constexpr std::int32_t lo = -100000;
    constexpr std::int32_t hi = 1'000'000;
    OPENMOO2_TRY(matrix(f, "design.hull", r.hull, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.weapon", r.weapon, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.special", r.special, lo, hi));
    OPENMOO2_TRY(matrix(f, "design.shield", r.shield, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.computer", r.computer, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.drive", r.drive, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.armour", r.armour, lo, hi));
    OPENMOO2_TRY(matrix(f, "design.weapon_mod", r.weapon_mod, lo, hi));
    OPENMOO2_TRY(matrix(f, "design.fuel", r.fuel, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.ai_weights", r.ai_weights, -1, hi));
    OPENMOO2_TRY(matrix(f, "design.ai_devices", r.ai_devices, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.weapon_flags", r.weapon_flags, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.ai_wish", r.ai_wish, 0, hi));
    OPENMOO2_TRY(read_table(f, "design.ai_hull_min", 6, 1, 0, hi,
                            [&r](std::uint32_t row, std::uint32_t, std::int32_t v) { r.ai_hull_min[row] = v; }));
    OPENMOO2_TRY(read_table(f, "design.ai_refit_chance", 5, 1, 0, hi,
                            [&r](std::uint32_t row, std::uint32_t, std::int32_t v) { r.ai_refit_chance[row] = v; }));
    OPENMOO2_TRY(read_table(f, "design.unmapped_next", 1, 1, 0, hi,
                            [&r](std::uint32_t, std::uint32_t, std::int32_t v) { r.unmapped_next = v; }));
    // Every id a table names must point into a table, or a lookup would leave it.
    const auto where = [&f](std::string_view name) { return at(*f.find(name), name); };
    for (int i = 0; i < kDesignAiWishes; ++i) {
        const auto& w = r.ai_wish[static_cast<std::size_t>(i)];
        const int limit = w[2] == 0 ? kDesignSpecials : kDesignWeapons;
        if (w[1] >= limit || w[2] > 1) {
            return Unexpected{where("design.ai_wish") + " row " + std::to_string(i + 1) + ": id " +
                              std::to_string(w[1]) + " kind " + std::to_string(w[2]) + " is outside the tables"};
        }
    }
    for (int i = 0; i < kDesignAiDevices; ++i) {
        const auto& d = r.ai_devices[static_cast<std::size_t>(i)];
        if (d[1] > 1 || d[0] >= (d[1] == 0 ? kDesignSpecials : kDesignWeapons)) {
            return Unexpected{where("design.ai_devices") + " row " + std::to_string(i + 1) + ": id " +
                              std::to_string(d[0]) + " kind " + std::to_string(d[1]) + " is outside the tables"};
        }
    }
    const auto research = ResearchRules::from_rule_file(f);
    if (!research) {
        return Unexpected{research.error()};
    }
    r.field_next = research->field_next;
    r.field_tier = research->field_tier;
    r.field_cost = research->field_cost;
    r.app_field = research->app_field;
    r.app_kind = research->app_kind;
    r.field_apps = research->field_apps;
    OPENMOO2_LOG_TRACE("sim", "design rules read");
    return r;
}

}  // namespace openmoo2::sim
