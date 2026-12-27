// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The job values the original remembers of the colony it calculated last, between the orders of a game (#718): a
// building sold keeps its effect until another colony is calculated. Hand-made game without data.
#include "../../src/app/src/job_memory.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../save/synthetic_save.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/remembered_rules.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr std::uint8_t kFarmBuilding = 46;  // two more food for every farmer
constexpr std::uint16_t kFoodWord = 0xE7;

// Two colonies of empire 0 at one star; colony 0 has two farmers and the building.
sim::TurnState two_colonies(sim::TurnState s) {
    for (int c = 0; c < sim::kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    for (int l = 0; l < sim::kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x3A, 0xFF);
    }
    s.num_players = 2;
    s.num_colonies = 2;
    s.num_ships = 0;
    s.num_stars = 1;
    s.num_planets = 2;
    s.stardate = 35120;
    for (int p = 0; p < 2; ++p) {
        for (int i = 0; i < sim::kPlayerRecord; ++i) {
            s.players.w8(p, i, 0);
        }
        s.players.w8(p, 0x28, p == 0 ? 100 : 1);
    }
    for (int k = 0; k < 5; ++k) {
        s.stars.w16(0, 0x4A + 2 * k, k < 2 ? static_cast<std::uint16_t>(k) : 0xFFFF);
    }
    for (int c = 0; c < 2; ++c) {
        for (int i = 0; i < sim::kColonyRecord; ++i) {
            s.colonies.w8(c, i, 0);
        }
        for (int i = 0; i < sim::kPlanetRecord; ++i) {
            s.planets.w8(c, i, 0);
        }
        s.planets.w16(c, 0, static_cast<std::uint16_t>(c));
        s.planets.w8(c, 4, 3);
        s.planets.w8(c, 5, 2);
        s.planets.w8(c, 6, 1);
        s.planets.w8(c, 8, 8);
        s.planets.w8(c, 0x0B, 2);
        s.colonies.w16(c, 2, static_cast<std::uint16_t>(c));
        s.colonies.w8(c, 0x0A, 2);
        s.colonies.w32(c, 0x0C, 0x200);
        s.colonies.w32(c, 0x10, 0x200);
        for (int k = 0; k < sim::kQueueSlots; ++k) {
            s.colonies.w16(c, 0x115 + 2 * k, 0xFFFF);
        }
    }
    s.colonies.w8(0, 0x136 + kFarmBuilding, 1);
    return s;
}

// A session with that game, Classic with `options`.
app::Session session_with(std::vector<std::string> options) {
    app::Session s;
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    s.rules = std::make_shared<const content::GameRules>(std::move(*rules));
    s.game_mode = save::SidecarMode::classic;
    s.sidecar = save::Sidecar{};
    s.sidecar->mode = save::SidecarMode::classic;
    s.sidecar->options = std::move(options);
    save::Bytes bytes = test::synthetic_galaxy_save_bytes();
    bytes[save::kDifficultyOffset] = 2;
    bytes[0x25B] = 2;  // the number of colony slots in use
    bytes[0x25C] = 0;
    for (std::size_t c = 0; c < save::kColonySlots; ++c) {  // random owners would be refused
        bytes[save::kColonyOffset + c * save::kColonySize] = save::kColonyFreeOwner;
    }
    auto parsed = save::parse_save(bytes, "s.gam");
    REQUIRE(parsed.has_value());
    const auto refused = save::apply_turn_state(*parsed, two_colonies({}), "s.gam");
    INFO((refused ? refused->message : std::string{}));
    REQUIRE_FALSE(refused.has_value());
    s.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    s.viewer = 0;
    return s;
}

int food(const app::Session& s, int colony) {
    const auto state = save::to_turn_state(*s.save);
    REQUIRE(state.has_value());
    return state->colonies.i16(colony, kFoodWord);
}

// Gives a colony the job it has: the order that calculates it and changes nothing else.
void calculate(app::Session& s, std::uint16_t colony) {
    const auto r =
        app::issue_command(s, {.player = 0, .order = sim::MoveColonists{.colony = colony, .pop = 0, .job = 0}});
    INFO(r.message);
    REQUIRE(r.ok());
}

void sell(app::Session& s) {
    const auto r =
        app::issue_command(s, {.player = 0, .order = sim::SellBuilding{.colony = 0, .building = kFarmBuilding}});
    INFO(r.message);
    REQUIRE(r.ok());
}

}  // namespace

