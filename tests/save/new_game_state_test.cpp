// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game state of a new game with synthetic inputs (no game data; issue #182): structure, cross links, the original's
// layout, the turn loop on the result and the writer round trip. The comparison with saves the original wrote after a
// new game is data-gated: new_game_state_parity_test.cpp.
#include "openmoo2/save/new_game_state.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <set>
#include <string>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/advanced_start.hpp"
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
        sim::generate_galaxy(rules().galaxy, inputs, sim::new_game_galaxy_settings(s, in.start, rules().leaders, seed));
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
    in.colony_ship_name = "Settler";
    in.scout_name = "Eye";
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
    in.movement = &rules().movement;
    in.turn_small = &rules().turn_small;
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

TEST_CASE("new game state: every empire starts with ready ship designs, with Tactical Combat on and off",
          "[save][newgame]") {
    constexpr std::size_t kDesigns = 0x326;
    constexpr std::size_t kRecord = 99;
    const auto byte = [](const save::SaveFile& s, std::size_t p, std::size_t slot, std::size_t b) {
        return static_cast<int>(s.players[p].raw[kDesigns + slot * kRecord + b]);
    };
    const auto name = [&](const save::SaveFile& s, std::size_t p, std::size_t slot) {
        std::string n;
        for (std::size_t b = 0; b < 16 && byte(s, p, slot, b) != 0; ++b) {
            n += static_cast<char>(byte(s, p, slot, b));
        }
        return n;
    };
    for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        for (const bool tactical : {false, true}) {
            save::NewGameStateInput in = make_input(3, 1, tech, 0x5150);
            in.settings.tactical_combat = tactical;
            const auto s = save::build_new_game_save(in, "designs");
            REQUIRE(s.has_value());
            for (std::size_t p = 0; p < 3; ++p) {
                INFO("level " << int{tech} << " tactical " << tactical << " player " << p);
                const bool human = p == 0;
                for (std::size_t slot = 0; slot < 5; ++slot) {
                    INFO("design " << slot);
                    // a human below the advanced start: the scout, then the hull classes 0..3
                    const std::size_t hull = tactical && human && tech != 2 && slot > 0 ? slot - 1 : slot;
                    CHECK(byte(*s, p, slot, 0x10) == static_cast<int>(hull));
                    CHECK(byte(*s, p, slot, 0x16) > 0);                                  // armour
                    CHECK(byte(*s, p, slot, 0x5E) + 256 * byte(*s, p, slot, 0x5F) > 0);  // cost
                    CHECK(byte(*s, p, slot, 0x5C) / 8 == static_cast<int>(hull));        // picture
                    CHECK((tech == 0 || byte(*s, p, slot, 0x13) > 0));                   // drive
                    if (!tactical) {
                        CHECK(name(*s, p, slot) == "Hull" + std::to_string(slot));
                    }
                }
                if (tactical && (tech != 2 || human)) {
                    CHECK(name(*s, p, 0) == "Eye");
                    CHECK(byte(*s, p, 0, 0x18) == 0x08 * (tech > 0 ? 1 : 0));  // extra fuel once it is known
                }
                if (tech == 1) {
                    CHECK(name(*s, p, 5) == "Settler");
                    CHECK(byte(*s, p, 5, 0x11) == 1);
                } else if (tactical && human) {
                    CHECK(name(*s, p, 5).empty());
                } else {
                    CHECK(byte(*s, p, 5, 0x10) == 5);
                    CHECK(byte(*s, p, 5, 0x5C) == 0x2B);
                }
            }
            if (tech == 1) {  // the two scouts are copies of the first design
                for (std::size_t i = 0; i < 2; ++i) {
                    const auto& ship = s->ships[i].raw;
                    CHECK(static_cast<int>(ship[0x5C]) == byte(*s, ship[0x63], 0, 0x5C));
                    CHECK(static_cast<int>(ship[0x18]) == byte(*s, ship[0x63], 0, 0x18));
                    CHECK(static_cast<int>(ship[0x1C]) == byte(*s, ship[0x63], 0, 0x1C));
                }
            }
        }
    }
}

TEST_CASE("new game state: an advanced start has settled colonies, equal fleets and explored stars",
          "[newgame][save]") {
    const auto in = make_input(5, 1, 2, 0x13572468);
    CHECK(in.galaxy.offers.size() == 10);  // two leaders for every empire of these plain races
    const auto built = save::build_new_game_save(in, "test");
    REQUIRE(built.has_value());
    const save::SaveFile& s = *built;
    CHECK_FALSE(save::check_original_layout(s, "test").has_value());
    std::array<int, 5> colonies{};
    for (const auto& col : s.colonies) {
        if (!col.used()) {
            continue;
        }
        ++colonies.at(col.owner);
        CHECK(col.population >= 1);
        int buildings = 0;
        for (std::size_t id = 1; id < 49; ++id) {
            buildings += col.raw[0x136 + id] != 0 ? 1 : 0;
        }
        CHECK(buildings >= 1);
        CHECK(buildings <= 10);  // the list's cap and the capital
    }
    CHECK(std::all_of(colonies.begin(), colonies.end(), [&](int n) { return n == colonies[0] && n > 1; }));
    // the lowest command point total is the budget of every empire: a ship of design slot n costs n + 1
    std::array<int, 5> cost{};
    for (const auto& ship : s.ships) {
        if (ship.used() && ship.owner < 5) {
            cost.at(ship.owner) += ship.raw[0x10] + 1;
        }
    }
    CHECK(cost[0] > 0);
    CHECK(std::all_of(cost.begin(), cost.end(), [&](int n) { return n == cost[0]; }));
    for (std::size_t p = 0; p < 5; ++p) {
        const auto& raw = s.players[p].raw;
        CHECK(std::count(raw.begin() + 0xC5, raw.begin() + 0xC4 + 83, std::uint8_t{3}) == 25);
        CHECK(raw[0x36] >= 10);  // freighters
        CHECK(raw[0x36] % 5 == 0);
        CHECK(std::any_of(s.stars.begin(), s.stars.end(), [&](const save::Star& star) {
            return ((star.raw[0x33] >> p) & 1U) != 0 && ((star.raw[0x38] >> p) & 1U) == 0;
        }));
    }
    int offered = 0;
    for (std::size_t i = 0; i < save::kLeaderCount; ++i) {
        offered += s.star_gap[i * save::kLeaderRecordBytes + 0x39] == 4 ? 1 : 0;
    }
    CHECK(offered == 10);
}
