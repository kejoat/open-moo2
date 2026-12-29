// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The set-up of an advanced start (issue #283, docs/re/advanced-start.md): technologies, pops and buildings of a new
// colony, the first jobs, exploration, freighters and the leader offers. No player data.
#include "openmoo2/sim/advanced_start.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <set>

#include "openmoo2/content/rule_set.hpp"

using namespace openmoo2;

namespace {

constexpr int kFields = 0xC4, kApps = 0x117, kPicks = 0x89F, kBuildings = 0x136, kPopList = 0x0C;

// The program's rule tables, loaded once.
const content::GameRules& rules() {
    static const content::GameRules r = [] {
        auto loaded = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        return *loaded;
    }();
    return r;
}

// Two players, one with the given government.
sim::ResearchState research_state(int government) {
    sim::ResearchState s;
    s.num_players = 2;
    s.options.tactical_combat_off = 1;
    s.options.invader_attacks = 1;
    s.options.civilization_level = 2;
    s.rng.set_seed(0x13572468);
    for (int p = 0; p < 2; ++p) {
        s.players.w8(p, 0x28, p == 0 ? 100 : 1);
        s.players.w8(p, kPicks, government);
    }
    return s;
}

// Number of research fields the player has finished (state 3).
int known_fields(const sim::ResearchState& s, int p) {
    int n = 0;
    for (int f = 1; f < sim::kResearchFields; ++f) {
        n += s.players.u8(p, kFields + f) == 3 ? 1 : 0;
    }
    return n;
}

// One star with planets of empire 0: planet 0 is the colony's, the others are free.
sim::EconomyState one_colony(int size, int climate, int food) {
    sim::EconomyState s;
    s.num_players = 1;
    s.num_colonies = 1;
    for (int o = 0; o < 5; ++o) {
        s.stars.w16(0, 0x4A + 2 * o, o == 0 ? 0 : 0xFFFF);
    }
    s.planets.w16(0, 0, 0);
    s.planets.w8(0, 4, 3);
    s.planets.w8(0, 5, size);
    s.planets.w8(0, 6, 1);
    s.planets.w8(0, 8, climate);
    s.planets.w8(0, 0x0A, 2);
    s.planets.w8(0, 0x0B, food);
    s.planets.w8(0, 0x0D, 5);
    s.colonies.w16(0, 2, 0);
    for (int k = 0; k < 8; ++k) {
        s.colonies.w16(0, 0x115 + 2 * k, 0xFFFF);
    }
    s.players.w8(0, kPicks, 2);
    return s;
}

// Gives player 0 every application.
void learn_everything(sim::EconomyState& s) {
    for (int app = 1; app < sim::kResearchApps; ++app) {
        s.players.w8(0, kApps + app, 3);
    }
}

// Number of buildings in colony 0.
int buildings(const sim::EconomyState& s) {
    int n = 0;
    for (int id = 1; id < 49; ++id) {
        n += s.colonies.u8(0, kBuildings + id) != 0 ? 1 : 0;
    }
    return n;
}

// Sets up a start colony of the given level, as home world or not.
void set_up(sim::EconomyState& s, bool home, int level) {
    sim::set_up_start_colony(s, rules().economy, rules().ai, rules().new_game, 0, home, level);
}

}  // namespace

TEST_CASE("advanced start: an empire knows its 25 fields, the government decides the next form", "[newgame][sim]") {
    auto s = research_state(2);
    REQUIRE(sim::start_technologies(s, rules().research, rules().new_game, 0, 25));
    CHECK(known_fields(s, 0) == 25);
    CHECK(s.players.u8(0, 0x28) == 100);  // the human keeps the control byte
    for (const int f : rules().new_game.start_fields) {
        CHECK(s.players.u8(0, kFields + f) == 3);
    }
    // field 6: only the form that follows government 2 (or it is known already)
    for (const int app : rules().research.field_apps[6]) {
        CHECK((s.players.u8(0, kApps + app) != 0) == (app == 92));
    }
    // the same seed gives the same choices, the stream moved on
    auto again = research_state(2);
    REQUIRE(sim::start_technologies(again, rules().research, rules().new_game, 0, 25));
    CHECK(again.players.bytes() == s.players.bytes());
    CHECK(again.rng.seed() == s.rng.seed());
    CHECK(s.rng.seed() != 0x13572468U);
}

TEST_CASE("advanced start: technologies an empire can never use stay away", "[newgame][sim]") {
    struct Case {
        int pick, value;
        std::size_t row;
    };
    for (const Case c : {Case{0, 6, 0}, Case{23, 1, 1}, Case{18, 1, 2}}) {
        auto s = research_state(2);
        s.players.w8(0, kPicks + c.pick, c.value);
        REQUIRE(sim::start_technologies(s, rules().research, rules().new_game, 0, 25));
        for (const int app : rules().new_game.excluded_apps[c.row]) {
            if (app != 0) {
                INFO("pick " << c.pick << ", app " << app);
                CHECK(s.players.u8(0, kApps + app) == 0);
            }
        }
    }
}

