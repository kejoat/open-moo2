// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test: the C++ ship design code on the player's real saves against the model
// (original/tools/ship_design.py and ship_design_ai.py). Runs only when OPENMOO2_DESIGN_CASES names a case file written
// by original/tools/ship_design_save_cases.py and MOO2_SAVE_DIR the folder with the saves. Neither is in the
// repository; the test runs on the owner's PC only.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/sim/ship_design.hpp"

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

// What the model did in one stage on a save.
struct Stage {
    bool present = false;
    bool skip = false;
    std::uint32_t rng = 0;
    std::vector<std::array<std::int64_t, 3>> diffs;  // table, position, value
    std::vector<std::int32_t> list;
};
// One save of the case file with the expected result of each stage.
struct SaveCase {
    std::string name;
    std::map<std::string, Stage> stages;
};

// Parses the case file.
std::vector<SaveCase> read_cases(const std::string& path) {
    std::ifstream in(path);
    std::vector<SaveCase> out;
    std::string line;
    Stage* stage = nullptr;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "save") {
            out.emplace_back();
            ls >> out.back().name;
            stage = nullptr;
        } else if (key == "stage" && !out.empty()) {
            std::string name;
            ls >> name;
            stage = &out.back().stages[name];
            stage->present = true;
        } else if (stage == nullptr) {
            continue;
        } else if (key == "skip") {
            stage->skip = true;
        } else if (key == "rng") {
            ls >> stage->rng;
        } else if (key == "d") {
            std::int64_t t = 0;
            std::int64_t pos = 0;
            std::int64_t value = 0;
            ls >> t >> pos >> value;
            stage->diffs.push_back({t, pos, value});
        } else if (key == "list") {
            std::int32_t x = 0;
            while (ls >> x) {
                stage->list.push_back(x);
            }
        }
    }
    return out;
}

// Made-up hull names, one per hull class.
const std::vector<std::string>& hull_names() {
    static const std::vector<std::string> names{"Qa0", "Qb1", "Qc2", "Qd3", "Qe4", "Qf5"};
    return names;
}

// Unsigned 16-bit little-endian value at an offset.
int u16_at(const std::vector<std::uint8_t>& b, std::size_t o) {
    return static_cast<int>(b[o] | (b[o + 1] << 8));
}

// Compares the tables after a stage with the start tables plus the model's changes.
void expect_stage(const DesignState& start, const DesignState& got, const std::vector<std::int32_t>& list,
                  const Stage& want, const std::string& tag) {
    INFO(tag);
    std::vector<std::vector<std::uint8_t>> bytes{start.players.bytes(), start.ships.bytes()};
    for (const auto& d : want.diffs) {
        bytes[static_cast<std::size_t>(d[0])][static_cast<std::size_t>(d[1])] = static_cast<std::uint8_t>(d[2]);
    }
    CHECK(bytes[0] == got.players.bytes());
    CHECK(bytes[1] == got.ships.bytes());
    CHECK(got.players.faults() == 0);
    CHECK(got.ships.faults() == 0);
    CHECK(got.rng.seed() == want.rng);
    CHECK(list == want.list);
}

}  // namespace

TEST_CASE("ship design: the C++ port reproduces the model on the player's saves", "[ship_design][data]") {
    const std::string cases_path = env_value("OPENMOO2_DESIGN_CASES");
    const std::string save_dir = env_value("MOO2_SAVE_DIR");
    if (cases_path.empty() || save_dir.empty()) {
        SKIP("OPENMOO2_DESIGN_CASES and MOO2_SAVE_DIR are not set");
    }
    const auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const DesignRules& dr = rules->design;
    const auto cases = read_cases(cases_path);
    REQUIRE_FALSE(cases.empty());
    int compared = 0;
    int stages = 0;
    for (const auto& c : cases) {
        const auto saved = save::read_save_file(fs::path(save_dir) / c.name);
        REQUIRE(saved.has_value());
        auto loaded = save::to_economy_state(*saved, c.name);
        REQUIRE(loaded.has_value());
        const sim::EconomyState& eco = *loaded;
        std::ifstream raw_in(fs::path(save_dir) / c.name, std::ios::binary);
        const std::vector<std::uint8_t> raw((std::istreambuf_iterator<char>(raw_in)), std::istreambuf_iterator<char>());
        REQUIRE(raw.size() == 208000);
        DesignState start;
        start.players = eco.players;
        start.ships = eco.ships;
        start.num_ships = u16_at(raw, 0x21F56);
        start.rng = eco.rng;
        const int n_players = eco.num_players;
        const int difficulty = eco.difficulty;
        const auto run = [&](const char* name, auto body) {
            const auto it = c.stages.find(name);
            if (it == c.stages.end() || it->second.skip) {
                return;
            }
            DesignState s = start;
            ShipDesign sd(dr, s);
            std::vector<std::int32_t> list;
            body(s, sd, list);
            CHECK(sd.faults() == 0);
            expect_stage(start, s, list, it->second, c.name + " " + name);
            ++stages;
        };
        run("strategic", [&](DesignState& s, ShipDesign& sd, std::vector<std::int32_t>&) {
            s.tactical_off = 1;
            for (int p = 0; p < n_players; ++p) {
                sd.update_strategic_designs(p, hull_names());
            }
        });
        run("ships", [&](DesignState& s, ShipDesign& sd, std::vector<std::int32_t>&) {
            s.tactical_off = 1;
            for (int i = 0; i < s.num_ships; ++i) {
                sd.update_strategic_ship(i);
            }
        });
        run("refresh", [&](DesignState& s, ShipDesign& sd, std::vector<std::int32_t>&) {
            s.tactical_off = 0;
            for (int p = 0; p < n_players; ++p) {
                sd.update_player_ship_designs(p, hull_names(), false, 2, 0);
            }
        });
        run("ai", [&](DesignState& s, ShipDesign& sd, std::vector<std::int32_t>&) {
            for (int p = 0; p < n_players; ++p) {
                if (s.players.u8(p, 0x28) != 100) {
                    sd.refresh_ai_designs(p, hull_names(), difficulty, 0);
                }
            }
        });
        run("template", [&](DesignState&, ShipDesign& sd, std::vector<std::int32_t>& list) {
            for (int p = 0; p < n_players; ++p) {
                for (int slot = 0; slot < 6; ++slot) {
                    const RecordTable t = sd.initial_template(p, slot);
                    list.push_back(static_cast<std::int32_t>(t.u32(0, 0xF1)));
                    list.push_back(static_cast<std::int32_t>(t.u32(0, 0xED)));
                    list.push_back(static_cast<std::int32_t>(t.u32(0, 0xE9)));
                    list.push_back(t.u8(0, 0x25));
                }
            }
        });
        run("structure", [&](DesignState& s, ShipDesign& sd, std::vector<std::int32_t>& list) {
            for (int i = 0; i < s.num_ships; ++i) {
                list.push_back(static_cast<std::int32_t>(sd.ship_armour_hits(i)));
            }
            for (int p = 0; p < n_players; ++p) {
                for (int h = 0; h < 9; ++h) {
                    list.push_back(static_cast<std::int32_t>(sd.hull_structure(h, 0, p)));
                }
            }
        });
        ++compared;
    }
    std::cout << "ship design save parity: " << compared << " saves, " << stages << " stages compared\n";
}
