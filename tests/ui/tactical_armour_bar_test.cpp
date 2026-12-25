// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The armour bar of the battle panel for orbital bases and for ships without a drive (#915). Every expected number was
// read in the original's own code (0x2cbcc, routine oracle, 2026-12-25).
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ship_window.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/tactical_panel.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kCampaignShip = 0x1E, kBuildings = 0x136;
constexpr std::array<int, 3> kBaseBuilding{40, 8, 41}, kBasePoints{60, 90, 120}, kBaseStructure{60, 90, 120};
constexpr std::array<int, 6> kArmourPercent{0, 100, 300, 500, 700, 900};  // armour types 1 to 6

TurnRules classic() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// A battle at a colony; record 1 has no drive and is no ship of the campaign: an orbital base.
TacticalState siege() {
    TacticalState s;
    s.combat = CombatState(2, 1, 8, 1);
    s.combat.colony_slot = 0;
    s.combat.ships.w16(1, kCampaignShip, -1);
    return s;
}
// The colony's base: 0 small, 1 middle, 2 large, -1 none.
void build(TacticalState& s, int base) {
    for (int k = 0; k < 3; ++k) {
        s.combat.colony_tab.w8(0, kBuildings + kBaseBuilding[static_cast<std::size_t>(k)], k == base ? 1 : 0);
    }
}

}  // namespace

TEST_CASE("tactical panel: every whole orbital base has a whole armour bar (#915)", "[ui][tactical]") {
    const TurnRules rules = classic();
    TacticalState s = siege();
    RecordTable& S = s.combat.ships;
    const auto lost = [&](int armour) {
        S.w16(1, sf::armour, armour);
        return ui::tactical_panel_ship(s, 1, &rules.design, &rules.combat).upper_lost;
    };
    for (std::size_t base = 0; base < 3; ++base) {
        build(s, static_cast<int>(base));
        for (std::size_t type = 0; type < kArmourPercent.size(); ++type) {
            for (const bool reinforced : {false, true}) {
                for (const bool heavy : {false, true}) {
                    CAPTURE(base, type + 1, reinforced, heavy);
                    const int factor = 100 + kArmourPercent[type];
                    const int full = kBasePoints[base] * factor / 100 * (heavy ? 3 : 1);
                    S.w8(1, sf::hull_class, static_cast<int>(base) + 2);
                    S.w8(1, sf::armour_type, static_cast<int>(type) + 1);
                    S.w16(1, sf::structure_max, kBaseStructure[base] * factor / 100 * (reinforced ? 3 : 1));
                    S.w8(1, sf::specials + 1, heavy ? 1 << (sp::pierce_immune - 8) : 0);
                    CHECK(lost(full) == -1);
                    CHECK(lost(full / 2) == 22);
                    CHECK(lost(0) == 44);
                    S.w16(1, sf::armour, full);  // the numbers beside the bar say the same
                    CHECK(combat_ship_window(s, rules.combat, rules.design, 1).full_armour == full);
                }
            }
        }
    }
}

TEST_CASE("tactical panel: the base of the invaders is a large one (#915)", "[ui][tactical]") {
    const TurnRules rules = classic();
    TacticalState s = siege();
    build(s, 0);
    s.combat.defender_player = layout_of(s.combat.players).code(SpecialOwner::invaders);
    s.combat.ships.w8(1, sf::armour_type, 1);
    s.combat.ships.w16(1, sf::armour, 60);
    CHECK(ui::tactical_panel_ship(s, 1, &rules.design, &rules.combat).upper_lost == 22);
}

TEST_CASE("tactical panel: the armour bar of a whole ship without a drive (#915)", "[ui][tactical]") {
    // The original measures it with the colony's base. Hull class, armour points; the bar with a small, middle and
    // large base, where 44 covers everything.
    struct Case {
        int hull, points;
        std::array<int, 3> covered;
    };
    const TurnRules rules = classic();
    TacticalState s = siege();
    RecordTable& S = s.combat.ships;
    S.w16(1, kCampaignShip, 0);
    S.w8(1, sf::armour_type, 1);
    for (const Case& c : {Case{0, 4, {41, 42, 42}}, Case{1, 10, {36, 39, 40}}, Case{2, 30, {22, 29, 33}},
                          Case{3, 50, {7, 19, 25}}, Case{4, 80, {44, 4, 14}}, Case{5, 150, {44, 44, 44}}}) {
        CAPTURE(c.hull);
        S.w8(1, sf::hull_class, c.hull);
        S.w16(1, sf::armour, c.points);
        for (int base = -1; base < 3; ++base) {
            CAPTURE(base);
            build(s, base);
            s.combat.fast_without_drive = false;
            CHECK(ui::tactical_panel_ship(s, 1, &rules.design, &rules.combat).upper_lost ==
                  (base < 0 ? 0 : c.covered[static_cast<std::size_t>(base)]));
            s.combat.fast_without_drive = true;  // with the repair it is a ship like any other
            CHECK(ui::tactical_panel_ship(s, 1, &rules.design, &rules.combat).upper_lost == -1);
        }
    }
}
