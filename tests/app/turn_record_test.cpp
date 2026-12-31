// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The record of a turn that waits in a battle (#439): its lines, and when a save gets them.
#include "openmoo2/app/turn_record.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_record.hpp"

using namespace openmoo2;

namespace {

app::TurnRecord sample() {
    app::TurnRecord r;
    r.options.ship_initiative = true;
    r.options.battle.shields = true;
    r.options.battle.missile_warning = false;
    r.council_winner = 3;
    r.steps.push_back({.question = 0, .answer = {-1, 17}});
    auto first = std::make_shared<sim::TacticalMoves>();
    first->add({.times = 5});
    first->add({.kind = sim::TacticalMove::Kind::order, .order = {sim::TacticalOrder::Kind::move, 30, 34}});
    r.steps.push_back({.kind = app::TurnStep::Kind::battle, .moves = first, .given_up = true});
    r.steps.push_back({.kind = app::TurnStep::Kind::drop});
    auto second = std::make_shared<sim::TacticalMoves>();
    second->add({.kind = sim::TacticalMove::Kind::stop_auto, .value = 2});
    second->camera = {1120, 4, 1, 2, 3, 5, 6, 7, 8};
    r.steps.push_back({.kind = app::TurnStep::Kind::battle, .moves = second});
    r.told = true;
    r.check = [] { return std::string(64, 'a'); };
    return r;
}

}  // namespace

TEST_CASE("turn record: only the named battles skip tactical setup", "[app][battle-save]") {
    auto turn = sample();
    const auto old = app::parse_turn_record(app::format_turn_record(turn));
    REQUIRE(old.has_value());
    CHECK(old->calculated.empty());
    turn.calculated = {1, 3};
    const auto lines = app::format_turn_record(turn);
    const auto read = app::parse_turn_record(lines);
    REQUIRE(read.has_value());
    CHECK(read->calculated == turn.calculated);
    CHECK(app::format_turn_record(*read) == lines);
    for (const auto* bad : {"calculated 0", "calculated 1", "calculated 2 extra"}) {
        CHECK_FALSE(app::parse_turn_record(std::vector<std::string>{"calculated 1", bad}).has_value());
    }
}

TEST_CASE("turn record: written and read back (#439)", "[app][battle-save]") {
    const app::TurnRecord r = sample();
    const std::vector<std::string> lines = app::format_turn_record(r);
    const auto back = app::parse_turn_record(lines);
    REQUIRE(back.has_value());
    CHECK(back->again);
    CHECK(back->told);
    CHECK(back->council_winner == 3);
    CHECK(back->options.ship_initiative);
    CHECK(back->options.battle == r.options.battle);
    CHECK_FALSE(back->invader_prices.has_value());
    REQUIRE(back->steps.size() == 4);
    CHECK(back->steps[0].answer == std::pair{-1, 17});
    CHECK(back->steps[1].given_up);
    CHECK(back->steps[1].moves->list == r.steps[1].moves->list);
    CHECK(back->steps[2].kind == app::TurnStep::Kind::drop);
    CHECK(back->steps[3].moves->camera == r.steps[3].moves->camera);
    CHECK(back->saved_check == std::string(64, 'a'));
    CHECK(app::format_turn_record(*back) == lines);  // saved again before anything was done
}

// The job values the turn began with (#1028): a line of their own, only when there are some.
TEST_CASE("turn record: the remembered job values go along, damaged ones are refused (#1028)", "[app][battle-save]") {
    app::TurnRecord r = sample();
    const auto line = [](const app::TurnRecord& record) {
        for (const std::string& l : app::format_turn_record(record)) {
            if (l.starts_with("jobs")) {
                return l;
            }
        }
        return std::string{};
    };
    CHECK(line(r).empty());
    sim::JobMemory memory{.on = true, .sets = {}};
    memory.sets[0] = {.colony = 7, .empire = 2, .value = {}};
    memory.sets[0].value[1] = std::int8_t{-3};
    memory.sets[0].value[15] = std::int8_t{4};
    r.jobs = memory;
    CHECK(line(r) == "jobs 1 7 2 32770 -3 4 -1 0 0 -1 0 0");
    const auto back = app::parse_turn_record(app::format_turn_record(r));
    REQUIRE(back.has_value());
    CHECK(back->jobs == memory);
    CHECK(app::format_turn_record(*back) == app::format_turn_record(r));
    for (const char* bad : {"jobs", "jobs 1", "jobs 2 7 2 0 -1 0 0 -1 0 0", "jobs 1 7 2 1 -1 0 0 -1 0 0",
                            "jobs 1 7 2 1 200 -1 0 0 -1 0 0", "jobs 1 7 2 0 -1 0 0 -1 0 0 5",
                            "jobs 1 7 2 0 -1 0 0 -1 0 0 ", "jobs 1 99999 2 0 -1 0 0 -1 0 0", "jobs 1 x"}) {
        INFO(bad);
        CHECK_FALSE(app::parse_turn_record(std::vector<std::string>{bad}).has_value());
    }
}

