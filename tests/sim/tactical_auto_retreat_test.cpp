// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// opt.combat.auto_may_retreat (#707): the ships a person leaves to AUTO give a hopeless battle up by the rule of the
// computer players (docs/re/tactical-ai.md section 6), on an invented battle: records 1 and 3 belong to player 0,
// record 2 to player 1.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "tactical_cases.inc"

using namespace openmoo2;
using namespace openmoo2::sim;
using Step = TacticalBattle::Step;

namespace {

constexpr int kHuman = 0x64;
constexpr const char* kOption = "opt.combat.auto_may_retreat";

// The rule groups of a battle, loaded once.
struct Rules {
    CombatRules combat;
    TacticalRules tactical;
};
const Rules& classic() {
    static const Rules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto c = CombatRules::from_rule_file(*file);
        REQUIRE(c.has_value());
        const auto t = TacticalRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return Rules{*c, *t};
    }();
    return rules;
}

// Player 0 is a person on AUTO with another colony; the computer player 1 has none, so it never retreats itself.
struct Battle {
    TacticalFile file;
    std::unique_ptr<TacticalBattle> b;

    explicit Battle(bool option) {
        auto parsed = parse_tactical_state(tactical_cases::kBattles[0].state);
        REQUIRE(parsed.has_value());
        file = *parsed;
        TacticalState& s = state();
        s.ai_retreat = 0;
        s.auto_attacker = 1;
        s.refuge = {true, true};
        s.combat.players.w8(0, pf::control, kHuman);
        s.combat.players.w8(1, pf::control, 1);
        for (int i = 1; i < s.combat.count; ++i) {
            s.combat.ships.w16(i, sf::leader, -1);
            s.combat.ships.w8(i, sf::stasis_by, 0xFF);
            s.combat.ships.w8(i, sf::black_hole_by, 0xFF);
        }
        b = std::make_unique<TacticalBattle>(s, classic().combat, classic().tactical, file.pictures,
                                             option ? tactical_options_from({kOption}) : TacticalOptions{});
    }
    TacticalState& state() { return file.state; }
    RecordTable& ships() { return file.state.combat.ships; }
    // Player 0 cannot do anything to the other side.
    void disarm() {
        for (const int i : {1, 3}) {
            for (int k = 0; k < 8; ++k) {
                ships().w16(i, sf::weapon(k, sf::w_id), 0);
            }
        }
    }
};

}  // namespace

TEST_CASE("tactical: a side on AUTO judges a battle as a computer player does (#707)", "[tactical]") {
    int gave_up = 0;
    int fought = 0;
    for (const int armour : {0, 50, 300, 1000, 3000, 9000, 20000}) {
        CAPTURE(armour);
        Battle person(true);
        Battle computer(true);
        computer.state().combat.players.w8(0, pf::control, 1);
        computer.state().ai_retreat = 1;
        for (Battle* t : {&person, &computer}) {
            t->ships().w16(2, sf::armour, armour);
        }
        const int answer = person.b->retreat_check(0);
        CHECK(answer == computer.b->retreat_check(0));
        ++(answer != 0 ? gave_up : fought);
    }
    CHECK(gave_up > 0);
    CHECK(fought > 0);
}

TEST_CASE("tactical: when a side on AUTO may give up (#707)", "[tactical]") {
    Battle t(true);
    t.disarm();
    TacticalState& s = t.state();
    CHECK(t.b->retreat_check(0) == 1);
    s.auto_attacker = 0;  // the player gives the orders
    CHECK(t.b->retreat_check(0) == 0);
    s.auto_attacker = 1;
    s.refuge[0] = false;  // nowhere to go; the other side's colony does not count
    CHECK(t.b->retreat_check(0) == 0);
    s.refuge = {true, false};
    CHECK(t.b->retreat_check(0) == 1);
    t.ships().w8(2, sf::owner, 12);  // against a monster too
    CHECK(t.b->retreat_check(0) == 1);
    t.ships().w8(2, sf::owner, 1);
    const int device = sf::specials + sp::no_retreat / 8;  // the other side keeps everybody here
    t.ships().w8(2, device, t.ships().u8(2, device) | (1 << (sp::no_retreat % 8)));
    t.ships().w8(2, sf::damaged_specials + sp::no_retreat / 8, 0);
    REQUIRE(t.b->combat().has_special(2, sp::no_retreat) == 1);
    CHECK(t.b->retreat_check(0) == 0);

    Battle off(false);
    off.disarm();
    const std::uint32_t seed = off.state().combat.rng.seed();
    CHECK(off.b->retreat_check(0) == 0);
    CHECK(off.state().combat.rng.seed() == seed);
}

