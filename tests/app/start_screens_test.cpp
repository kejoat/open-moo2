// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the switches of the command line may open in a loaded game (start_screens.hpp, #1343, #1510).
#include "openmoo2/app/start_screens.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/seats.hpp"

using namespace openmoo2;

namespace {

// A new game of four empires, the first `humans` of them people at one computer.
app::Session game(std::size_t humans) {
    constexpr std::array<sim::HumanSetup, 2> kHumans{{{5, 0}, {2, 3}}};
    sim::NewGameSettings s;
    s.players = 4;
    s.galaxy_size = 1;
    s.tech_level = 1;
    auto made = save::build_new_game_save(
        test::make_input(s, 0x13572468, test::plain_picks(), std::span<const sim::HumanSetup>{kHumans}.first(humans)),
        "test");
    REQUIRE(made.has_value());
    app::Session out;
    if (humans == 1) {
        save::set_game_mode(*made, save::GameMode::single);
    }
    out.save = std::make_shared<const save::SaveFile>(std::move(*made));
    out.viewer = 0;
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    out.rules = std::make_shared<content::GameRules>(std::move(*rules));
    return out;
}

// Every switch that shows or changes a loaded game.
std::vector<app::Options> direct() {
    std::vector<app::Options> out(13);
    out[0].orders = {"tax 0 10"};
    out[1].turns = 1;
    out[2].colony = 0;
    out[3].colonies = true;
    out[4].research = true;
    out[5].planets = true;
    out[6].leaders = true;
    out[7].fleets = true;
    out[8].info = 0;
    out[9].report = 1;
    out[10].audience = 1;
    out[11].diplomacy = true;
    out[12].ship_design = true;
    return out;
}

}  // namespace

TEST_CASE("start: with several people no switch opens a screen or gives an order before one sits down",
          "[app][options][hotseat]") {
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        app::Session several = game(2);
        several.game_mode = mode;
        REQUIRE_FALSE(app::human_at_computer(several));
        app::Session one = game(1);
        one.game_mode = mode;
        CHECK(app::start_needs_player({}, several).empty());  // --load alone
        for (app::Options o : direct()) {
            CHECK_FALSE(app::start_needs_player(o, several).empty());
            CHECK(app::start_needs_player(o, one).empty());
            o.headless = true;  // a test may do everything
            CHECK(app::start_needs_player(o, several).empty());
        }
    }
}

TEST_CASE("start: a network save opens the map of its current player, so the switches work with it", "[app][options]") {
    for (const auto kind : {save::GameMode::network, save::GameMode::modem}) {
        app::Session s = game(2);
        auto other = std::make_shared<save::SaveFile>(*s.save);
        save::set_game_mode(*other, kind);
        s.save = std::move(other);
        for (const app::Options& o : direct()) {
            CHECK(app::start_needs_player(o, s).empty());
        }
    }
}

TEST_CASE("start: --colony opens an own colony only and says the same about every other number", "[app][options]") {
    const app::Session s = game(1);
    int own = -1, foreign = -1, unused = -1;
    for (int c = 0; c < static_cast<int>(s.save->colonies.size()); ++c) {
        const save::Colony& colony = s.save->colonies[static_cast<std::size_t>(c)];
        (colony.used() ? (colony.owner == 0 ? own : foreign) : unused) = c;
    }
    REQUIRE(own >= 0);
    REQUIRE(foreign >= 0);
    REQUIRE(unused >= 0);
    app::Options o;
    o.colony = own;
    CHECK(app::start_not_shown(o, s).empty());
    // The number is the only difference: the answer does not tell which colonies there are.
    const auto answer = [&](int slot) {
        o.colony = slot;
        std::string text = app::start_not_shown(o, s);
        const std::string number = std::to_string(slot);
        const auto at = text.find(number);
        REQUIRE(at != std::string::npos);
        return text.replace(at, number.size(), "N");
    };
    const std::string refused = answer(foreign);
    CHECK(answer(unused) == refused);
    CHECK(answer(static_cast<int>(s.save->colonies.size())) == refused);
    o.colony = foreign;
    o.headless = true;
    CHECK(app::start_not_shown(o, s).empty());
}

TEST_CASE("start: --report and --audience open an empire the player has met only", "[app][options]") {
    app::Session s = game(1);
    for (const bool talk : {false, true}) {
        app::Options o;
        (talk ? o.audience : o.report) = 1;
        CHECK_FALSE(app::start_not_shown(o, s).empty());
        auto met = std::make_shared<save::SaveFile>(*s.save);
        met->players[0].raw[0x584 + 1] = 1;
        app::Session after = game(1);
        after.save = met;
        CHECK(app::start_not_shown(o, after).empty());
    }
}
