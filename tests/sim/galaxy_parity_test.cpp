// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test: the C++ galaxy generator against the model original/tools/galaxygen.py (which equals the
// original for 12 recorded new games, docs/re/galaxy-generator.md). Runs only when OPENMOO2_GALAXY_CASES names a case
// file written by original/tools/galaxygen_cases.py and MOO2_LBX_DIR the player's data folder. Neither is in the repo.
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

using namespace openmoo2;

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

// Nine bytes as hex, as the case file writes them.
std::string hex9(const std::array<std::uint8_t, 9>& b) {
    static const char* digits = "0123456789abcdef";
    std::string s;
    for (const auto v : b) {
        s += digits[v >> 4];
        s += digits[v & 15];
    }
    return s;
}

// One case: settings and the model's result.
struct Case {
    std::string tag;
    sim::GalaxySettings settings;
    std::uint64_t draws = 0;
    std::vector<std::string> lines;  // expected nebula/star/planet/homes lines, as the exporter wrote them
};

// Parses the case file.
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
            int size = 0;
            int age = 0;
            int players = 0;
            int difficulty = 0;
            int tech = 1;
            std::string seed;
            ls >> c.tag >> w >> seed >> w >> size >> w >> age >> w >> players >> w >> difficulty;
            if (ls >> w >> tech) {  // "tech N" (case files of the model before the advanced start have none)
                c.settings.tech = static_cast<std::uint8_t>(tech);
            }
            c.settings.seed = static_cast<std::uint32_t>(std::stoull(seed, nullptr, 0));
            c.settings.size = static_cast<std::uint8_t>(size);
            c.settings.age = static_cast<std::uint8_t>(age);
            c.settings.players = static_cast<std::uint8_t>(players);
            c.settings.difficulty = static_cast<std::uint8_t>(difficulty);
            out.push_back(c);
        } else if (out.empty()) {
            continue;
        } else if (key == "race") {
            sim::RaceTraits r;
            int low = 0;
            int high = 0;
            int aq = 0;
            int large = 0;
            int min = 0;
            int art = 0;
            int nofood = 0;
            int growth = 0;
            int sub = 0;
            int poor = 0;
            int tol = 0;
            int t5 = 0;
            int tf = 0;
            int tg = 0;
            ls >> low >> high >> aq >> large >> min >> art >> nofood >> growth >> sub >> poor >> tol >> t5 >> tf >> tg;
            r.growth = static_cast<std::uint8_t>(growth);
            r.underground = sub != 0;
            r.poor_food = poor != 0;
            r.pollution_proof = tol != 0;
            r.tech_pop5 = t5 != 0;
            r.tech_food = tf != 0;
            r.tech_grav = tg != 0;
            r.light_gravity = low != 0;
            r.heavy_gravity = high != 0;
            r.water_dweller = aq != 0;
            r.large_home = large != 0;
            r.minerals = static_cast<std::int8_t>(min);
            r.artifacts = art != 0;
            r.no_food = nofood != 0;
            out.back().settings.races.push_back(r);
        } else if (key == "leaders") {
            int v = 0;
            while (ls >> v) {
                out.back().settings.leaders.push_back(static_cast<std::int8_t>(v));
            }
        } else if (key == "draws") {
            ls >> out.back().draws;
        } else if (key != "end") {
            out.back().lines.push_back(line);
        }
    }
    return out;
}

// The generator result in the exporter's line format.
std::vector<std::string> render(const sim::GeneratedGalaxy& g) {
    std::vector<std::string> out;
    for (const auto& n : g.nebulae) {
        out.push_back("nebula " + std::to_string(n.x) + " " + std::to_string(n.y) + " " + std::to_string(n.kind));
    }
    for (std::size_t i = 0; i < g.stars.size(); ++i) {
        const auto& s = g.stars[i];
        std::string l = "star " + std::to_string(i) + " " + std::to_string(s.name_index) + " " + std::to_string(s.x) +
                        " " + std::to_string(s.y) + " " + std::to_string(s.size) + " " + std::to_string(s.owner) + " " +
                        std::to_string(s.picture) + " " + std::to_string(static_cast<int>(s.spectral)) + " " +
                        std::to_string(s.special) + " " + std::to_string(s.wormhole);
        for (const auto o : s.orbits) {
            l += " " + std::to_string(o);
        }
        l += " " + hex9(s.blocked_lanes) + " " + std::to_string(s.visited) + " " + std::to_string(s.in_nebula);
        out.push_back(l);
    }
    for (std::size_t p = 0; p < g.planets.size(); ++p) {
        const auto& b = g.planets[p];
        out.push_back("planet " + std::to_string(p) + " " + std::to_string(b.colony) + " " + std::to_string(b.star) +
                      " " + std::to_string(b.orbit) + " " + std::to_string(b.kind) + " " + std::to_string(b.size) +
                      " " + std::to_string(b.gravity) + " " + std::to_string(b.zone) + " " + std::to_string(b.climate) +
                      " " + std::to_string(b.picture) + " " + std::to_string(b.minerals) + " " +
                      std::to_string(b.food) + " " + std::to_string(b.farms) + " " + std::to_string(b.special));
    }
    std::string homes = "homes";
    for (const auto h : g.home_planets) {
        homes += " " + std::to_string(h);
    }
    out.push_back(homes);
    std::string cols = "colonies";
    for (const auto& [owner, planet] : g.colonies) {
        cols += " " + std::to_string(owner) + ":" + std::to_string(planet);
    }
    out.push_back(cols);
    return out;
}

}  // namespace

TEST_CASE("galaxy generator: parity with the recorded model results (needs OPENMOO2_GALAXY_CASES, MOO2_LBX_DIR)",
          "[galaxy][data]") {
    const std::string cases_path = env_value("OPENMOO2_GALAXY_CASES");
    const std::string dir = env_value("MOO2_LBX_DIR");
    if (cases_path.empty() || dir.empty()) {
        SKIP("OPENMOO2_GALAXY_CASES / MOO2_LBX_DIR not set");
    }
    const auto rules = content::load_galaxy_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    content::DataFiles data{std::filesystem::path(dir)};
    const auto inputs = content::load_galaxy_inputs(data);
    if (!inputs) {
        std::cerr << inputs.error() << "\n";
    }
    REQUIRE(inputs.has_value());
    const auto cases = read_cases(cases_path);
    REQUIRE_FALSE(cases.empty());
    for (const auto& c : cases) {
        INFO("case " << c.tag);
        const auto g = sim::generate_galaxy(*rules, *inputs, c.settings);
        if (!g) {
            std::cerr << g.error() << "\n";
        }
        REQUIRE(g.has_value());
        CHECK(g->draws == c.draws);
        const auto got = render(*g);
        REQUIRE(got.size() == c.lines.size());
        std::size_t bad = 0;
        for (std::size_t i = 0; i < got.size(); ++i) {
            if (got[i] != c.lines[i] && bad++ < 5) {
                FAIL_CHECK("expected: " << c.lines[i] << "\n     got: " << got[i]);
            }
        }
        CHECK(bad == 0);
    }
}