TEST_CASE("advanced start: a race whose ships repair themselves is not offered the same with the switch (#781)",
          "[newgame][sim]") {
    constexpr int kSelfRepair = 17, kRepairApp = 4;
    for (const bool trait : {false, true}) {
        for (const bool fix : {false, true}) {
            CAPTURE(trait, fix);
            auto s = research_state(2);
            s.players.w8(0, kPicks + kSelfRepair, trait ? 1 : 0);
            REQUIRE(sim::start_technologies(s, rules().research, rules().new_game, 0, 25, fix));
            CHECK((s.players.u8(0, kApps + kRepairApp) == 0) == (trait && fix));
        }
    }
}

TEST_CASE("advanced start: pops follow the planet's limit, a home colony has at least 8", "[newgame][sim]") {
    for (int size = 0; size < 5; ++size) {
        auto s = one_colony(size, 8, 2);
        const int limit = sim::Economy(s, rules().economy).colony_race_max_pop(0, 0);
        // the limit is read with the planet's own climate, which the set-up writes into the record first
        s.colonies.w8(0, 0xE2, 8);
        const int real = sim::Economy(s, rules().economy).colony_race_max_pop(0, 0);
        CHECK(real >= limit);
        set_up(s, false, 2);
        const int six_tenths = 300 * real * 6 / 3000;
        const int want = std::max(real <= 8 ? (six_tenths + real) / 2 : six_tenths, 1);
        CHECK(s.colonies.u8(0, 0x0A) == want);
        CHECK(s.colonies.u32(0, kPopList + 4 * want) == 0);
        CHECK(s.colonies.u16(0, 0x130) == 3);
        auto h = one_colony(size, 8, 2);
        set_up(h, true, 2);
        CHECK(h.colonies.u8(0, 0x0A) == std::max(want, 8));
        auto average = one_colony(size, 8, 2);
        set_up(average, true, 1);
        CHECK(average.colonies.u8(0, 0x0A) == 8);
    }
}

TEST_CASE("advanced start: buildings in list order up to the cap and the pops", "[newgame][sim]") {
    // Without technologies only the capital of the home world.
    auto none = one_colony(2, 8, 2);
    set_up(none, false, 2);
    CHECK(buildings(none) == 0);
    auto home = one_colony(2, 8, 2);
    set_up(home, true, 2);
    CHECK(buildings(home) == 1);
    CHECK(home.colonies.u8(0, kBuildings + 9) == 1);
    auto unified = one_colony(2, 8, 2);
    unified.players.w8(0, kPicks, 6);
    set_up(unified, true, 2);
    CHECK(buildings(unified) == 0);

    // A big colony with every technology: nine entries of the list count (some replace others or change the planet).
    auto big = one_colony(4, 9, 3);
    learn_everything(big);
    set_up(big, false, 2);
    REQUIRE(big.colonies.u8(0, 0x0A) >= 13);
    CHECK(big.colonies.u8(0, kBuildings + 41) == 1);  // the best station comes first, the smaller ones cannot follow
    CHECK(big.colonies.u8(0, kBuildings + 8) == 0);
    CHECK(big.colonies.u8(0, kBuildings + 40) == 0);
    CHECK(big.colonies.u8(0, kBuildings + 37) == 0);  // the soil building changes the planet instead
    CHECK(big.planets.u8(0, 0x0B) == 4);
    CHECK((big.planets.u8(0, 0x10) & 2) == 2);
    CHECK(buildings(big) == 8);  // nine, one of them in the soil

    // A small colony stops earlier: n buildings need more than n x 3 / 2 pops.
    auto small = one_colony(0, 8, 2);
    learn_everything(small);
    set_up(small, false, 2);
    const int pops = small.colonies.u8(0, 0x0A);
    int most = 0;
    while (most * 3 / 2 < pops && most < 9) {
        ++most;
    }
    CHECK(buildings(small) <= most);
    CHECK(buildings(small) > 0);

    // The no-food trait skips the food buildings, the pollution-proof trait those against pollution.
    auto traits = one_colony(4, 9, 3);
    learn_everything(traits);
    traits.players.w8(0, kPicks + 18, 1);
    traits.players.w8(0, kPicks + 23, 1);
    set_up(traits, false, 2);
    for (const int id : {21, 43, 5, 13, 32}) {
        CHECK(traits.colonies.u8(0, kBuildings + id) == 0);
    }
    CHECK(traits.planets.u8(0, 0x10) == 0);
}

TEST_CASE("advanced start: the first jobs feed the colony and bring industry up to research", "[newgame][sim]") {
    auto s = one_colony(3, 8, 2);
    set_up(s, true, 2);
    sim::set_first_jobs(s, rules().economy, 0);
    CHECK((s.stars.u8(0, 0x35) & 1) == 1);
    const auto job = [&](int k) { return (s.colonies.u32(0, kPopList + 4 * k) >> 7) & 3U; };
    const int pops = s.colonies.u8(0, 0x0A);
    int farmers = 0;
    for (int k = 0; k < pops; ++k) {
        farmers += job(k) == 0U ? 1 : 0;
    }
    CHECK(farmers > 0);
    CHECK(job(pops - 1) == 2U);
    CHECK(s.colonies.i16(0, 0xE7) >= s.colonies.u8(0, 0xEF));   // the colony feeds itself
    CHECK(s.colonies.i16(0, 0xE9) <= s.colonies.i16(0, 0xEB));  // industry just below research
    // A planet without food: nobody farms.
    auto barren = one_colony(3, 2, 0);
    set_up(barren, false, 2);
    sim::set_first_jobs(barren, rules().economy, 0);
    for (int k = 0; k < barren.colonies.u8(0, 0x0A); ++k) {
        CHECK(((barren.colonies.u32(0, kPopList + 4 * k) >> 7) & 3U) != 0U);
    }
}

