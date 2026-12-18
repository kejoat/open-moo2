// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game state of a new game with synthetic inputs (no game data; issue #182): structure, cross links, the original's
// layout, the turn loop on the result and the writer round trip. The comparison with saves the original wrote after a
// new game is data-gated: new_game_state_parity_test.cpp.
#include "openmoo2/save/new_game_state.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <set>
#include <string>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;

namespace {

sim::GalaxyInputs synthetic_inputs() {
    sim::GalaxyInputs in;
    for (int i = 0; i < 829; ++i) {
        in.star_names.push_back("Star" + std::to_string(i));
    }
    for (auto& f : in.fonts) {
        f.spacing = 1;
        for (std::size_t c = 0; c < 256; ++c) {
            f.advance[c] = static_cast<std::uint8_t>(3 + (c % 4));
        }
    }
    in.nebula_width = 120;
    in.nebula_height = 100;
    for (auto& m : in.nebula_masks) {
        m.assign(16 + 40 * 40, 0);
        m[0] = 40;
        m[2] = 40;
        for (std::size_t k = 16; k < m.size(); ++k) {
            m[k] = (k % 3 == 0) ? 9 : 0;
        }
    }
    return in;
}

const content::GameRules& rules() {
    static const content::GameRules r = [] {
        auto loaded = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        return *loaded;
    }();
    return r;
}

save::NewGameStateInput make_input(std::uint8_t players, std::uint8_t size, std::uint8_t tech, std::uint32_t seed) {
    const auto inputs = synthetic_inputs();
    sim::NewGameSettings s;
    s.players = players;
    s.galaxy_size = size;
    s.tech_level = tech;
    std::vector<sim::PickBlock> picks(13);
    for (std::size_t r = 0; r < picks.size(); ++r) {
        picks[r][1] = static_cast<std::int8_t>(r % 3);  // some variety between the races
    }
    save::NewGameStateInput in;
    in.settings = s;
    in.seed = seed;
    in.start = sim::new_game_start(rules().new_game, s, 5, 0, seed, picks);
    const auto galaxy =
        sim::generate_galaxy(rules().galaxy, inputs, sim::make_galaxy_settings(s, in.start.traits, seed));
    REQUIRE(galaxy.has_value());
    in.galaxy = *galaxy;
    in.human_ruler = "Ruler";
    in.star_names = inputs.star_names;
    for (int r = 0; r < 13; ++r) {
        in.home_star_names.push_back("Home" + std::to_string(r));
        in.race_names.push_back("Race" + std::to_string(r));
        for (int k = 0; k < 8; ++k) {
            in.ruler_names.push_back("Ruler" + std::to_string(r) + "-" + std::to_string(k));
        }
    }
    for (int d = 0; d < 6; ++d) {
        in.hull_names.push_back("Hull" + std::to_string(d));
    }
    for (std::size_t k = 0; k < save::kMonsterKinds; ++k) {
        in.monster_names[k] = "Monster" + std::to_string(k);
    }
    in.leader_pool.resize(save::kLeaderCount);
    for (std::size_t i = 0; i < in.leader_pool.size(); ++i) {
        in.leader_pool[i].fill(0);
        in.leader_pool[i][0] = 'L';
        in.leader_pool[i][0x39] = 0xFF;
        in.leader_pool[i][0x3A] = 0xFF;
        in.leader_pool[i][0x35] = 0xFF;
        in.leader_pool[i][0x36] = 0xFF;
    }
    in.new_game = &rules().new_game;
    in.research = &rules().research;
    in.design = &rules().design;
    in.economy = &rules().economy;
    in.leaders = &rules().leaders;
    in.ai = &rules().ai;
    return in;
}

}  // namespace

TEST_CASE("new game state: every empire has a home colony, its star marks and its start fleet", "[newgame][save]") {
    const auto in = make_input(5, 1, 1, 0x13572468);
    const auto built = save::build_new_game_save(in, "test");
    REQUIRE(built.has_value());
    const save::SaveFile& s = *built;
    CHECK(s.player_count == 5);
    CHECK(s.star_count == in.galaxy.stars.size());
    CHECK(s.planet_count == in.galaxy.planets.size());
    CHECK(s.header.stardate_x10 == 35000);
    CHECK_FALSE(save::check_original_layout(s, "test").has_value());
    // planet <-> colony links both ways, one colony per empire at the start
    std::set<int> owners;
    for (std::size_t c = 0; c < save::kColonySlots; ++c) {
        const auto& col = s.colonies[c];
        if (!col.used()) {
            continue;
        }
        owners.insert(col.owner);
        REQUIRE(col.planet < s.planet_count);
        CHECK(s.planets[col.planet].colony == c);
        CHECK(col.population == 8);
    }
    CHECK(owners.size() == 5);
    // three ships per empire (two warships and the colony ship) and the guardian of the special star
    int mine = 0;
    int guardians = 0;
    for (const auto& ship : s.ships) {
        if (ship.used()) {
            (ship.owner < 5 ? mine : guardians) += 1;
        }
    }
    CHECK(mine == 15);
    CHECK(guardians >= 1);
    // the players: names, colour, treasury
    CHECK(s.players[0].leader == "Ruler");
    CHECK(s.players[0].treasury_bc == 50);
    CHECK(s.players[0].raw[0x28] == 100);
    for (std::size_t p = 1; p < 5; ++p) {
        CHECK(s.players[p].raw[0x28] != 100);
    }
}

