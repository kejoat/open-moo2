// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleet planner's misc part (docs/re/ai-fleet-planner.md sections 6 and 7): unit cases with invented states, and a
// data-gated parity test against the model original/tools/ai_fleet_misc.py (which equals the original in the routine
// oracle): OPENMOO2_AI_FLEET_MISC_CASES names a case file written by original/tools/ai_fleet_misc_cases.py from the
// player's saves (never in the repository).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "economy_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/diplomacy_rules.hpp"
#include "openmoo2/sim/research_rules.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
namespace fs = std::filesystem;

namespace {

// The value of an environment variable, empty when it is not set.
std::string env_value(const char* name) {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, name) == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

// The rule groups the misc part reads.
struct Rules {
    EconomyRules economy;
    AiRules ai;
    MovementRules movement;
    LeaderRules leaders;
    DesignRules design;
    CombatRules combat;
    DiplomacyRules diplomacy;
    ResearchRules research;
};

// The classic rules from data/rules.
Rules classic_rules() {
    auto file = content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto economy = EconomyRules::from_rule_file(*file);
    auto ai = AiRules::from_rule_file(*file);
    auto movement = MovementRules::from_rule_file(*file);
    auto leaders = LeaderRules::from_rule_file(*file);
    auto design = DesignRules::from_rule_file(*file);
    auto combat = CombatRules::from_rule_file(*file);
    auto diplomacy = DiplomacyRules::from_rule_file(*file);
    auto research = ResearchRules::from_rule_file(*file);
    REQUIRE((economy && ai && movement && leaders && design && combat && diplomacy && research));
    return {*economy, *ai, *movement, *leaders, *design, *combat, *diplomacy, *research};
}

// A small world: empire 0 (AI) and 1, `stars` stars on a line 60 units apart (2 parsecs), all in both ranges.
struct World {
    Rules r = classic_rules();
    EconomyState s;
    AiDesignEnv design_env;
    MovementState ms;
    AiFleetData fd;
    AiFleetEnv env;
    explicit World(int stars) {
        test::init_base(s);
        s.num_players = 2;
        s.players.w8(0, 0x28, 3);
        s.players.w8(1, 0x28, 3);
        s.players.w8(0, 0x5A0, 3);  // speed
        s.players.w8(1, 0x5A0, 3);
        s.players.w16(0, 0x324, 20);  // supply range
        s.players.w16(1, 0x324, 20);
        for (int k = 0; k < stars; ++k) {
            s.stars.w16(k, 0xF, 100 + 60 * k);
            s.stars.w16(k, 0x11, 100);
            s.stars.w8(k, 0x29, 0xFF);  // no wormhole
        }
        for (int k = 0; k < kShipSlotCount; ++k) {
            s.ships.w8(k, 0x64, 5);
        }
        env.num_stars = stars;
        design_env.design = &r.design;
        design_env.crew = &r.combat.crew;
        env.design = &r.design;
    }
    void add_ship(int owner, int star, int task) {
        const int i = s.num_ships++;
        s.ships.w8(i, 0x63, owner);
        s.ships.w8(i, 0x64, 0);
        s.ships.w16(i, 0x65, star);
        s.ships.w16(i, 0x67, s.stars.u16(star, 0xF));
        s.ships.w16(i, 0x69, s.stars.u16(star, 0x11));
        s.ships.w8(i, 0x7F, task);
        s.ships.w16(i, 0x74, 0xFFFF);
    }
};

}  // namespace

TEST_CASE("fleet planner: enemy stars get all ten turn marks", "[ai][fleets]") {
    World w(4);
    w.s.players.w8(0, 0x80E + 1, 1);  // empire 0 treats empire 1 as an enemy
    w.s.stars.w8(2, 0x38, 0x02);      // star 2 colonised by empire 1
    w.s.stars.w8(3, 0x38, 0x01);      // star 3 only by empire 0
    Ai ai(w.s, w.r.economy, w.r.ai);
    AiFleets f(ai, w.ms, w.r.movement, w.r.leaders, w.fd, w.env);
    std::array<std::uint8_t, 720> marks{};
    marks[3 * 10] = 1;  // a first mark already set: that star is left alone
    w.s.stars.w8(3, 0x38, 0x03);
    f.set_planner_state(0, marks, {});
    f.mark_enemy_stars();
    for (int t = 0; t < 10; ++t) {
        CHECK(f.star_marks()[static_cast<std::size_t>(20 + t)] == 1);
        CHECK(f.star_marks()[static_cast<std::size_t>(10 + t)] == 0);
    }
    CHECK(f.star_marks()[31] == 0);
}