// The rows of the battle's view (#507): in the same line, and only from a window that has more than 480.
TEST_CASE("turn record: the view of a battle with and without rows of its own (#507)", "[app][battle-save]") {
    app::TurnRecord r = sample();
    const auto camera = [&r] {
        for (const std::string& line : app::format_turn_record(r)) {
            if (line.starts_with("camera")) {
                return line;
            }
        }
        return std::string{};
    };
    CHECK(camera() == "camera 1120 4 1 2 3 5 6 7 8");  // as before the rows
    auto& view = r.steps.back().moves->camera;
    view = {960, 4, 1, 2, 3, 5, 6, 7, 8, 540, 30, 11, 12, 13, 25};
    CHECK(camera() == "camera 960 4 1 2 3 5 6 7 8 540 30 11 12 13 25");
    const auto back = app::parse_turn_record(app::format_turn_record(r));
    REQUIRE(back.has_value());
    CHECK(back->steps.back().moves->camera == view);
    CHECK_FALSE(
        app::parse_turn_record(std::vector<std::string>{"battle", "camera 960 4 1 2 3 5 6 7 8 540"}).has_value());
}

TEST_CASE("turn record: result boxes that still wait in the last battle (#548)", "[app][battle-save]") {
    app::TurnRecord r = sample();
    r.steps.back().moves->open_boxes = 2;
    const std::vector<std::string> lines = app::format_turn_record(r);
    CHECK(std::ranges::count(lines, std::string{"boxes 2"}) == 1);
    const auto back = app::parse_turn_record(lines);
    REQUIRE(back.has_value());
    CHECK(back->steps.back().moves->open_boxes == 2);
    CHECK_FALSE(app::parse_turn_record(std::vector<std::string>{"battle", "boxes 0"}).has_value());
    for (const int many : {1, 64, 65, 300}) {  // as many as shuttles can arrive in one step (#1623)
        CAPTURE(many);
        r.steps.back().moves->open_boxes = many;
        const auto again = app::parse_turn_record(app::format_turn_record(r));
        REQUIRE(again.has_value());
        CHECK(again->steps.back().moves->open_boxes == many);
    }
    for (const char* wrong : {"boxes -1", "boxes", "boxes x", "boxes 1 2", "boxes 99999999999"}) {
        CAPTURE(wrong);
        CHECK_FALSE(app::parse_turn_record(std::vector<std::string>{"battle", wrong}).has_value());
    }
    CHECK_FALSE(app::parse_turn_record(std::vector<std::string>{"boxes 1"}).has_value());
}

// Written only while ships are to wait, so every other save stays as it was for an older program.
TEST_CASE("turn record: ships that are still to wait in the last battle (#1154)", "[app][battle-save]") {
    app::TurnRecord r = sample();
    const auto written = [&r] {
        const std::vector<std::string> lines = app::format_turn_record(r);
        return std::ranges::count_if(lines, [](const std::string& l) { return l.starts_with("to-wait"); });
    };
    CHECK(written() == 0);
    r.steps.back().moves->to_wait = {4, 11, 2};
    const std::vector<std::string> lines = app::format_turn_record(r);
    CHECK(std::ranges::count(lines, std::string{"to-wait 4 11 2"}) == 1);
    const auto back = app::parse_turn_record(lines);
    REQUIRE(back.has_value());
    CHECK(back->steps.back().moves->to_wait == std::vector<int>{4, 11, 2});
    CHECK(app::format_turn_record(*back) == lines);
    r.steps.push_back({.kind = app::TurnStep::Kind::drop});  // a battle that is over has none
    CHECK(written() == 0);
    for (const char* bad : {"to-wait", "to-wait ", "to-wait -1", "to-wait 210", "to-wait 3 3", "to-wait 3  4",
                            "to-wait 3 ", "to-wait x"}) {
        INFO(bad);
        CHECK_FALSE(app::parse_turn_record(std::vector<std::string>{"battle", bad}).has_value());
    }
    CHECK_FALSE(app::parse_turn_record(std::vector<std::string>{"to-wait 3"}).has_value());
}

