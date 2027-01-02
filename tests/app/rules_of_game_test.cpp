// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The one way to the rules (#1112): every table arrives, the switches of the running game are in it, and nothing old
// stays when they change. No data needed.
#include "openmoo2/app/rules_of_game.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"

using namespace openmoo2;

namespace {

std::shared_ptr<content::GameRules> tables() {
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    return std::make_shared<content::GameRules>(std::move(*rules));
}

app::Session playing(const std::shared_ptr<content::GameRules>& raw, std::vector<std::string> options) {
    app::Session s;
    s.rules = raw;
    s.sidecar = save::Sidecar{};
    s.sidecar->options = std::move(options);
    return s;
}

std::vector<std::string> every_switch() {
    std::vector<std::string> out;
    for (const sim::RuleOptionDef& d : sim::rule_option_registry()) {
        out.emplace_back(d.id);
    }
    return out;
}

}  // namespace

TEST_CASE("weapon mods: new battle values take effect in the Remake only", "[app][rules][weapon-mods]") {
    const app::Session session = playing(tables(), {});
    const RuleChangeLines changes(
        {"combat.missile_speed 0 0 19", "combat.speed_bonus 0 2 7", "design.rack_shots 0 1 11"});
    REQUIRE(session.rules.fault(changes).empty());
    const auto remake = app::rules_of_file(session, {}, changes, true);
    REQUIRE(remake);
    CHECK(remake->combat.missile_speed[0] == 19);
    CHECK(remake->design.speed_bonus[2] == 7);
    CHECK(remake->design.shots_for_rack(5) == 11);
    const auto classic = app::rules_of_file(session, {}, changes, false);
    REQUIRE(classic);
    CHECK(classic->combat.missile_speed[0] == 12);
    CHECK(classic->design.speed_bonus[2] == 5);
    CHECK(classic->design.shots_for_rack(5) == 5);
}

// With tables of one's own Classic flies by them, as before; only the number in its designs is fixed.
TEST_CASE("review 2948 again: Classic keeps the fast ships parsecs", "[app][rules]") {
    const app::Session session = playing(tables(), {});
    const RuleChangeLines changes({"movement.fast_ships_bonus 0 0 0"});
    const auto remake = app::rules_of_file(session, {}, changes, true);
    const auto classic = app::rules_of_file(session, {}, changes, false);
    REQUIRE(remake);
    REQUIRE(classic);
    CHECK(remake->design.fast_ships_parsecs == 0);
    CHECK(remake->movement.fast_ships_bonus == 0);
    CHECK(classic->design.fast_ships_parsecs == 2);
    CHECK(classic->movement.fast_ships_bonus == 0);
}

TEST_CASE("rules of the game: without a switch every table is the one that was read", "[app][rules]") {
    // A value of its own in every table: none is forgotten and none taken for another.
    const auto raw = tables();
    raw->economy.mineral_industry[0] = 1001;
    raw->research.field_cost[1] = 1002;
    raw->diplomacy.relation_bias[0] = 1003;
    raw->espionage.bonus_tech[0] = 1004;
    raw->leaders.max_experience = 1005;
    raw->events.start_stardate = 1006;
    raw->council.interval = 1007;
    raw->movement.drive_tech[0] = 1008;
    raw->ai.building_tech[0] = 1009;
    raw->design.weapon[0][0] = 1010;
    raw->combat.range_to_hit[0] = 1011;
    raw->tactical.range_tail[0] = 1012;
    raw->tactical_setup.hull_internal[0][0] = 1013;
    raw->picks_again.amount[0] = 1014;
    raw->turn_small.crew_xp_cap = 1015;
    raw->endgame.area_points = 1016;
    raw->combat.crew[0][0] = 1017;
    raw->new_game.races = 1018;
    raw->galaxy.size_limits[0] = 1019;
    raw->race.government_cost[0] = 1020;
    app::Session s = playing(raw, {});
    s.sidecar.reset();  // a Classic game without a choice has none
    s.game_mode = save::SidecarMode::classic;
    const auto play = app::play_rules(s);
    const auto fresh = app::new_game_rules(s);
    REQUIRE(play);
    REQUIRE(fresh);
    for (const app::PlayRules* r : {play.get(), static_cast<const app::PlayRules*>(fresh.get())}) {
        CHECK(r->economy.mineral_industry[0] == 1001);
        CHECK(r->research.field_cost[1] == 1002);
        CHECK(r->diplomacy.relation_bias[0] == 1003);
        CHECK(r->espionage.bonus_tech[0] == 1004);
        CHECK(r->leaders.max_experience == 1005);
        CHECK(r->events.start_stardate == 1006);
        CHECK(r->council.interval == 1007);
        CHECK(r->movement.drive_tech[0] == 1008);
        CHECK(r->ai.building_tech[0] == 1009);
        CHECK(r->design.weapon[0][0] == 1010);
        CHECK(r->combat.range_to_hit[0] == 1011);
        CHECK(r->combat == raw->combat);
        CHECK(r->tactical.range_tail[0] == 1012);
        CHECK(r->tactical_setup.hull_internal[0][0] == 1013);
        CHECK(r->picks_again.amount[0] == 1014);
        CHECK(r->small.crew_xp_cap == 1015);
        CHECK(r->endgame.area_points == 1016);
        CHECK(r->crew[0][0] == 1017);
        CHECK(r->battle == sim::TacticalOptions{});
        CHECK(r->options.empty());
    }
    CHECK(fresh->new_game.races == 1018);
    CHECK(fresh->galaxy.size_limits[0] == 1019);
    CHECK_FALSE(fresh->galaxy_options.any());
    CHECK(app::race_rules(s).government_cost[0] == 1020);
    CHECK(s.rules.identity().rules_hash == raw->rules_hash);
    CHECK(s.rules.identity().ruleset == raw->ruleset);
    CHECK(s.rules.identity().own == raw->own);
}