TEST_CASE("fleet planner: a free warship gathers at the nearest unvisited star", "[ai][fleets]") {
    World w(3);
    w.add_ship(0, 0, 0);
    for (int k = 0; k < 3; ++k) {
        w.fd.turns[static_cast<std::size_t>(0 * 0x240 + k * 8 + 0)] = static_cast<std::uint8_t>(k);
    }
    w.s.stars.w8(0, 0x33, 0x01);  // star 0 visited
    Ai ai(w.s, w.r.economy, w.r.ai);
    std::ranges::fill(ai.data().range_ext, std::uint16_t{0x03});
    std::ranges::fill(ai.data().range, std::uint16_t{0x03});
    w.env.difficulty = 1;
    AiFleets f(ai, w.ms, w.r.movement, w.r.leaders, w.fd, w.env);
    f.set_planner_state(0, {}, {});
    f.gather_fleets();
    // stars are visited last first: star 2 takes the ship (2 turns), nothing is left for star 1
    CHECK(w.s.ships.u8(0, 0x7F) == 7);
    CHECK(w.s.ships.u8(0, 0x64) == 2);
    CHECK(w.s.ships.u16(0, 0x65) == 1002);
}

TEST_CASE("fleet planner: the invasion target is dropped at war and war is declared on strength there",
          "[ai][fleets]") {
    World w(3);
    w.s.num_colonies = 1;
    w.s.colonies.w8(0, 0, 1);
    w.s.colonies.w16(0, 2, 5);
    w.s.planets.w16(5, 0, 0);
    w.s.planets.w8(5, 2, 2);
    w.s.players.w16(0, 0x7C7, 5);
    w.s.players.w8(0, 0x7CA, 1);
    w.s.players.w8(0, 0x59E, 0);
    w.s.players.w8(0, 0x584 + 1, 1);  // contact, peace
    Ai ai(w.s, w.r.economy, w.r.ai);
    std::vector<std::pair<int, int>> wars;
    w.env.declare_war = [&wars](int a, int b) { wars.emplace_back(a, b); };
    w.fd.fleet[0] = 0xFF;  // no fleet at the staging star
    w.fd.fleet[1] = 0xFF;
    const std::size_t off = 2 * 0xA00 + 0 * 0x140 + 1 * 0x28 + 4;
    w.fd.at_star[off] = 7;
    AiFleets f(ai, w.ms, w.r.movement, w.r.leaders, w.fd, w.env);
    f.set_planner_state(0, {}, {});
    f.invasion_plan();
    CHECK(w.s.players.i16(0, 0x7C7) == 5);
    REQUIRE(wars.size() == 1);
    CHECK(wars[0] == std::pair<int, int>{0, 1});
    w.s.players.w8(0, 0x627 + 1, 5);  // war: the target is dropped, nothing else happens
    f.invasion_plan();
    CHECK(w.s.players.i16(0, 0x7C7) == -1);
    CHECK(wars.size() == 1);
}

