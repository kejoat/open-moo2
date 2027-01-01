// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which new games get a number of its own for every draw (new_game_draws.hpp, #2595): those for people at several
// computers, and no other. MOO2_LBX_DIR names the data folder for the one that makes whole games.
#include "../../src/app/src/new_game_draws.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../counted_draws.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/save.hpp"

using namespace openmoo2;

namespace {

// A network game that only is there.
class StillGame final : public app::NetGame {
public:
    void frame() override {}
    void begins_waiting() override {}
    ui::Transition goes_on(const std::string& /*name*/) override { return ui::Transition::stay(); }
    [[nodiscard]] bool may_sit(sim::PlayerId /*empire*/) const override { return true; }
    [[nodiscard]] ui::OthersView others() const override { return {}; }
    [[nodiscard]] bool over() const override { return false; }
};

// One new game for two people: its save, what the usual log says, and how many numbers it took.
struct Made {
    std::vector<std::uint8_t> bytes{};
    std::uint32_t first_turn = 0;
    std::vector<int> races{};   // of the computer players
    std::vector<int> places{};  // of the stars
    std::string log{};
    std::vector<std::uint32_t> given{};
};

Made make(const std::string& data, bool network, std::uint32_t numbers, std::optional<std::uint32_t> seed = {}) {
    app::Options options;
    options.headless = true;
    options.data_dir = data;
    options.seed = seed;
    app::Session session;
    session.program_mode = session.game_mode = save::SidecarMode::modern;
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    const auto menu = app::open_main_menu(options, session);
    REQUIRE(menu.has_value());
    const auto draws = std::make_shared<test::CountedDraws>(numbers);
    session.net_draws = draws;
    if (network) {
        session.net_game = std::make_shared<StillGame>();
    }
    log::Config config;  // the usual level
    config.read_env = false;
    config.recent_capacity = 4096;
    REQUIRE(log::init(config));
    const std::vector<app::NewGameChoices> people{{0, "ONE", 0, {}, {}}, {1, "TWO", 1, {}, {}}};
    sim::NewGameSettings settings;
    settings.players = 5;
    settings.tech_level = 2;  // the fleets of an advanced start are drawn last of all
    const auto screen = app::start_new_game(options, session, settings, people);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    Made out{.first_turn = session.save->header.rng_seed, .given = draws->given()};
    for (std::size_t p = people.size(); p < settings.players; ++p) {
        out.races.push_back(session.save->players[p].raw[0x25]);
    }
    for (std::size_t s = 0; s < session.save->star_count; ++s) {
        out.places.insert(out.places.end(), {session.save->stars[s].x, session.save->stars[s].y});
    }
    const auto bytes = save::serialize_save(*session.save, "draws");
    REQUIRE(bytes.has_value());
    out.bytes = *bytes;
    for (const std::string& line : log::recent_lines()) {
        out.log += line + "\n";
    }
    REQUIRE(log::init({}));
    return out;
}

}  // namespace

TEST_CASE("new game draws: only a network game has a source, not Classic, not with --seed (#2595)", "[app][net]") {
    app::Session session;
    session.program_mode = session.game_mode = save::SidecarMode::modern;
    const app::Options plain;
    CHECK(app::draws_of_new_game(plain, session) == nullptr);  // at one computer
    session.net_game = std::make_shared<StillGame>();
    const auto system = app::draws_of_new_game(plain, session);
    REQUIRE(system != nullptr);
    CHECK_FALSE(system->failed());
    const auto given = std::make_shared<test::CountedDraws>(3);
    session.net_draws = given;
    CHECK(app::draws_of_new_game(plain, session) == given);
    app::Options repeatable;
    repeatable.seed = 7;
    CHECK(app::draws_of_new_game(repeatable, session) == given);  // a player's network game never has a seed
    repeatable.headless = true;
    CHECK(app::draws_of_new_game(repeatable, session) == nullptr);
    session.program_mode = session.game_mode = save::SidecarMode::classic;
    CHECK(app::draws_of_new_game(plain, session) == nullptr);
}

TEST_CASE("new game draws: the numbers are the system's, and without them the draws end and say so (#2595)",
          "[app][net]") {
    app::NumberedDraws one, two;
    bool differ = false;
    for (int n = 0; n < 8; ++n) {
        differ = one.next() != two.next() || differ;
    }
    CHECK(differ);
    CHECK_FALSE(one.failed());
    int left = 2;
    app::NumberedDraws short_one([&left]() -> std::uint32_t {
        if (left-- == 0) {
            throw std::runtime_error("none left");
        }
        return 5;
    });
    CHECK(short_one.next() == 5);
    CHECK(short_one.next() == 5);
    CHECK_FALSE(short_one.failed());
    const std::uint32_t next = short_one.next();
    CHECK(short_one.failed());
    CHECK(next != short_one.next());  // whoever draws until something fits comes to an end
}

TEST_CASE(
    "new game draws: a network game is made of the given numbers, a game at one computer of its seed "
    "(#2595, needs MOO2_LBX_DIR)",
    "[app][net][newgame][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Made a = make(data, true, 11), same = make(data, true, 11), other = make(data, true, 12);
    CHECK(a.given.size() > 1000);
    CHECK(a.bytes == same.bytes);
    // Every part takes them: the computer players, the galaxy, the first turn's number, and the state behind that.
    CHECK(a.races != other.races);
    CHECK(a.places != other.places);
    const auto first_turn = std::ranges::find(a.given, a.first_turn);
    REQUIRE(first_turn != a.given.end());
    CHECK(a.given.end() - first_turn > 1);
    // Nothing in the usual log leads back to it.
    CHECK(a.log.find("seed none") != std::string::npos);
    CHECK(a.log.find(std::to_string(a.first_turn)) == std::string::npos);
    CHECK(a.log.find(std::format("{:#x}", a.first_turn)) == std::string::npos);
    // At one computer, and with --seed, no number is taken: the galaxy seed makes it, and the log names it.
    const Made hotseat = make(data, false, 11, 0x1234567);
    const Made repeatable = make(data, true, 11, 0x1234567);
    for (const Made* const made : {&hotseat, &repeatable}) {
        CHECK(made->given.empty());
        CHECK(made->first_turn == 0x1234567);
        CHECK(made->log.find("seed 0x1234567") != std::string::npos);
    }
    CHECK(hotseat.bytes == repeatable.bytes);
    CHECK(make(data, false, 11).given.empty());
}