TEST_CASE("rules of the game: the switches of the running game are in them, never those of another", "[app][rules]") {
    const auto raw = tables();
    app::Session s = playing(raw, {"fix.economy.food_from_production"});
    s.new_game_rule_options = {"fix.leaders.spy_hunter", "opt.galaxy.no_orion", "fix.ai.character_picks"};
    const auto first = app::play_rules(s);
    CHECK(first->economy.fix_food_from_production);
    CHECK_FALSE(first->espionage.fix_spy_hunter);
    CHECK(app::play_rules(s) == first);  // made once
    // The game that is being set up has its own, with the tables of the start.
    const auto fresh = app::new_game_rules(s);
    CHECK_FALSE(fresh->economy.fix_food_from_production);
    CHECK(fresh->espionage.fix_spy_hunter);
    CHECK(fresh->new_game.fix_character_picks);
    CHECK(fresh->galaxy_options.any());
    CHECK(fresh->council.no_orion);
    // Another game is loaded, or its rules are chosen after an import: the next question gets the new ones, and who
    // still holds the old ones keeps them whole.
    s.sidecar->options = {"fix.diplomacy.human_exchange_list"};
    const auto second = app::play_rules(s);
    CHECK_FALSE(second->economy.fix_food_from_production);
    CHECK(second->diplomacy.fix_human_exchange_list);
    CHECK(first->economy.fix_food_from_production);
    s.sidecar.reset();
    CHECK_FALSE(app::play_rules(s)->diplomacy.fix_human_exchange_list);
    // Whoever kept only a reference still has the values he saw, after any number of other choices.
    s.sidecar = save::Sidecar{};
    s.sidecar->options = {"fix.colony.garrison_limit"};
    const sim::EconomyRules& kept = app::play_rules(s)->economy;  // raw rules: that is the test
    for (const std::string& id : every_switch()) {
        s.sidecar->options = {id};
        s.new_game_rule_options = {id};
        CHECK(app::play_rules(s)->options.front() == id);
        CHECK(app::new_game_rules(s)->options.front() == id);
    }
    CHECK(kept.fix_garrison_limit);
    CHECK_FALSE(kept.fix_food_from_production);
    CHECK(kept.mineral_industry == raw->economy.mineral_industry);
    s.sidecar->options = {"fix.colony.garrison_limit"};
    CHECK(&app::play_rules(s)->economy == &kept);  // asked again: the same set
    // The same tables in a second session (watching a game again) do not mix the two.
    app::Session other = playing(raw, {"fix.leaders.navigator_text"});
    s.rules = other.rules;
    CHECK(app::play_rules(other)->leaders.fix_navigator_text);
    CHECK_FALSE(app::play_rules(s)->leaders.fix_navigator_text);
    CHECK(
        app::rules_of_file(s, std::vector<std::string>{"fix.combat.capture_crew"}, {}, true)->combat.fix_capture_crew);
    CHECK_FALSE(app::play_rules(s)->combat.fix_capture_crew);
    // The tables themselves have not changed.
    CHECK_FALSE(raw->economy.fix_food_from_production);
}

TEST_CASE("rules of the game: every switch arrives as in the turn", "[app][rules]") {
    const auto raw = tables();
    app::Session s = playing(raw, every_switch());
    const auto play = app::play_rules(s);
    CHECK(play->options == s.sidecar->options);
    CHECK(play->battle == sim::tactical_options_from(s.sidecar->options));
    sim::CombatRules combat = raw->combat;
    sim::apply_rule_fixes(combat, s.sidecar->options);
    combat.whole_numbers = true;  // no switch: a game of the Remake
    CHECK(play->combat == combat);
    CHECK(play->picks_again.fix_owned_price);
    CHECK(play->movement.fix_nebula_mark);
    CHECK(play->small.fix_job_memory);
    CHECK(play->events.fix_pirate_loot);
}