TEST_CASE("fleet planner: losing the target colony cancels a secret plan only with the repair", "[ai][fleets]") {
    for (const bool fix : {false, true}) {
        for (const bool arrives : {false, true}) {
            for (const int holder : {2, -1}) {  // another empire, or no colony left
                CAPTURE(fix, arrives, holder);
                World w(3);
                w.r.ai.fix_plan_owner = fix;
                w.s.num_players = 3;
                w.s.players.w16(0, 0x7C7, 5);
                w.s.players.w8(0, 0x7CA, 1);
                w.s.players.w8(0, 0x816, 9);  // the wait may also be for a demand
                w.s.players.w8(0, 0x584 + 1, 1);
                w.s.planets.w8(5, 2, 2);
                w.s.planets.w16(5, 0, holder == -1 ? 0xFFFF : 0);
                if (holder != -1) {
                    w.s.num_colonies = 1;
                    w.s.colonies.w8(0, 0, holder);
                    w.s.colonies.w16(0, 2, 5);
                }
                std::ranges::fill(w.fd.fleet, std::uint8_t{0xFF});
                if (arrives) {
                    w.fd.at_star[4 * w.fd.rows.foe_turn(2, 0, 1, 1)] = 7;
                }
                std::vector<std::pair<int, int>> wars;
                w.env.declare_war = [&wars](int a, int b) { wars.emplace_back(a, b); };
                Ai ai(w.s, w.r.economy, w.r.ai);
                AiFleets f(ai, w.ms, w.r.movement, w.r.leaders, w.fd, w.env);
                f.set_planner_state(0, {}, {});
                f.invasion_plan();
                CHECK(w.s.players.i16(0, 0x7C7) == (fix ? -1 : 5));
                CHECK(w.s.players.u8(0, 0x816) == 9);
                const bool war = arrives && !fix;
                CHECK(f.effects.size() == (war ? 1U : 0U));
                REQUIRE(wars.size() == (war ? 1U : 0U));
                if (war) {
                    CHECK(wars[0] == std::pair<int, int>{0, 1});
                }
            }
        }
    }
}

TEST_CASE("fleet planner: a ship under way to a star with a monster counts with its strength against it (#741)",
          "[ai][fleets]") {
    World w(3);
    w.add_ship(0, 2, 0);  // free, at the staging star 2
    w.add_ship(0, 2, 0);  // under way to star 0, takes no new order
    w.s.ships.w8(1, 0x64, 1);
    w.s.ships.w16(1, 0x65, 500);
    w.s.ships.w16(1, 0x1C, 3);  // ten beam weapons
    w.s.ships.w8(1, 0x1C + 3, 10);
    w.s.players.w8(0, 0x59E, 2);
    for (int star = 0; star < 2; ++star) {  // stars 0 and 1 want guards and are threatened alike
        w.s.stars.w8(star, 0x41, 1);
        w.fd.star_threat[4 * w.fd.rows.at(star, 0)] = 100;
        const std::size_t c = w.fd.stop_at(2, star, 0);
        for (std::size_t k = 0; k < 4; ++k) {
            w.fd.stop_cache[c + k] = static_cast<std::uint8_t>(k % 2 == 0 ? 1 : star);
        }
    }
    w.design_env.tactical_off = 0;
    Ai ai(w.s, w.r.economy, w.r.ai);
    ai.set_design_env(&w.design_env);
    AiFleets f(ai, w.ms, w.r.movement, w.r.leaders, w.fd, w.env);
    std::array<std::uint8_t, 72> monsters{};
    monsters[0] = 10;
    f.set_planner_state(0, {}, monsters);
    f.idle_fleets();
    CHECK(w.s.ships.i16(0, 0x65) == 1001);  // star 0 has a guard on the way, star 1 none
}

TEST_CASE("fleet planner: the staging star in the greatest danger stays the first to be guarded (#1735)",
          "[ai][fleets][fixes]") {
    constexpr std::uint32_t kThreat = 1'200'000'000;  // three of them and one more pass 32 bits
    for (const bool fix : {false, true}) {
        INFO("repaired " << fix);
        World w(4);
        w.r.ai.fix_strong_ships = fix;
        w.add_ship(0, 3, 0);  // free, at a star that wants no guard
        w.s.players.w8(0, 0x59E, 2);
        const auto threat_byte = [&w](int star, int k) -> std::uint8_t& {
            return w.fd.star_threat[4 * w.fd.rows.at(star, 0) + static_cast<std::size_t>(k)];
        };
        for (int star = 0; star < 3; ++star) {
            w.s.stars.w8(star, 0x41, 1);
            for (int k = 0; k < 4; ++k) {
                threat_byte(star, k) = static_cast<std::uint8_t>(kThreat >> (8 * k));
            }
            const std::size_t c = w.fd.stop_at(3, star, 0);
            for (std::size_t k = 0; k < 4; ++k) {
                w.fd.stop_cache[c + k] = static_cast<std::uint8_t>(k % 2 == 0 ? 1 : star);
            }
        }
        w.design_env.tactical_off = 0;
        Ai ai(w.s, w.r.economy, w.r.ai);
        ai.set_design_env(&w.design_env);
        AiFleetEnv around;
        around.num_stars = 4;
        around.design = &w.r.design;
        AiFleets f(ai, w.ms, w.r.movement, w.r.leaders, w.fd, around);
        f.set_planner_state(0, {}, {});
        f.idle_fleets();
        std::uint32_t kept = 0;
        for (int k = 0; k < 4; ++k) {
            kept |= static_cast<std::uint32_t>(threat_byte(2, k)) << (8 * k);
        }
        CHECK(kept == (fix ? 0xFFFFFFFFU : static_cast<std::uint32_t>(4ULL * kThreat & 0xFFFFFFFFULL)));
        CHECK((w.s.ships.i16(0, 0x65) == 1002) == fix);
    }
}