TEST_CASE("new game state: the turn loop runs on it and the result writes and reads back", "[newgame][save]") {
    const auto in = make_input(5, 1, 1, 0x2468ACE0);
    auto built = save::build_new_game_save(in, "test");
    REQUIRE(built.has_value());
    auto state = save::to_turn_state(*built, "test");
    REQUIRE(state.has_value());
    sim::TurnRules turn_rules;
    turn_rules.economy = rules().economy;
    turn_rules.research = rules().research;
    turn_rules.diplomacy = rules().diplomacy;
    turn_rules.espionage = rules().espionage;
    turn_rules.leaders = rules().leaders;
    turn_rules.events = rules().events;
    turn_rules.council = rules().council;
    turn_rules.movement = rules().movement;
    turn_rules.ai = rules().ai;
    turn_rules.small = rules().turn_small;
    for (int turn = 0; turn < 3; ++turn) {
        const sim::TurnReport report = sim::run_turn(*state, turn_rules);
        INFO("turn " << turn << ": " << report.error);
        REQUIRE(report.ok);
    }
    CHECK(state->stardate == 35003);
    REQUIRE_FALSE(save::apply_turn_state(*built, *state, "test").has_value());
    const auto bytes = save::serialize_original_save(*built, "test");
    REQUIRE(bytes.has_value());
    CHECK(bytes->size() == save::kStandardSize);
    const auto again = save::parse_save(*bytes, "again");
    REQUIRE(again.has_value());
    CHECK(again->header.stardate_x10 == 35003);
    const auto bytes2 = save::serialize_original_save(*again, "again");
    REQUIRE(bytes2.has_value());
    CHECK(*bytes == *bytes2);
}

TEST_CASE("new game state: the same inputs give the same state; the options decide the fleets", "[newgame][save]") {
    const auto a = save::build_new_game_save(make_input(3, 0, 1, 77), "a");
    const auto b = save::build_new_game_save(make_input(3, 0, 1, 77), "b");
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    CHECK(save::serialize_save(*a)->size() == save::serialize_save(*b)->size());
    CHECK(*save::serialize_save(*a) == *save::serialize_save(*b));
    // pre-warp: no ships of the empires; advanced: more colonies than empires
    const auto pre = save::build_new_game_save(make_input(3, 0, 0, 77), "pre");
    REQUIRE(pre.has_value());
    int ships = 0;
    for (const auto& ship : pre->ships) {
        ships += ship.used() && ship.owner < 3 ? 1 : 0;
    }
    CHECK(ships == 0);
    const auto adv = save::build_new_game_save(make_input(3, 0, 2, 77), "adv");
    REQUIRE(adv.has_value());
    int colonies = 0;
    for (const auto& col : adv->colonies) {
        colonies += col.used() ? 1 : 0;
    }
    CHECK(colonies > 3);
}

TEST_CASE("new game state: missing rule tables and bad counts are errors with the values", "[newgame][save]") {
    auto in = make_input(3, 0, 1, 5);
    in.ai = nullptr;
    const auto no_rules = save::build_new_game_save(in, "x");
    REQUIRE_FALSE(no_rules.has_value());
    CHECK(no_rules.error().message.find("rule table") != std::string::npos);
    in = make_input(3, 0, 1, 5);
    in.leader_pool.resize(5);
    const auto bad_pool = save::build_new_game_save(in, "x");
    REQUIRE_FALSE(bad_pool.has_value());
    CHECK(bad_pool.error().message.find("5 records") != std::string::npos);
}

TEST_CASE("new game state: a post-warp start knows more technologies, only at an average start", "[newgame][save]") {
    const auto known = [](const save::SaveFile& s, std::size_t p) {
        int n = 0;
        for (std::size_t a = 0; a < 204; ++a) {
            n += s.players[p].raw[0x117 + a] == 3 ? 1 : 0;  // the state of every technology
        }
        return n;
    };
    for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        save::NewGameStateInput in = make_input(3, 1, tech, 0x5150);
        in.settings.tactical_combat = true;
        const auto plain = save::build_new_game_save(in, "plain");
        in.post_warp_start = true;
        const auto post = save::build_new_game_save(in, "post");
        REQUIRE(plain.has_value());
        REQUIRE(post.has_value());
        for (std::size_t p = 0; p < 3; ++p) {
            INFO("level " << int{tech} << " player " << p << ": " << known(*plain, p) << " -> " << known(*post, p));
            CHECK((known(*post, p) > known(*plain, p) + 10) == (tech == 1));
            CHECK((known(*post, p) == known(*plain, p)) == (tech != 1));
        }
    }
}