TEST_CASE("job memory: Classic sells a building and the people go on as before until another colony is calculated",
          "[app][economy]") {
    app::Session s = session_with({});
    calculate(s, 0);
    const int with_building = food(s, 0);
    sell(s);
    CHECK(food(s, 0) == with_building);
    calculate(s, 0);
    CHECK(food(s, 0) == with_building);  // the same colony again: still remembered
    calculate(s, 1);
    calculate(s, 0);
    CHECK(food(s, 0) < with_building);
}

TEST_CASE("job memory: with the switch a sale counts at once", "[app][economy]") {
    app::Session s = session_with({"fix.economy.job_memory"});
    calculate(s, 0);
    const int with_building = food(s, 0);
    sell(s);
    CHECK(food(s, 0) < with_building);
}

TEST_CASE("job memory: a loaded game remembers the colony the load calculated last", "[app][economy]") {
    // The load goes over the colonies from the last to the first, so colony 0 is the one it remembers.
    app::Session s = session_with({});
    calculate(s, 0);
    const int with_building = food(s, 0);
    auto loaded = std::make_shared<save::SaveFile>(*s.save);
    s.forget_game();
    s.save = std::move(loaded);
    s.sidecar = save::Sidecar{};
    s.sidecar->mode = save::SidecarMode::classic;
    sell(s);
    CHECK(food(s, 0) == with_building);
}

// The rating of all colonies in step 5 of a turn uses the memory too (#975), in Classic and in a new Remake game
// (#1820). A Remake game begun before never did, and goes on so (#1030).
TEST_CASE("job memory: a new Remake game rates the colonies with it, one begun before does not (#1820)",
          "[app][economy]") {
    app::Session fresh = session_with({std::string{sim::kOriginalWays}});
    fresh.game_mode = save::SidecarMode::modern;
    fresh.sidecar->mode = save::SidecarMode::modern;
    calculate(fresh, 0);
    CHECK(fresh.remembered_jobs.memory.in_rating);
}

TEST_CASE("job memory: without the mark only Classic rates the colonies with it", "[app][economy]") {
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        app::Session s = session_with({});
        s.game_mode = mode;
        s.sidecar->mode = mode;
        for (int order = 0; order < 2; ++order) {  // the second one goes on with the memory of the first
            calculate(s, 0);
            CHECK(s.remembered_jobs.memory.on);
            CHECK(s.remembered_jobs.memory.in_rating == (mode == save::SidecarMode::classic));
        }
        // A turn that waited in a save brings its values as text, which says nothing about the mode (#1028).
        const auto waited = app::jobs_from_text(app::jobs_text(s.remembered_jobs.memory));
        REQUIRE(waited);
        CHECK(app::jobs_of_game(s, *waited) == s.remembered_jobs.memory);
    }
}

// What stands in the recording: o = order, j = job values, c = change.
std::string recorded(const app::Session& s) {
    std::string out;
    REQUIRE(s.replay.record() != nullptr);
    for (const app::ReplayEntry& e : s.replay.record()->entries) {
        out += e.kind == app::ReplayEntry::Kind::order    ? 'o'
               : e.kind == app::ReplayEntry::Kind::jobs   ? 'j'
               : e.kind == app::ReplayEntry::Kind::change ? 'c'
                                                          : '?';
    }
    return out;
}

TEST_CASE("job memory: a recording has the values where whoever plays it would have others (#1028)",
          "[app][economy][replay]") {
    for (const bool fixed : {false, true}) {
        INFO("fix.economy.job_memory " << fixed);
        app::Session s =
            session_with(fixed ? std::vector<std::string>{"fix.economy.job_memory"} : std::vector<std::string>{});
        s.game_mode = s.sidecar->mode = save::SidecarMode::modern;
        s.comforts.replays = true;
        s.replay.load(s, {});
        calculate(s, 0);  // begins with the values of a load, as whoever plays it
        calculate(s, 0);
        CHECK(recorded(s) == "oo");
        // The build screen of the other colony changes the values: no order, and the game stays byte for byte.
        s.replay.catch_up(s);
        const std::size_t before = s.replay.record()->entries.size();
        (void)app::open_build_screen(s, 1);
        s.replay.catch_up(s);
        const bool marked = s.replay.record()->entries.size() > before;
        calculate(s, 0);
        CHECK(recorded(s) == std::string{"oo"} + (marked ? "c" : "") + (fixed ? "o" : "jo"));
        // After loading nobody knows what a player has: the first step says it.
        const app::ReplayBytes bytes = s.replay.encode(s, *s.save);
        s.replay.load(s, bytes);
        const std::string so_far = recorded(s);
        calculate(s, 0);
        CHECK(recorded(s) == so_far + (fixed ? "o" : "jo"));
    }
}