TEST_CASE("fleet planner: with 254 stars no way stays no way, as with fewer stars (#1430)", "[ai][fleets][large]") {
    for (const int stars : {72, 252, 253, 254}) {
        INFO(stars << " stars");
        World w(3);
        w.s.stars = RecordTable(kStarRecord, stars + 1);  // with the free map point
        w.s.planets = RecordTable(kPlanetRecord, 5 * (stars + 1));
        for (int k = 0; k < stars; ++k) {
            w.s.stars.w16(k, 0xF, 100 + 15 * k);
            w.s.stars.w16(k, 0x11, 100);
            w.s.stars.w8(k, 0x29, 0xFF);  // no wormhole
        }
        w.env.num_stars = stars;
        const int from = stars - 1, to = stars - 2;
        w.add_ship(0, from, 0);
        w.s.players.w8(0, 0x59E, to);  // the staging star, the only one that wants guards
        w.s.stars.w8(to, 0x41, 1);
        w.fd.size_for(stars + 1, 5 * (stars + 1), 8, w.s.ships.count());
        std::ranges::fill(w.fd.turns, std::uint8_t{0xFF});
        std::ranges::fill(w.fd.stop_cache, std::uint8_t{0xFF});
        w.fd.turns[w.fd.turns_at(from, from, 0)] = 0;
        w.fd.turns[w.fd.turns_at(from, to, 0)] = 1;
        Ai ai(w.s, w.r.economy, w.r.ai);
        ai.set_design_env(&w.design_env);
        AiFleets f(ai, w.ms, w.r.movement, w.r.leaders, w.fd, w.env);
        // The ship's own star lies in the supply range, the goal only in the extended one.
        std::ranges::fill(ai.data().range, std::uint16_t{0});
        std::ranges::fill(ai.data().range_ext, std::uint16_t{0});
        ai.data().range[static_cast<std::size_t>(from)] = 1;
        ai.data().range_ext[static_cast<std::size_t>(from)] = 1;
        ai.data().range_ext[static_cast<std::size_t>(to)] = 1;
        f.set_planner_state(0, {}, {});
        f.idle_fleets();
        CHECK(w.s.ships.i16(0, 0x65) == from);  // no order: inside the supply range there is no way
        CHECK(w.s.ships.u8(0, 0x64) == 0);
        const std::size_t c = w.fd.stop_at(from, to, 0);
        CHECK(w.fd.stop_cache[c + 1] != 0xFF);   // worked out
        CHECK(w.fd.stop_cache[c + 1] >= stars);  // and no star
        CHECK(w.fd.stop_cache[c + 3] == to);     // what a ship that needs no supply would do
        CHECK(f.misc_faults() == 0);
    }
}