TEST_CASE("turn record: damaged lines are refused, never a crash (#439)", "[app][battle-save]") {
    for (const std::string line : {"options x", "options 70000", "switches 1 0", "council-winner 13", "answer 1 2",
                                   "check abc", "given-up", "camera 1", "step 4", "invader-prices 1 2", "nonsense"}) {
        INFO(line);
        CHECK_FALSE(app::parse_turn_record(std::vector<std::string>{line}).has_value());
    }
    CHECK_FALSE(app::parse_turn_record({}).has_value());
    std::mt19937 random(5);
    const std::vector<std::string> good = app::format_turn_record(sample());
    for (int n = 0; n < 5000; ++n) {
        std::vector<std::string> lines = good;
        std::string& line = lines[random() % lines.size()];
        line[random() % line.size()] = static_cast<char>(0x20 + random() % 0x5F);
        (void)app::parse_turn_record(lines);
    }
}

TEST_CASE("turn record: only a waiting turn of a Remake game with the switch on is saved (#439)",
          "[app][battle-save]") {
    app::Session s;
    s.game_mode = save::SidecarMode::modern;
    s.comforts = ComfortFeatures{};
    CHECK(app::turn_record_lines(s).empty());
    s.turn = std::make_shared<app::TurnRecord>(sample());
    CHECK(app::turn_record_lines(s).empty());  // it runs
    s.turn->waits = true;
    CHECK_FALSE(app::turn_record_lines(s).empty());
    s.comforts.save_in_battle = false;
    CHECK(app::turn_record_lines(s).empty());
    s.comforts = ComfortFeatures{};
    s.game_mode = save::SidecarMode::classic;
    CHECK(app::turn_record_lines(s).empty());
    s.game_mode = save::SidecarMode::modern;
    s.comforts = ComfortFeatures::none();  // the program runs in Classic
    CHECK(app::turn_record_lines(s).empty());
}

TEST_CASE("turn record: one that was read and not played on yet is saved as it was read (#1182)",
          "[app][battle-save]") {
    const std::vector<std::string> lines = app::format_turn_record(sample());
    app::Session s;
    s.game_mode = save::SidecarMode::modern;
    s.comforts = ComfortFeatures{};
    auto read = app::parse_turn_record(lines);
    REQUIRE(read.has_value());
    s.turn = std::make_shared<app::TurnRecord>(std::move(*read));
    s.turn->replaying = true;  // its turn has a worker, but has not started
    s.turn->check = [] { return std::string{}; };
    CHECK(app::turn_record_lines(s) == lines);
    s.comforts = ComfortFeatures::none();
    CHECK(app::turn_record_lines(s) == lines);
    s.game_mode = save::SidecarMode::classic;
    CHECK(app::turn_record_lines(s).empty());
    s.game_mode = save::SidecarMode::modern;
    s.turn->broken = true;  // nothing of it was read
    CHECK(app::turn_record_lines(s).empty());
    // At its place the turn's own checksum counts again.
    s.turn->broken = s.turn->replaying = false;
    s.turn->waits = true;
    s.comforts = ComfortFeatures{};
    s.turn->check = [] { return std::string(64, 'b'); };
    CHECK(app::turn_record_lines(s).back() == "check " + std::string(64, 'b'));
}

// The checksum of a battle that waits (#1636): what a later launch depends on counts, a name does not.
TEST_CASE("turn record: the checksum of a battle counts all sides and half-filled hangars", "[app][battle-save]") {
    for (const bool wide : {false, true}) {
        CAPTURE(wide);
        sim::TacticalState s;
        s.combat.players = sim::RecordTable(sim::kCombatPlayerRecord, wide ? 13 : 8);
        s.combat.ships = sim::RecordTable(sim::kCombatShipRecord, 3);
        const std::string plain = app::battle_check(s);
        const std::string older = app::battle_check(s, true);
        CHECK((plain == older) == !wide);  // up to 8 empires a save reads in older programs as before
        sim::TacticalState named = s;
        named.combat.ships.w8(1, 0, 'A');
        named.combat.players.w8(0, 0, 'B');
        CHECK(app::battle_check(named) == plain);
        for (const bool bomb : {false, true}) {
            sim::TacticalState other = s;
            auto& weapon = bomb ? other.combat.fighter_bomb_weapon : other.combat.fighter_beam_weapon;
            weapon.at(wide ? 12 : 7) = 5;
            CHECK(app::battle_check(other) != plain);
            CHECK((app::battle_check(other, true) == older) == wide);
        }
        sim::TacticalState hangar = s;
        hangar.combat.fighters_aboard[{1, 2}] = 3;
        const std::string three = app::battle_check(hangar);
        CHECK(three != plain);
        CHECK(app::battle_check(hangar, true) == older);
        hangar.combat.fighters_aboard[{1, 2}] = 2;
        CHECK(app::battle_check(hangar) != three);
    }
}
