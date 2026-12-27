// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Several people at one computer: the spies a report names do not tell what the other one has ordered in this turn
// (#1521). No game data.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <utility>

#include "../new_game_input.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kMet = 0x584, kSpies = 0xE57;

// Two people who have met; the second one has five spies at home and three with the first one.
app::Session game(save::SidecarMode mode) {
    constexpr std::array<sim::HumanSetup, 2> kHumans{{{5, 0}, {2, 3}}};
    sim::NewGameSettings s;
    s.players = 4;
    s.galaxy_size = 1;
    s.tech_level = 1;
    auto made = save::build_new_game_save(
        test::make_input(s, 0x13572468, test::plain_picks(), std::span<const sim::HumanSetup>{kHumans}), "test");
    REQUIRE(made.has_value());
    made->players[0].raw[kMet + 1] = made->players[1].raw[kMet] = 1;
    made->players[1].raw[kSpies + 1] = 5;
    made->players[1].raw[kSpies] = 3 | 0x40;  // the two upper bits are their task
    app::Session out;
    out.save = std::make_shared<const save::SaveFile>(std::move(*made));
    out.game_mode = mode;
    out.comforts = ComfortFeatures{};  // orders can be taken back
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    out.rules = std::make_shared<content::GameRules>(std::move(*rules));
    return out;
}

// `count` spies of the second person go from one empire to another (1 = his own).
void send(app::Session& s, std::uint8_t from, std::uint8_t to, std::uint8_t count) {
    s.viewer = 1;
    s.undo.observe(s);
    const auto r =
        app::issue_command(s, {.player = 1, .order = sim::SendSpies{.from = from, .to = to, .count = count}});
    INFO(r.message);
    REQUIRE(r.ok());
    s.undo.observe(s);
}

// The number the report about `empire` names to `viewer`.
int told(app::Session& s, std::uint16_t viewer = 0, std::size_t empire = 1) {
    s.viewer = viewer;
    return app::spies_before_orders(s, empire, s.save->players[empire].raw[kSpies + viewer] & sim::kMostSpies);
}

}  // namespace

TEST_CASE("seats: a report names the spies the turn began with, not those just sent", "[app][hotseat]") {
    app::Session s = game(save::SidecarMode::modern);
    CHECK(told(s) == 3);
    send(s, 1, 0, 4);
    REQUIRE((s.save->players[1].raw[kSpies] & sim::kMostSpies) == 7);
    CHECK(told(s) == 3);
    send(s, 0, 1, 6);
    CHECK(told(s) == 3);

    // Saved and loaded: the orders come back with the journal of the game.
    save::Sidecar kept;
    kept.remake_version = "1.0.0";
    kept.rules_hash = kept.save_sha256 = std::string(64, '0');
    kept.journal = s.journal;
    const auto text = save::serialize_sidecar(kept);
    REQUIRE(text.has_value());
    const auto read = save::parse_sidecar(*text);
    REQUIRE(read.has_value());
    app::Session loaded = game(save::SidecarMode::modern);
    loaded.save = s.save;
    loaded.journal = read->journal;
    CHECK(told(loaded) == 3);
    // A save without it (an original one) names what the game holds.
    loaded.journal.clear();
    CHECK(told(loaded) == 1);

    // Taken back: nothing of the order is left to take off.
    s.viewer = 1;
    REQUIRE(s.undo.take_back(s).has_value());
    REQUIRE((s.save->players[1].raw[kSpies] & sim::kMostSpies) == 7);
    CHECK(told(s) == 3);

    // The turn has run: now they are there, and the old orders do not count any more.
    auto next = std::make_shared<save::SaveFile>(*s.save);
    ++next->header.stardate_x10;
    s.save = std::move(next);
    CHECK(told(s) == 7);
}

TEST_CASE("seats: after turn 30,535 the spies just sent are left out as well (#1521, #1464)", "[app][hotseat]") {
    app::Session s = game(save::SidecarMode::modern);
    auto late = std::make_shared<save::SaveFile>(*s.save);
    late->header.raw[save::kStardateHighOffset] = 1;
    REQUIRE(save::full_stardate(*late) > 0xFFFF);
    s.save = std::move(late);
    send(s, 1, 0, 4);
    REQUIRE(save::full_stardate(*s.save) > 0xFFFF);
    CHECK(told(s) == 3);
}

TEST_CASE("seats: Classic and a game of one person name the spies as they are", "[app][hotseat]") {
    app::Session classic = game(save::SidecarMode::classic);
    send(classic, 1, 0, 4);
    CHECK(told(classic) == 7);
    app::Session one = game(save::SidecarMode::modern);
    send(one, 1, 0, 4);
    auto alone = std::make_shared<save::SaveFile>(*one.save);
    save::set_game_mode(*alone, save::GameMode::single);
    one.save = std::move(alone);
    CHECK(told(one) == 7);
}