namespace {

// The named byte blocks of one case.
struct Blocks {
    std::map<std::string, std::vector<std::uint8_t>> b;
    [[nodiscard]] const std::vector<std::uint8_t>& at(const std::string& k) const {
        const auto it = b.find(k);
        REQUIRE(it != b.end());
        return it->second;
    }
};

// 32-bit little-endian value number `i`.
std::uint32_t le32(const std::vector<std::uint8_t>& v, std::size_t i) {
    return static_cast<std::uint32_t>(v[i * 4]) | static_cast<std::uint32_t>(v[i * 4 + 1]) << 8 |
           static_cast<std::uint32_t>(v[i * 4 + 2]) << 16 | static_cast<std::uint32_t>(v[i * 4 + 3]) << 24;
}

// Parses the case file.
std::vector<Blocks> read_cases(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::vector<Blocks> out;
    for (;;) {
        std::array<char, 16> name{};
        std::array<char, 4> raw{};
        if (!in.read(name.data(), 16) || !in.read(raw.data(), 4)) {
            break;
        }
        std::array<std::uint8_t, 4> len{};
        for (std::size_t k = 0; k < 4; ++k) {
            len[k] = static_cast<std::uint8_t>(raw[k]);
        }
        std::string key(name.data(), 16);
        key.erase(key.find_last_not_of(' ') + 1);
        const std::size_t n = static_cast<std::size_t>(len[0]) | static_cast<std::size_t>(len[1]) << 8 |
                              static_cast<std::size_t>(len[2]) << 16 | static_cast<std::size_t>(len[3]) << 24;
        std::vector<std::uint8_t> data(n);
        if (n > 0) {
            in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(n));  // NOLINT: byte buffer
        }
        if (key == "stage") {
            out.emplace_back();
        }
        if (!out.empty()) {
            out.back().b[key] = std::move(data);
        }
    }
    return out;
}

// Copies a block into a table or array, as far as both reach.
void fill(RecordTable& t, const std::vector<std::uint8_t>& v) {
    auto& b = t.bytes();
    std::copy_n(v.begin(), std::min(v.size(), b.size()), b.begin());
}

template <typename A>
void fill_arr(A& a, const std::vector<std::uint8_t>& v) {
    std::copy_n(v.begin(), std::min(v.size(), a.size()), a.begin());
}

}  // namespace

