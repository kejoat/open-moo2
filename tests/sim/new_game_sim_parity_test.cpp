// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test of the new-game set-up against recorded new games of the original (issue #145): the whole
// chain from the seed (leader draws, the computer players' races, banners, ruler names and pick blocks, customised
// races -> home world traits -> galaxy -> home stars and monsters -> start ships) against the tables of the running
// original. Runs only when OPENMOO2_NEWGAME_SIM_CASES names a case file written by original/tools/newgame_cases.py and
// MOO2_LBX_DIR the player's data folder. Neither is in the repo.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/new_game.hpp"

using namespace openmoo2;

namespace {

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

std::vector<std::uint8_t> unhex(const std::string& s) {
    std::vector<std::uint8_t> out;
    for (std::size_t i = 0; i + 1 < s.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>(std::stoul(s.substr(i, 2), nullptr, 16)));
    }
    return out;
}

struct ExpectedPlayer {
    int race = 0;
    int banner = 0;
    int name = 0;
    std::vector<std::uint8_t> picks;
    std::vector<std::uint8_t> copy;
    int points = 0;
    bool cap_tech = false;
    std::array<std::vector<std::uint8_t>, 6> design;
};

struct Case {
    std::string tag;
    std::uint32_t seed = 0;
    int difficulty = 0;
    int players = 0;
    int size = 0;
    int age = 0;
    int tech = 0;
    int human_race = 0;
    int human_banner = 0;
    std::vector<sim::PickBlock> picks;
    std::array<std::uint32_t, 6> leaders{};
    std::vector<ExpectedPlayer> player;
    std::vector<std::pair<int, std::vector<std::uint8_t>>> ships;
};

std::vector<Case> read_cases(const std::string& path) {
    std::ifstream in(path);
    std::vector<Case> out;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "case") {
            Case c;
            std::string w;
            std::string seed;
            ls >> c.tag >> w >> seed >> w >> c.difficulty >> w >> c.players >> w >> c.size >> w >> c.age >> w >>
                c.tech >> w >> c.human_race >> w >> c.human_banner;
            c.seed = static_cast<std::uint32_t>(std::stoull(seed, nullptr, 0));
            c.player.resize(static_cast<std::size_t>(c.players));
            out.push_back(c);
        } else if (out.empty()) {
            continue;
        } else if (key == "picks") {
            int r = 0;
            std::string hex;
            ls >> r >> hex;
            const auto b = unhex(hex);
            sim::PickBlock p{};
            for (std::size_t i = 0; i < p.size(); ++i) {
                p[i] = static_cast<std::int8_t>(b[i]);
            }
            out.back().picks.push_back(p);
        } else if (key == "leaders") {
            for (auto& v : out.back().leaders) {
                ls >> v;
            }
        } else if (key == "player") {
            int p = 0;
            std::string a;
            std::string b;
            ls >> p;
            auto& e = out.back().player.at(static_cast<std::size_t>(p));
            ls >> e.race >> e.banner >> e.name >> a >> b;
            e.picks = unhex(a);
            e.copy = unhex(b);
        } else if (key == "points") {
            int p = 0;
            int t = 0;
            auto& cc = out.back();
            ls >> p;
            auto& e = cc.player.at(static_cast<std::size_t>(p));
            ls >> e.points >> t;
            e.cap_tech = t != 0;
        } else if (key == "design") {
            int p = 0;
            int s = 0;
            std::string hex;
            ls >> p >> s >> hex;
            out.back().player.at(static_cast<std::size_t>(p)).design.at(static_cast<std::size_t>(s)) = unhex(hex);
        } else if (key == "ship") {
            int slot = 0;
            int owner = 0;
            std::string hex;
            ls >> slot >> owner >> hex;
            out.back().ships.emplace_back(slot, unhex(hex));
        }
    }
    return out;
}

}  // namespace

