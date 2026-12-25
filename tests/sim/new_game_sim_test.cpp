// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The new-game set-up draws and start fleets (issue #145): rule table, C++ port against the generated cases of the
// model (leader skill rolls, whole leader / player draws, start fleets), negative controls.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "new_game_sim_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/new_game.hpp"

using namespace openmoo2;
namespace nc = openmoo2::sim::new_game_cases;

namespace {

// The classic rules from data/rules.
sim::NewGameRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::NewGameRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// The pick blocks of the generated cases.
std::vector<sim::PickBlock> picks_table() {
    std::vector<sim::PickBlock> t;
    for (const auto& r : nc::kPicks) {
        t.push_back(r);
    }
    return t;
}

// A made-up ship design that depends on player, slot and hull.
std::array<std::uint8_t, sim::kDesignBytes> design(std::uint32_t p, std::uint32_t s, std::uint8_t hull) {
    std::array<std::uint8_t, sim::kDesignBytes> d{};
    for (std::uint32_t i = 0; i < d.size(); ++i) {
        d[i] = static_cast<std::uint8_t>(p * 31 + s * 17 + i * 7);
    }
    d[0x10] = hull;
    return d;
}

// FNV-1a hash of a ship record, as the case file holds it.
std::uint64_t fnv(const std::array<std::uint8_t, sim::kShipRecordBytes>& b) {
    std::uint64_t h = 0xCBF29CE484222325ULL;
    for (const std::uint8_t x : b) {
        h = (h ^ x) * 0x100000001B3ULL;
    }
    return h;
}

}  // namespace

TEST_CASE("new game rules: the file holds every table with its shape", "[sim][newgame]") {
    const sim::NewGameRules r = classic_rules();
    CHECK(r.races == 13);
    CHECK(r.banners == 8);
    CHECK(r.names_per_race == 8);
    CHECK(r.custom_first_difficulty == 3);
    CHECK(r.leader_tech_range == 102);
    CHECK(r.fleet_average == std::array<std::int32_t, 3>{0, 0, 5});
    CHECK(r.advanced_cap == 3);
    CHECK(r.advanced_cap_tech == 4);
    CHECK(r.start_stardate_x10 == 35000);
    CHECK(r.skill_mask[0] == 1);
    CHECK(r.skill_mask[53] == 32768);
}

TEST_CASE("new game: the leader skill roll equals the model", "[sim][newgame]") {
    const sim::NewGameRules rules = classic_rules();
    int bad = 0;
    for (const auto& c : nc::kSkillCases) {
        sim::Rng rng(c.seed);
        const auto got = sim::random_skills(rng, rules, c.kind, c.count, c.flag);
        if (got[0] != c.specific || got[1] != c.common || rng.seed() != c.state) {
            ++bad;
        }
    }
    CHECK(bad == 0);
}

TEST_CASE("new game: the leader and player draws equal the model", "[sim][newgame]") {
    const sim::NewGameRules rules = classic_rules();
    const auto picks = picks_table();
    int bad = 0;
    int customised = 0;
    for (const auto& c : nc::kDrawCases) {
        sim::Rng rng(c.seed);
        const sim::LeaderStartDraws ld = sim::leader_init_draws(rng, rules);
        bool ok = rng.seed() == c.leader_state && ld.colony_special[0] == c.colony_specific &&
                  ld.colony_special[1] == c.colony_common && ld.officer_special[0] == c.officer_specific &&
                  ld.officer_special[1] == c.officer_common && ld.tech_a == c.tech_a && ld.tech_b == c.tech_b;
        const auto players = sim::draw_players(
            rng, rules, c.players, std::array{sim::HumanSetup{.race = c.human_race, .banner = c.human_banner}},
            c.difficulty, picks);
        ok = ok && rng.seed() == c.state && players.size() == c.players;
        for (std::size_t p = 0; ok && p < players.size(); ++p) {
            const auto& e = c.player[p];
            ok = players[p].race == e.race && players[p].banner == e.banner && players[p].name_index == e.name &&
                 players[p].picks == e.picks && players[p].picks_copy == e.copy;
        }
        bad += ok ? 0 : 1;
        customised += c.difficulty >= 3 ? 1 : 0;
    }
    CHECK(bad == 0);
    CHECK(customised > 20);  // the hard levels are covered
}

TEST_CASE("new game: the draws depend on the seed, the difficulty and the rule values", "[sim][newgame]") {
    const sim::NewGameRules rules = classic_rules();
    const auto picks = picks_table();
    sim::NewGameSettings s;
    s.players = 8;
    s.difficulty = 3;
    const sim::NewGameStart a = sim::new_game_start(rules, s, 5, 0, 0x11111111U, picks);
    const sim::NewGameStart b = sim::new_game_start(rules, s, 5, 0, 0x11111111U, picks);
    CHECK(a.players.size() == 8);
    CHECK(a.traits.size() == 8);
    CHECK(a.players[1].race == b.players[1].race);
    // recorded in the original: this seed gives these races, banners and ruler names (hard level, 8 players)
    const std::array<std::array<int, 3>, 8> recorded{
        {{5, 0, -1}, {0, 1, 5}, {10, 3, 6}, {4, 7, 3}, {1, 6, 1}, {9, 2, 7}, {8, 4, 3}, {2, 5, 5}}};
    for (std::size_t p = 0; p < 8; ++p) {
        CHECK(a.players[p].race == recorded[p][0]);
        CHECK(a.players[p].banner == recorded[p][1]);
        CHECK(a.players[p].name_index == recorded[p][2]);
    }
    s.difficulty = 0;
    const sim::NewGameStart c = sim::new_game_start(rules, s, 5, 0, 0x11111111U, picks);
    CHECK(c.players[2].race != a.players[2].race);
    sim::NewGameRules changed = rules;
    changed.leader_tech_range += 1;
    CHECK(sim::new_game_start(changed, s, 5, 0, 0x11111111U, picks).leaders.tech_a != c.leaders.tech_a);
    const sim::NewGameStart d = sim::new_game_start(rules, s, 5, 0, 0x11111112U, picks);
    CHECK(d.players[1].race != c.players[1].race);
}

