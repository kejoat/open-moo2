// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ship design screen view from a crafted save (no game data): the slot's hull and weapons, the totals and the
// errors for a bad viewer or slot (docs/re/ship-design-screen.md).
#include "openmoo2/save/ship_design_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {

// The classic rules from data/rules.
content::GameRules classic_rules() {
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    return *rules;
}

// Where a design slot of a player starts in the save image.
std::size_t slot_at(std::size_t player, std::size_t slot) {
    return save::kPlayerOffset + player * save::kPlayerSize + save::kPlayerDesignNamesOffset + slot * 99;
}

// Design slot 1 of player 0: hull class 2 with one stack of three weapons of weapon id 3 and a name.
save::Bytes crafted_save() {
    save::Bytes b = test::synthetic_galaxy_save_bytes(11);
    b[save::kDifficultyOffset] = 1;
    b[0x25B] = 0;  // no colonies
    b[0x25C] = 0;
    b[save::kPlayerCountOffset] = 2;
    b[save::kPlayerCountOffset + 1] = 0;
    std::fill_n(b.begin() + static_cast<std::ptrdiff_t>(slot_at(0, 0)), 6 * 99, std::uint8_t{0});  // six empty slots
    const std::size_t at = slot_at(0, 1);
    const char name[] = "Qname";
    for (std::size_t i = 0; i < sizeof(name); ++i) {
        b[at + i] = static_cast<std::uint8_t>(name[i]);
    }
    b[at + 0x10] = 2;     // hull class
    b[at + 0x1C] = 3;     // weapon slot 0: weapon id 3 (s16)
    b[at + 0x1E] = 3;     // count
    b[at + 0x1F] = 3;     // count again
    b[at + 0x20] = 0x10;  // arc: all round
    b[at + 0x5C] = 9;     // picture
    return b;
}

}  // namespace

TEST_CASE("ship design view: the slot's hull, picture, name and weapon stack come from the design record",
          "[save][ship_design]") {
    const auto rules = classic_rules();
    const auto file = save::parse_save(crafted_save(), "crafted");
    REQUIRE(file);
    const auto view = save::to_ship_design_view(*file, 0, 1, rules.design, rules.combat, "crafted");
    if (!view) {
        FAIL(view.error().message);
    }
    CHECK(view->name == "Qname");
    CHECK(view->slot == 1);
    CHECK(view->hull == 2);
    CHECK(view->picture == 9);
    CHECK(view->hull_space == 120);  // the hull class 2 row of design.hull (no tech that enlarges it known)
    REQUIRE(view->weapons.size() == 1);
    CHECK(view->weapons[0].weapon == 3);
    CHECK(view->weapons[0].count == 3);
    CHECK(view->weapons[0].arc == 0x10);
    CHECK(view->weapons[0].cost_each >= 1);
    CHECK(view->weapons[0].space_each >= 1);
    CHECK(view->space_used >= 3 * view->weapons[0].space_each - 3);  // the stack's space is its count times each
}

TEST_CASE("ship design view: an empty slot lists neither weapons nor special systems", "[save][ship_design]") {
    const auto rules = classic_rules();
    const auto file = save::parse_save(crafted_save(), "crafted");
    REQUIRE(file);
    const auto view = save::to_ship_design_view(*file, 0, 4, rules.design, rules.combat, "crafted");
    if (!view) {
        FAIL(view.error().message);
    }
    CHECK(view->weapons.empty());
    CHECK(view->specials.empty());
}

TEST_CASE("ship design view: a slot outside 0..4 and a viewer outside the players are errors naming the value",
          "[save][ship_design]") {
    const auto rules = classic_rules();
    const auto file = save::parse_save(crafted_save(), "crafted");
    REQUIRE(file);
    const auto bad_slot = save::to_ship_design_view(*file, 0, 5, rules.design, rules.combat, "crafted");
    REQUIRE_FALSE(bad_slot);
    CHECK(bad_slot.error().message.find("design slot 5") != std::string::npos);
    const auto bad_viewer = save::to_ship_design_view(*file, 40, 0, rules.design, rules.combat, "crafted");
    REQUIRE_FALSE(bad_viewer);
    CHECK(bad_viewer.error().message.find("viewer 40") != std::string::npos);
}