TEST_CASE("fleet planner misc part: the C++ port reproduces the model on the player's saves", "[ai][fleets][data]") {
    const std::string path = env_value("OPENMOO2_AI_FLEET_MISC_CASES");
    if (path.empty()) {
        SKIP("OPENMOO2_AI_FLEET_MISC_CASES is not set");
    }
    const Rules r = classic_rules();
    const auto cases = read_cases(path);
    REQUIRE_FALSE(cases.empty());
    int compared = 0;
    for (std::size_t n = 0; n < cases.size(); ++n) {
        const auto& c = cases[n];
        if (c.b.count("after") == 0) {
            continue;  // the model raised there (both sides fail in the original)
        }
        const auto& stage_raw = c.at("stage");
        const std::string stage(stage_raw.begin(), stage_raw.end());
        const auto& sc = c.at("scalars");
        const int p = static_cast<int>(le32(sc, 0));
        EconomyState s;
        fill(s.colonies, c.at("t.colony"));
        fill(s.planets, c.at("t.planet"));
        fill(s.stars, c.at("t.star"));
        fill(s.leaders, c.at("t.leader"));
        fill(s.players, c.at("t.player"));
        fill(s.events, c.at("t.event"));
        fill(s.ships, c.at("t.ship"));
        s.num_players = static_cast<int>(le32(sc, 1));
        s.num_ships = static_cast<int>(le32(sc, 2));
        s.num_colonies = static_cast<int>(le32(sc, 3));
        s.difficulty = static_cast<int>(le32(sc, 5));
        s.rng.set_seed(le32(sc, 8));
        Ai ai(s, r.economy, r.ai);
        AiDesignEnv de;
        de.design = &r.design;
        de.crew = &r.combat.crew;
        de.tactical_off = static_cast<int>(le32(sc, 6));
        ai.set_design_env(&de);
        auto& d = ai.data();
        fill_arr(d.colony, c.at("d.colony_info"));
        fill_arr(d.star, c.at("d.star_info"));
        fill_arr(d.empire, c.at("d.info"));
        fill_arr(d.range, c.at("d.range"));
        fill_arr(d.range_ext, c.at("d.range_ext"));
        const auto& str = c.at("d.strength");
        ai.strengths().assign(str.size() / 2, 0);
        for (std::size_t k = 0; k < str.size() / 2; ++k) {
            ai.strengths()[k] = static_cast<std::uint16_t>(str[2 * k] | str[2 * k + 1] << 8);
        }
        AiFleetData fd;
        fd.strength_neb = c.at("d.strength_neb");
        fd.fleet = c.at("d.fleet");
        fd.ship_list = c.at("d.ship_list");
        fd.turns = c.at("d.turns");
        fd.stop_cache = c.at("d.stop_cache");
        fd.at_star = c.at("d.at_star");
        fd.star_threat = c.at("d.star_threat");
        fd.ship_list_count = static_cast<int>(le32(sc, 9));
        AiFleetEnv env;
        env.num_stars = static_cast<int>(le32(sc, 4));
        env.difficulty = static_cast<int>(le32(sc, 5));
        env.stardate = static_cast<int>(le32(sc, 7));
        const auto& nm = c.at("name");
        env.monster_names[3].assign(nm.begin(), nm.end());
        env.design = &r.design;
        DiplomacyState ds;
        env.declare_war = [&](int a, int b) {
            ds.core.players = s.players;
            ds.core.num_players = s.num_players;
            ds.core.options.difficulty = env.difficulty;
            ds.core.rng = s.rng;
            Diplomacy dip(ds, r.diplomacy, r.research);
            dip.declare_war(a, b);
            s.players = ds.core.players;
            s.rng = ds.core.rng;
        };
        MovementState ms;
        AiFleets f(ai, ms, r.movement, r.leaders, fd, env);
        std::array<std::uint8_t, 720> marks{};
        std::array<std::uint8_t, 72> monsters{};
        fill_arr(marks, c.at("marks"));
        fill_arr(monsters, c.at("monsters"));
        f.set_planner_state(p, marks, monsters);
        if (stage == "marks") {
            f.mark_enemy_stars();
        } else if (stage == "invasion") {
            f.invasion_plan();
        } else if (stage == "transports") {
            f.transports();
        } else if (stage == "idle") {
            f.idle_fleets();
        } else if (stage == "gather") {
            f.gather_fleets();
        } else {
            f.monster_moves();
        }
        const std::string tag = "case " + std::to_string(n) + " (" + stage + ")";
        INFO(tag);
        const std::vector<std::tuple<std::string, const RecordTable*>> tabs = {
            {"a.colony", &s.colonies}, {"a.planet", &s.planets}, {"a.star", &s.stars},
            {"a.leader", &s.leaders},  {"a.player", &s.players}, {"a.ship", &s.ships}};
        for (const auto& [key, t] : tabs) {
            const auto& want = c.at(key);
            const auto& got = t->bytes();
            std::size_t first = want.size();
            for (std::size_t k = 0; k < want.size() && k < got.size(); ++k) {
                if (want[k] != got[k]) {
                    first = k;
                    break;
                }
            }
            INFO(key << " first difference at byte " << first);
            CHECK(first == want.size());
        }
        CHECK(fd.fleet == c.at("b.fleet"));
        CHECK(fd.star_threat == c.at("b.star_threat"));
        CHECK(fd.stop_cache == c.at("b.stop_cache"));
        const auto& aft = c.at("after");
        CHECK(s.num_ships == static_cast<int>(le32(aft, 0)));
        CHECK(s.rng.seed() == le32(aft, 1));
        CHECK(std::vector<std::uint8_t>(f.star_marks().begin(), f.star_marks().end()) == c.at("a.marks"));
        std::vector<std::uint8_t> eff;
        for (const auto& e : f.effects) {
            const bool war = e.kind == AiFleetEffectKind::war_declared;
            for (const std::int32_t v : {war ? 1 : 0, war ? e.a : static_cast<int>(e.kind), war ? e.b : e.a}) {
                for (int k = 0; k < 4; ++k) {
                    eff.push_back(static_cast<std::uint8_t>(static_cast<std::uint32_t>(v) >> (8 * k)));
                }
            }
        }
        CHECK(eff == c.at("effects"));
        CHECK(f.misc_faults() == 0);
        ++compared;
    }
    CHECK(compared > 0);
}