TEST_CASE("new game: the start fleets equal the model, record for record", "[sim][newgame]") {
    const sim::NewGameRules rules = classic_rules();
    int bad = 0;
    int ships = 0;
    for (const auto& c : nc::kFleetCases) {
        sim::FleetInputs in;
        in.tech_level = c.tech_level;
        in.monsters = c.monsters;
        for (std::uint8_t i = 0; i < c.homes; ++i) {
            in.homes.push_back({c.home[i].player, c.home[i].star, c.home[i].x, c.home[i].y});
        }
        for (std::size_t p = 0; p < 8; ++p) {
            std::array<std::uint8_t, 6> h{};
            for (std::size_t s = 0; s < 6; ++s) {
                h[s] = c.hull[p][s];
            }
            in.design_hulls.push_back(h);
            in.command_points.push_back(c.points[p]);
            in.cap_tech_known.push_back(c.cap_tech[p] != 0);
        }
        const auto got = sim::start_ships(rules, in);
        bool ok = got.size() == c.ships;
        for (std::size_t i = 0; ok && i < got.size(); ++i) {
            const auto& e = c.ship[i];
            const auto rec = sim::ship_record(
                design(got[i].owner, got[i].design_slot, c.hull[got[i].owner][got[i].design_slot]), got[i]);
            ok = got[i].slot == e.slot && got[i].owner == e.owner && got[i].design_slot == e.design_slot &&
                 got[i].name_number == e.name_number && fnv(rec) == e.hash;
        }
        ships += static_cast<int>(got.size());
        bad += ok ? 0 : 1;
    }
    CHECK(bad == 0);
    CHECK(ships > 200);
}

TEST_CASE("new game: the advanced start spends a budget from the best class down", "[sim][newgame]") {
    const sim::NewGameRules rules = classic_rules();
    using V = std::vector<std::uint8_t>;
    CHECK(sim::advanced_start_slots(rules, 9, false) == V{3, 3, 0});
    CHECK(sim::advanced_start_slots(rules, 11, false) == V{3, 3, 2});
    CHECK(sim::advanced_start_slots(rules, 11, true) == V{4, 4, 0});
    CHECK(sim::advanced_start_slots(rules, 2, false) == V{0, 0});
    CHECK(sim::advanced_start_slots(rules, 5, false) == V{1, 1, 0});
    CHECK(sim::advanced_start_slots(rules, 0, false).empty());
    CHECK(sim::advanced_start_slots(rules, -4, false).empty());
}

TEST_CASE("new game: pre-warp starts have no ships, the record layout is fixed", "[sim][newgame]") {
    const sim::NewGameRules rules = classic_rules();
    sim::FleetInputs in;
    in.tech_level = 0;
    in.homes = {{0, 3, 10, 20}};
    CHECK(sim::start_ships(rules, in).empty());
    in.tech_level = 1;
    in.design_hulls = {{0, 1, 2, 3, 4, 0}};
    const auto ships = sim::start_ships(rules, in);
    REQUIRE(ships.size() == 3);
    CHECK(ships[2].design_slot == 5);
    CHECK(ships[1].name_number == 1);  // the second ship of the same hull class
    CHECK(ships[2].name_number == 2);  // the colony ship shares hull class 0
    const auto rec = sim::ship_record(design(0, 5, 0), ships[2]);
    CHECK(rec[0x5D] == 0);
    CHECK(rec[0x65] == 3);
    CHECK(rec[0x67] == 10);
    CHECK(rec[0x69] == 20);
    CHECK(rec[0x74] == 0xFF);
    CHECK(rec[0x75] == 0xFF);
    CHECK(sim::advanced_treasury(rules, 0) == 200);
    CHECK(sim::advanced_treasury(rules, -2) == 0);
}

TEST_CASE("new game: two people with the picture of one race keep their own picks (#1046)", "[sim][newgame]") {
    // As in the running original: the second one took the race used last, whose picture the first one had already.
    const sim::NewGameRules rules = classic_rules();
    const auto picks = picks_table();
    sim::PickBlock own = picks[5];
    own[12] = static_cast<std::int8_t>(own[12] == 0 ? 1 : 0);
    const std::array<sim::HumanSetup, 2> humans{{{.race = 5, .banner = 0}, {.race = 5, .banner = 1, .picks = own}}};
    sim::Rng rng(0x11111111U);
    const auto players = sim::draw_players(rng, rules, 5, humans, 1, picks);
    REQUIRE(players.size() == 5);
    CHECK(players[0].race == 5);
    CHECK(players[1].race == 5);
    sim::PickBlock first = picks[5];
    sim::remap_picks(rules, first);
    sim::remap_picks(rules, own);
    CHECK(players[0].picks == first);
    CHECK(players[1].picks == own);
    for (std::size_t p = 2; p < players.size(); ++p) {
        CHECK(players[p].race != 5);
    }
}
