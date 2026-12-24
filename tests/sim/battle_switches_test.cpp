// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every switch of the registry that is about battles reaches a battle, however the battle is started: inside a game
// (the combat rules are part of the turn rules) and from a battle file (--tactical, the combat rules alone). Goes
// through the registry, so it also holds for switches that are added later (#745).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/tactical_rules.hpp"

using namespace openmoo2::sim;

namespace {

// Switches named after battles that do not act through their rules, with the place where they do.
const std::vector<std::string_view> kElsewhere{
    "opt.combat.ship_initiative",  // how a battle is set up: TacticalSettings::initiative, in a battle file its state
                                   // (#940)
};

bool about_battles(std::string_view id) {
    return id.starts_with("fix.combat.") || id.starts_with("opt.combat.");
}

// The combat rules of a battle file with these switches. A template, because the function for the combat rules alone
// may not exist: then a battle file knows no switches, and there is nothing to compare.
template <class Rules>
bool same_in_a_battle_file(const Rules& in_a_game, const std::vector<std::string>& ids) {
    if constexpr (requires(Rules r) { apply_rule_fixes(r, ids); }) {
        Rules alone{};
        apply_rule_fixes(alone, ids);
        return alone == in_a_game;
    } else {
        return true;
    }
}

}  // namespace

TEST_CASE("rule options: every battle switch reaches a battle in a game and from a battle file (#745)",
          "[options][tactical]") {
    int battles = 0;
    std::vector<std::string> all;
    for (const RuleOptionDef& d : rule_option_registry()) {
        const std::string id{d.id};
        CAPTURE(id);
        all.push_back(id);
        TurnRules turn{};
        apply_rule_fixes(turn, std::vector<std::string>{id});
        // Both ways to a battle know the switch.
        CHECK(same_in_a_battle_file(turn.combat, {id}));
        const bool acts = turn.combat != CombatRules{} || tactical_options_from({id}) != TacticalOptions{};
        if (!about_battles(id)) {
            continue;
        }
        ++battles;
        const bool elsewhere = std::ranges::find(kElsewhere, id) != kElsewhere.end();
        CHECK(acts != elsewhere);  // forgotten in the readers, or no longer an exception
    }
    CHECK(battles > 15);
    TurnRules turn{};
    apply_rule_fixes(turn, all);
    CHECK(same_in_a_battle_file(turn.combat, all));
}
