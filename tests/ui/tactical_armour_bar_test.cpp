// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The armour bar of the battle panel for a ship without a drive (#915): the original takes its full armour from the
// orbital bases, so a whole ship looks damaged.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/tactical_panel.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

TEST_CASE("tactical panel: a whole ship without a drive has a whole armour bar (#915)", "[ui][tactical]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    constexpr int kHull = 1;
    TacticalState s;
    s.combat = CombatState(2, 1, 8, 1);
    RecordTable& S = s.combat.ships;
    S.w16(1, 0x1E, 0);  // its ship record
    S.w8(1, sf::hull_class, kHull);
    S.w8(1, sf::armour_type, 1);  // the plainest: adds nothing
    S.w16(1, sf::structure_max, 40);
    S.w16(1, sf::armour, rules->design.hull[kHull][2]);
    for (const bool fixed : {false, true}) {
        CAPTURE(fixed);
        s.combat.fast_without_drive = fixed;
        const auto lost = ui::tactical_panel_ship(s, 1, &rules->design, &rules->combat).upper_lost;
        CHECK((lost > 0) == !fixed);
    }
    S.w16(1, 0x1E, -1);  // a base keeps the row of the bases
    S.w16(1, sf::armour, 1);
    CHECK(ui::tactical_panel_ship(s, 1, &rules->design, &rules->combat).upper_lost > 0);
}