TEST_CASE("advanced start: exploration marks the supply range and clears free star specials", "[newgame][sim]") {
    sim::MovementState s;
    s.num_players = 1;
    s.num_stars = 6;
    s.num_colonies = 1;
    s.num_ships = 1;
    // star 0 holds the colony; 1: special 2; 2: special 3 with a monster; 3: special 7; 4: special 4; 5: far away
    const std::array<int, 6> specials{0, 2, 3, 7, 4, 2};
    for (int i = 0; i < 6; ++i) {
        s.stars.w16(i, 0x0F, i == 5 ? 3000 : 10 * i);
        s.stars.w8(i, 0x28, specials[static_cast<std::size_t>(i)]);
        s.stars.w8(i, 0x29, 0xFF);
        for (int o = 0; o < 5; ++o) {
            s.stars.w16(i, 0x4A + 2 * o, 0xFFFF);
        }
    }
    s.stars.w16(0, 0x4A, 0);
    s.stars.w8(0, 0x38, 1);
    s.planets.w16(0, 0, 0);
    s.players.w16(0, 0x324, 4);
    s.ships.w8(0, 0x63, 10);
    s.ships.w16(0, 0x65, 2);
    const sim::Movement movement(s, rules().movement, rules().leaders);
    sim::explore_start_range(s, movement, 0);
    const std::array<int, 6> explored{1, 1, 1, 0, 1, 0};
    const std::array<int, 6> left{0, 0, 3, 7, 4, 2};
    for (int i = 0; i < 6; ++i) {
        INFO("star " << i);
        CHECK(s.stars.u8(i, 0x33) == explored[static_cast<std::size_t>(i)]);
        CHECK(s.stars.u8(i, 0x28) == left[static_cast<std::size_t>(i)]);
    }
}

TEST_CASE("advanced start: freighters cover the missing capacity and food in whole steps", "[newgame][sim]") {
    sim::RecordTable players{sim::kPlayerRecord, sim::kPlayerSlotCount};
    const auto capacity = [&](int free, int food) {
        players.w16(0, 0x38, free);
        players.w16(0, 0xB0, food);
        sim::set_start_freighters(players, rules().new_game, 0);
        return players.i16(0, 0x36);
    };
    CHECK(capacity(3, 7) == 10);
    CHECK(capacity(-1, 0) == 15);
    CHECK(capacity(0, -5) == 15);
    CHECK(capacity(-4, -8) == 25);
}

TEST_CASE("advanced start: a mod's many offers fill the places of each kind (#2117)", "[newgame][sim]") {
    sim::LeaderRules leaders = rules().leaders;
    leaders.offers_per_empire = 8;
    const std::vector<sim::PlayerSetup> players(2);
    std::vector<std::uint8_t> kinds(67);
    for (std::size_t i = 0; i < kinds.size(); ++i) {
        kinds[i] = static_cast<std::uint8_t>(i % 2);
    }
    sim::Rng rng(0x24681357);
    std::array<std::array<int, 2>, 2> count{};
    for (const auto& [leader, empire] : sim::start_leader_offers(leaders, players, kinds)(rng)) {
        ++count.at(static_cast<std::size_t>(empire)).at(kinds.at(static_cast<std::size_t>(leader)));
    }
    CHECK(count == std::array<std::array<int, 2>, 2>{{{4, 4}, {4, 4}}});
}

TEST_CASE("advanced start: leader offers take 70 draws, one or two leaders per empire", "[newgame][sim]") {
    std::vector<sim::PlayerSetup> players(3);
    players[1].picks[19] = 1;
    sim::Rng rng(0x24681357);
    const auto offers = sim::start_leader_offers(rules().leaders, players)(rng);
    CHECK(rng.calls() == 70U);
    std::array<int, 3> count{};
    std::set<int> leaders;
    for (const auto& [leader, empire] : offers) {
        ++count.at(static_cast<std::size_t>(empire));
        leaders.insert(leader);
    }
    CHECK(count == std::array<int, 3>{2, 1, 2});
    CHECK(leaders.size() == 5);

    sim::NewGameSettings settings;
    sim::NewGameStart start;
    start.players = players;
    start.traits.resize(3);
    settings.players = 3;
    settings.tech_level = 1;
    CHECK_FALSE(static_cast<bool>(sim::new_game_galaxy_settings(settings, start, rules().leaders, 1).leader_offers));
    settings.tech_level = 2;
    CHECK(static_cast<bool>(sim::new_game_galaxy_settings(settings, start, rules().leaders, 1).leader_offers));
}