TEST_CASE("rules of the game: whole numbers are in every game of the Remake and never in Classic (#1777)",
          "[app][rules]") {
    app::Session s = playing(tables(), {});
    s.new_game_rule_options = {};
    const auto has = [](const app::PlayRules& r) {
        return std::vector<bool>{r.events.whole_numbers, r.council.whole_numbers, r.research.whole_numbers,
                                 r.combat.whole_numbers, r.ai.whole_numbers,      r.endgame.whole_numbers};
    };
    // Both modes ask the same tables, one after the other.
    for (const bool classic : {false, true, false}) {
        INFO("classic " << classic);
        s.game_mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
        REQUIRE(s.program_is_classic() == classic);
        for (const std::vector<std::string>& ids : {std::vector<std::string>{}, every_switch()}) {
            s.sidecar->options = ids;
            s.new_game_rule_options = ids;
            CHECK(has(*app::play_rules(s)) == std::vector<bool>(6, !classic));
            CHECK(has(*app::new_game_rules(s)) == std::vector<bool>(6, !classic));
            CHECK(has(*app::rules_of_file(s, ids, {}, !classic)) == std::vector<bool>(6, !classic));
        }
    }
}

TEST_CASE("rules of the game: the mode of the game decides about whole numbers, not that of the program (#1777)",
          "[app][rules][mode][classic]") {
    constexpr auto kClassic = save::SidecarMode::classic, kRemake = save::SidecarMode::modern;
    app::Session s = playing(tables(), {});
    for (const auto program : {kClassic, kRemake}) {
        for (const auto game : {kClassic, kRemake}) {
            INFO("program Classic " << (program == kClassic) << ", game of Classic " << (game == kClassic));
            s.program_mode = program;
            s.game_mode = game;
            CHECK(app::play_rules(s)->events.whole_numbers == (game == kRemake));
            CHECK(app::new_game_rules(s)->events.whole_numbers == (program == kRemake));  // a new game: the program's
        }
    }
}

TEST_CASE("rules of the game: what a view tells follows the switches and the mode", "[app][rules]") {
    app::Session s;
    s.game_mode = save::SidecarMode::classic;
    CHECK_FALSE(app::session_view_options(s).orders_of_others_hidden);
    CHECK_FALSE(app::session_view_options(s).count_seen_ships);
    s.sidecar = save::Sidecar{};
    s.sidecar->options = {"fix.ui.hidden_ship_counts"};
    CHECK(app::session_view_options(s).count_seen_ships);
    CHECK_FALSE(app::session_view_options(s).orders_of_others_hidden);  // no switch: the Remake alone (#1185)
    CHECK_FALSE(app::session_view_options(s).unmet_hidden);             // the same (#1614, #1615, #1616)
    s.game_mode = save::SidecarMode::modern;
    CHECK(app::session_view_options(s).orders_of_others_hidden);
    CHECK(app::session_view_options(s).unmet_hidden);
}

TEST_CASE("rules of the game: no tables, and two threads that ask at once", "[app][rules]") {
    app::Session s;
    CHECK_FALSE(s.rules);
    CHECK(app::play_rules(s) == nullptr);
    CHECK(app::new_game_rules(s) == nullptr);
    s.rules = tables();
    CHECK(s.rules);
    s.sidecar = save::Sidecar{};
    s.sidecar->options = {"fix.colony.garrison_limit"};
    const auto ask = [&s] {
        bool right = true;
        for (int k = 0; k < 200; ++k) {
            const std::vector<std::string> none;
            right = right && app::play_rules(s)->economy.fix_garrison_limit &&
                    !app::rules_of_file(s, none, {}, true)->economy.fix_garrison_limit;
        }
        return right;
    };
    bool there = false;
    std::thread worker([&] { there = ask(); });
    const bool here = ask();
    worker.join();
    CHECK(here);
    CHECK(there);
    s.rules.reset();
    CHECK(app::play_rules(s) == nullptr);
}

// Without game data: a game with numbers of its own holds its sums in 16 bits, a game without does not (#1984).
TEST_CASE("rules of the game: with a mod's numbers the sums stay in 16 bits", "[app][rules]") {
    const auto raw = tables();
    app::Session s = playing(raw, {});
    CHECK_FALSE(app::play_rules(s)->design.stop_sums);
    CHECK_FALSE(app::play_rules(s)->combat.stop_sums);
    s.sidecar->rule_changes = RuleChangeLines{std::vector<std::string>{"design.hull 5 0 500"}};
    REQUIRE(app::play_rules(s)->design.hull[5][0] == 500);
    CHECK(app::play_rules(s)->design.stop_sums);
    CHECK(app::play_rules(s)->combat.stop_sums);
}