TEST_CASE(
    "new game set-up: parity with recorded new games of the original (needs OPENMOO2_NEWGAME_SIM_CASES, MOO2_LBX_DIR)",
    "[newgame][data]") {
    const std::string cases_path = env_value("OPENMOO2_NEWGAME_SIM_CASES");
    const std::string dir = env_value("MOO2_LBX_DIR");
    if (cases_path.empty() || dir.empty()) {
        SKIP("OPENMOO2_NEWGAME_SIM_CASES / MOO2_LBX_DIR not set");
    }
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    content::DataFiles data{std::filesystem::path(dir)};
    const auto inputs = content::load_galaxy_inputs(data);
    REQUIRE(inputs.has_value());
    const auto cases = read_cases(cases_path);
    REQUIRE_FALSE(cases.empty());
    for (const auto& c : cases) {
        INFO("case " << c.tag);
        sim::NewGameSettings s;
        s.difficulty = static_cast<std::uint8_t>(c.difficulty);
        s.players = static_cast<std::uint8_t>(c.players);
        s.galaxy_size = static_cast<std::uint8_t>(c.size);
        s.galaxy_age = static_cast<std::uint8_t>(c.age);
        s.tech_level = static_cast<std::uint8_t>(c.tech);
        const sim::NewGameStart start = sim::new_game_start(rules->new_game, s, static_cast<std::uint8_t>(c.human_race),
                                                            static_cast<std::uint8_t>(c.human_banner), c.seed, c.picks);
        CHECK(start.leaders.colony_special[0] == c.leaders[0]);
        CHECK(start.leaders.colony_special[1] == c.leaders[1]);
        CHECK(start.leaders.officer_special[0] == c.leaders[2]);
        CHECK(start.leaders.officer_special[1] == c.leaders[3]);
        CHECK(start.leaders.tech_a == c.leaders[4]);
        CHECK(start.leaders.tech_b == c.leaders[5]);
        REQUIRE(start.players.size() == c.player.size());
        for (std::size_t p = 0; p < c.player.size(); ++p) {
            const auto& e = c.player[p];
            const auto& g = start.players[p];
            CHECK(g.race == e.race);
            CHECK(g.banner == e.banner);
            if (p > 0) {
                CHECK(g.name_index == e.name);
            }
            const std::vector<std::uint8_t> a(g.picks.begin(), g.picks.end());
            const std::vector<std::uint8_t> b(g.picks_copy.begin(), g.picks_copy.end());
            CHECK(a == e.picks);
            CHECK(b == e.copy);
        }
        // The galaxy with the computer players' (customised) traits, then the start fleets.
        const sim::GalaxySettings gs = sim::make_galaxy_settings(s, start.traits, c.seed);
        const auto galaxy = sim::generate_galaxy(rules->galaxy, *inputs, gs);
        REQUIRE(galaxy.has_value());
        sim::FleetInputs in;
        in.tech_level = s.tech_level;
        in.homes = sim::home_stars(*galaxy);
        in.monsters = galaxy->monster_ships;
        if (c.tech == 2) {
            // The advanced start also makes extra colonies before the monsters are placed (not modelled in the
            // generator yet), so the monster count of the generated galaxy may differ: take the original's (first
            // player ship slot).
            std::size_t first = 500;
            for (const auto& [slot, rec] : c.ships) {
                if (rec[0x63] < c.players) {
                    first = std::min<std::size_t>(first, static_cast<std::size_t>(slot));
                }
            }
            in.monsters = static_cast<std::uint8_t>(first);
        }
        for (const auto& e : c.player) {
            std::array<std::uint8_t, 6> hulls{};
            for (std::size_t d = 0; d < 6; ++d) {
                hulls[d] = e.design[d].size() > 0x10 ? e.design[d][0x10] : static_cast<std::uint8_t>(0);
            }
            in.design_hulls.push_back(hulls);
            in.command_points.push_back(e.points);
            in.cap_tech_known.push_back(e.cap_tech);
        }
        const auto ships = sim::start_ships(rules->new_game, in);
        std::size_t player_ships = 0;
        for (const auto& [slot, rec] : c.ships) {
            if (rec[0x63] < c.players) {
                ++player_ships;
            }
        }
        INFO("monster ships " << static_cast<int>(galaxy->monster_ships));
        REQUIRE(ships.size() == player_ships);
        std::size_t k = 0;
        for (const auto& [slot, rec] : c.ships) {
            if (rec[0x63] >= c.players) {
                continue;  // monsters
            }
            const sim::StartShip& got = ships[k++];
            CHECK(got.slot == slot);
            CHECK(got.star == (rec[0x65] | (rec[0x66] << 8)));
            CHECK(got.x == (rec[0x67] | (rec[0x68] << 8)));
            CHECK(got.y == (rec[0x69] | (rec[0x6A] << 8)));
            std::array<std::uint8_t, sim::kDesignBytes> design{};
            const auto& src = c.player[got.owner].design[got.design_slot];
            std::copy(src.begin(), src.end(), design.begin());
            const auto made = sim::ship_record(design, got);
            std::size_t differ = 0;
            for (std::size_t i = 16; i < made.size(); ++i) {
                if (i != 0x5C && made[i] != rec[i]) {  // the name, and the picture the design changes later
                    ++differ;
                }
            }
            CHECK(differ == 0);
        }
    }
}