TEST_CASE("ship design view: the numbers of the original and those of the battle (#851)", "[save][ship_design]") {
    auto rules = classic_rules();
    save::Bytes b = crafted_save();
    const std::size_t at = slot_at(0, 1);
    b[at + 0x13] = 1;                      // drive
    b[at + 0x17] = (1U << 2) | (1U << 5);  // the engine upgrade and the targeting special
    const auto file = save::parse_save(b, "crafted");
    REQUIRE(file);
    const auto original = save::to_ship_design_view(*file, 0, 1, rules.design, rules.combat, "crafted");
    REQUIRE(original);
    rules.combat.fix_ship_numbers = true;
    const auto fixed = save::to_ship_design_view(*file, 0, 1, rules.design, rules.combat, "crafted");
    REQUIRE(fixed);
    REQUIRE(original->specials.size() == 2);
    CHECK(fixed->combat_speed == original->combat_speed);
    CHECK(original->beam_defense == 5 * original->combat_speed + 25);
    CHECK(fixed->beam_defense == 5 * fixed->combat_speed);
    CHECK(fixed->beam_attack == original->beam_attack + 50);
    CHECK(fixed->missile_evasion == original->missile_evasion);
}

// The Remake's screen shows a design with the traits of the race, as the finished ship has them (#2313).
TEST_CASE("ship design view: the traits of the race count in the numbers when they are shown (#2313)",
          "[save][ship_design]") {
    constexpr std::size_t kDefence = save::kPlayerOffset + 0x8A5, kAttack = save::kPlayerOffset + 0x8A6,
                          kFastShips = save::kPlayerOffset + 0x8BC;
    auto rules = classic_rules();
    rules.combat.fix_ship_numbers = true;
    save::Bytes b = crafted_save();
    b[slot_at(0, 1) + 0x13] = 1;  // drive
    const auto look = [&](int defence, int attack, bool fast, bool shown) {
        b[kDefence] = static_cast<std::uint8_t>(defence);
        b[kAttack] = static_cast<std::uint8_t>(attack);
        b[kFastShips] = fast ? 1 : 0;
        const auto file = save::parse_save(b, "crafted");
        REQUIRE(file);
        rules.design.race_traits_shown = shown;
        rules.design.race_parsecs = shown ? 2 : 0;
        const auto view = save::to_ship_design_view(*file, 0, 1, rules.design, rules.combat, "crafted");
        REQUIRE(view);
        return *view;
    };
    const sim::ShipDesignView bare = look(0, 0, false, false);
    struct Want {
        int defence, attack;
        bool fast;
    };
    for (const Want& w : {Want{0, 0, false}, Want{0, 0, true}, Want{25, 20, false}, Want{-20, -20, true}}) {
        CAPTURE(w.defence, w.attack, w.fast);
        const sim::ShipDesignView hidden = look(w.defence, w.attack, w.fast, false);  // Classic
        CHECK(hidden.combat_speed == bare.combat_speed);
        CHECK(hidden.parsecs == bare.parsecs);
        CHECK(hidden.beam_attack == bare.beam_attack);
        CHECK(hidden.beam_defense == bare.beam_defense);
        CHECK(hidden.missile_evasion == bare.missile_evasion);
        const sim::ShipDesignView shown = look(w.defence, w.attack, w.fast, true);
        CHECK(shown.combat_speed == bare.combat_speed + (w.fast ? 4 : 0));
        CHECK(shown.parsecs == bare.parsecs + (w.fast ? 2 : 0));
        CHECK(shown.beam_attack == bare.beam_attack + w.attack);
        CHECK(shown.beam_defense == bare.beam_defense + w.defence + (w.fast ? 20 : 0));
        CHECK(shown.missile_evasion == bare.missile_evasion + w.defence);
        CHECK(shown.cost == bare.cost);
        CHECK(shown.space_used == bare.space_used);
    }
    // With the fix off the window of the finished ship leaves the parsecs out, as 1.31 does: so does the design
    // (#2872).
    rules.combat.fix_ship_numbers = false;
    CHECK(look(0, 0, true, true).parsecs == bare.parsecs);
    CHECK(look(0, 0, true, true).combat_speed == look(0, 0, false, true).combat_speed + 4);
}
