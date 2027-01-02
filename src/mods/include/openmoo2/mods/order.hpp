// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which of the switched-on mods count, in which order, and what they make of the rule tables (docs/design/mods.md
// section 6). The same files and the same wish always give the same result.
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/mods/mod.hpp"
#include "openmoo2/package/problem.hpp"
#include "openmoo2/sim/mod_switches.hpp"

namespace openmoo2::mods {

// A mod that does not count although it is switched on.
struct LeftOut {
    std::size_t mod = 0;  // its place in the wish
    package::Said why{};
};
// Two mods that want different values for one number; the later one has it.
struct Contest {
    std::string place{};                // "economy.building_cost.7"
    std::size_t loser = 0, winner = 0;  // places in the wish
};
struct LoadOrder {
    std::vector<std::size_t> order{};  // places in the wish, the first one counts first
    std::vector<LeftOut> left_out{};
};

// `wish` holds the switched-on mods that could be read, in the player's order. A mod whose needs are not there is left
// out, one that cannot run beside another too, and mods that need each other in a circle; then whatever needs those.
// A mod whose place another one takes (`replaces`, #2957) is left out as long as that other one counts, and what needs
// it or names it is content with that one.
[[nodiscard]] LoadOrder load_order(const std::vector<std::shared_ptr<const Mod>>& wish);

struct ChangedRules {
    RuleFile numbers{};
    std::vector<Contest> contests{};
};
// The base set with the numbers of the mods in this order; the last one wins.
[[nodiscard]] ChangedRules apply_mods(const RuleFile& base, const std::vector<std::shared_ptr<const Mod>>& wish,
                                      const std::vector<std::size_t>& order, const sim::RuleLimits& limits);

struct SetSwitches {
    std::vector<sim::ModLine> lines{};  // by the option they name
    std::vector<Contest> contests{};
};
// The switches of the Rules window that the mods in this order set (#2942), line by line: the last mod that names a
// step of a setting decides the whole setting. `language`: of the mods' titles.
[[nodiscard]] SetSwitches switches_of(const std::vector<std::shared_ptr<const Mod>>& wish,
                                      const std::vector<std::size_t>& order, std::string_view language);

// The own names of the mods that count, `order` as in LoadOrder (#2490): of a thing that several name the last one has
// it. Each mod says it in `language`, else in its default language; what no mod names is not in the list.
[[nodiscard]] NameList own_names(const std::vector<std::shared_ptr<const Mod>>& wish,
                                 const std::vector<std::size_t>& order, std::string_view language);

// Why no game can go by the numbers of these mods, although each one alone is allowed. `fault` is the sentence of the
// readers of the tables, which names every number it is about ("combat.rules:29: 'combat.weapons.2.3': ...").
struct Clash {
    std::optional<std::size_t> mod{};  // place in the wish of the last mod that changes one of these numbers
    package::Problem problem{};        // with its file and line
};
[[nodiscard]] Clash clash_of(std::string_view fault, const std::vector<std::shared_ptr<const Mod>>& wish,
                             const std::vector<std::size_t>& order, const sim::RuleLimits& limits);

}  // namespace openmoo2::mods
