// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The signs of the battle screen with fix.combat.battle_signs (#736, #738, docs/re/original-bugs.md 2.5) on an invented
// battle: each as in the original without the switch, and as it should be with it.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>

#include "../sim/tactical_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/tactical_anim.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;
namespace sf = sim::sf;

namespace {

// The state of the first invented battle, a person plays the ship 1.
sim::TacticalState battle(bool true_signs) {
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState s = file->state;
    s.true_signs = true_signs;
    s.side_auto = 0;
    s.combat.players.w8(s.combat.ships.u8(1, sf::owner), sim::pf::control, 0x64);
    return s;
}

}  // namespace

TEST_CASE("battle repairs: a switched-off weapon shows it without ammunition, too (#736)", "[ui][tactical]") {
    using Look = ui::TacticalPanelLine::Look;
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::CombatRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    for (const bool fixed : {false, true}) {
        for (const int ammo : {0, 5}) {
            for (const bool on : {false, true}) {
                CAPTURE(fixed, ammo, on);
                sim::TacticalState s = battle(fixed);
                sim::RecordTable& S = s.combat.ships;
                for (int k = 0; k < 8; ++k) {
                    S.w16(1, sf::weapon(k, sf::w_id), 0);
                }
                S.w16(1, sf::weapon(0, sf::w_id), 14);  // missiles
                S.w8(1, sf::weapon(0, sf::w_count), 2);
                S.w8(1, sf::weapon(0, sf::w_shots), 2);
                S.w8(1, sf::weapon(0, sf::w_fired), 0);
                S.w16(1, sf::weapon(0, sf::w_ammo), ammo);
                S.w8(1, sf::weapon(0, sf::w_state), on ? 1 : 0xFF);
                const auto lines =
                    ui::tactical_weapon_lines(s, nullptr, *rules, ui::TacticalTexts{}, 1, ui::TacticalTarget{});
                REQUIRE(lines.size() == 1);
                const Look empty = Look::used;
                CHECK(lines[0].look == (on ? Look::normal : ammo == 0 && !fixed ? empty : Look::off));
                CHECK(lines[0].count_look ==
                      (on ? (ammo == 0 ? empty : Look::normal) : (ammo == 0 && !fixed ? empty : Look::off)));
            }
        }
    }
}

TEST_CASE("battle repairs: the weapon list tells how many fighters came home (#1152)", "[ui][tactical]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::CombatRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    constexpr int kFighters = 0x1C, kMissiles = 14;
    sim::TacticalState s = battle(true);
    sim::RecordTable& S = s.combat.ships;
    for (int k = 0; k < 8; ++k) {
        S.w16(1, sf::weapon(k, sf::w_id), 0);
    }
    S.w16(1, sf::weapon(0, sf::w_id), kFighters);
    S.w8(1, sf::weapon(0, sf::w_count), 3);
    S.w8(1, sf::weapon(0, sf::w_shots), 3);
    S.w16(1, sf::weapon(0, sf::w_ammo), 1);
    S.w8(1, sf::weapon(0, sf::w_state), 1);
    // The current ship's list and the one of a target in the wide panel.
    const auto text = [&](bool mounts) {
        const auto lines = ui::tactical_weapon_lines(s, nullptr, *rules, ui::TacticalTexts{}, 1, {}, mounts);
        REQUIRE(lines.size() == 1);
        CHECK(lines[0].count == "3");
        return lines[0].text;
    };
    for (const bool mounts : {false, true}) {
        CAPTURE(mounts);
        s.combat.fighters_aboard.clear();
        CHECK(text(mounts).ends_with(" x1"));  // full bays, and every battle without the switch
        s.combat.fighters_aboard[{1, 0}] = 5;
        CHECK(text(mounts).ends_with(" 5/12"));
        S.w8(1, sf::weapon(0, sf::w_count), 3);
        S.w16(1, sf::weapon(0, sf::w_ammo), 0);  // they are out
        CHECK(text(mounts).ends_with(" x0"));
        S.w16(1, sf::weapon(0, sf::w_ammo), 1);
        S.w16(1, sf::weapon(0, sf::w_id), kMissiles);  // only bays have fighters
        CHECK(text(mounts).ends_with(" x1"));
        S.w16(1, sf::weapon(0, sf::w_id), kFighters);
    }
}

TEST_CASE("battle repairs: a leader is only heard when one is on board (#738)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    for (const bool fixed : {false, true}) {
        for (const int leader : {-1, 3}) {
            for (const int roll : {1, 2}) {
                CAPTURE(fixed, leader, roll);
                sim::TacticalState s = battle(fixed);
                s.combat.ships.w16(1, sf::leader, leader);
                ui::TacticalPlayer player(
                    [](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
                player.enable(true);
                player.record({.kind = Kind::blast, .ship = 1, .x = 200, .y = 200, .roll = roll, .sphere = 3}, s);
                player.record({.kind = Kind::blast_step, .ship = 1, .frame = 0}, s);
                REQUIRE_FALSE(player.empty());
                const auto& sounds = player.front().effects;
                const bool cry = std::any_of(sounds.begin(), sounds.end(), [](const audio::EffectOrder& order) {
                    return order.effect == audio::Effect::volume_sample;  // the same entry as the sound slider's
                });
                CHECK(sounds.size() >= 2);  // the explosion itself is always heard
                CHECK(cry == (roll == 1 && (!fixed || leader >= 0)));
            }
        }
    }
}