TEST_CASE("tactical: a hopeless battle ends with the ships on AUTO gone, not destroyed (#707)", "[tactical]") {
    for (const bool option : {true, false}) {
        CAPTURE(option);
        Battle t(option);
        t.disarm();
        RecordTable& S = t.ships();
        for (const int i : {1, 3}) {  // strong enough for the turns until they leave
            S.w16(i, sf::structure_max, 10000);
            S.w8(i, sf::drive, 3);  // and able to move
            S.w8(i, sf::base_speed, 10);
            S.w16(i, sf::drive_max, 100);
            S.w16(i, sf::drive_hp, 100);
        }
        int left = 0;
        for (int steps = 0; steps < 60 && t.b->winner() == 0 && t.b->unsupported().empty(); ++steps) {
            static_cast<void>(t.b->step());
        }
        for (const int i : {1, 3}) {
            left += S.u8(i, sf::removed) == 5 && S.u8(i, sf::retreating) == 2 ? 1 : 0;
        }
        CHECK(t.b->unsupported().empty());
        CHECK(left == (option ? 2 : 0));
        CHECK((!option || t.b->winner() == -1));
    }
}

// 1.31 asks for the colonies of the computer player, whoever the ship belongs to (docs/re/tactical-ai.md section 4).
TEST_CASE("tactical: ships on AUTO without ammunition go by the colonies of their own side (#1244)", "[tactical]") {
    for (const bool option : {false, true}) {
        for (const bool own : {false, true}) {
            for (const bool other : {false, true}) {
                CAPTURE(option, own, other);
                Battle t(option);
                TacticalState& s = t.state();
                s.ai_retreat = other ? 1 : 0;
                s.refuge = {own, other};
                RecordTable& S = t.ships();
                t.disarm();  // an unarmed ship counts as out of ammunition
                S.w16(2, sf::armour, 0);
                for (int k = 0; k < 8; ++k) {  // nobody shoots: the battle is not hopeless
                    S.w16(2, sf::weapon(k, sf::w_id), 0);
                }
                for (const int i : {1, 3}) {
                    S.w16(i, sf::structure_max, 10000);
                    S.w8(i, sf::drive, 3);
                    S.w8(i, sf::base_speed, 10);
                    S.w16(i, sf::drive_max, 100);
                    S.w16(i, sf::drive_hp, 100);
                }
                for (int steps = 0; steps < 60 && t.b->winner() == 0 && t.b->unsupported().empty(); ++steps) {
                    static_cast<void>(t.b->step());
                }
                CHECK(t.b->unsupported().empty());
                CHECK((S.u8(1, sf::retreating) != 0) == (option ? own : other));
            }
        }
    }
}

// Classic refuses the option, so its battles never have it; in the Remake it is in no preset.
TEST_CASE("tactical: Classic has no retreat of ships on AUTO (#707)", "[tactical][classic]") {
    const auto registry = rule_option_registry();
    const RuleOptionDef* def = find_rule_option(registry, kOption);
    REQUIRE(def != nullptr);
    CHECK_FALSE(def->recommended);
    CHECK_FALSE(available_in(*def, RuleMode::classic));
    CHECK_FALSE(validate_rule_options(registry, RuleMode::classic, {kOption}));
    CHECK(validate_rule_options(registry, RuleMode::remake, {kOption}));
    CHECK(sanitize_rule_options(registry, RuleMode::classic, {kOption}).empty());
    for (const auto& [mode, preset] :
         {std::pair{RuleMode::classic, RulePreset::none}, std::pair{RuleMode::classic, RulePreset::all},
          std::pair{RuleMode::classic, RulePreset::recommended}, std::pair{RuleMode::remake, RulePreset::none},
          std::pair{RuleMode::remake, RulePreset::recommended}}) {
        CHECK_FALSE(tactical_options_from(preset_options(registry, mode, preset)).auto_may_retreat);
    }
}
