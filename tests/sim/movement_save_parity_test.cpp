// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test: the C++ fleet movement code on the player's real saves against the model
// (original/tools/movement.py). Runs only when OPENMOO2_MOVEMENT_CASES names a case file written by
// original/tools/movement_save_cases.py and MOO2_SAVE_DIR the folder with the saves. Neither is in the repository; the
// test runs on the owner's PC only.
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
#include "openmoo2/sim/movement.hpp"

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
    bool error = false;
    std::uint32_t rng = 0;
    std::vector<std::vector<std::int32_t>> effects;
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
        } else if (key == "error") {
            stage->error = true;
        } else if (key == "rng") {
            ls >> stage->rng;
        } else if (key == "effect") {
            std::vector<std::int32_t> v;
            std::int32_t x = 0;
            while (ls >> x) {
                v.push_back(x);
            }
            stage->effects.push_back(v);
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

// The record tables of a state, for comparing them one by one.
std::vector<const RecordTable*> tables_of(const MovementState& s) {
    return {&s.players, &s.ships, &s.stars, &s.leaders, &s.colonies, &s.planets};
}

// The stage's changed bytes, generator state, effects and returned values against the model's.
void expect_stage(const MovementState& start, const MovementState& got, const std::vector<std::int32_t>& list,
                  const Stage& want, const std::string& tag) {
    INFO(tag);
    std::vector<std::vector<std::uint8_t>> bytes;
    for (const auto* t : tables_of(start)) {
        bytes.push_back(t->bytes());
    }
    for (const auto& d : want.diffs) {
        bytes[static_cast<std::size_t>(d[0])][static_cast<std::size_t>(d[1])] = static_cast<std::uint8_t>(d[2]);
    }
    bool tables_ok = true;
    std::uint32_t faults = 0;
    const auto got_tables = tables_of(got);
    for (std::size_t i = 0; i < got_tables.size(); ++i) {
        tables_ok = tables_ok && bytes[i] == got_tables[i]->bytes();
        faults += got_tables[i]->faults();
    }
    std::vector<std::vector<std::int32_t>> effects;
    for (const auto& e : got.effects) {
        std::vector<std::int32_t> row{static_cast<std::int32_t>(e.kind)};
        row.insert(row.end(), e.v.begin(), e.v.end());
        effects.push_back(row);
    }
    std::vector<std::int32_t> full = list;
    full.insert(full.end(), got.moved.begin(), got.moved.begin() + kLayout8.slots);
    CHECK(tables_ok);
    CHECK(faults == 0);
    CHECK(got.rng.seed() == want.rng);
    CHECK(effects == want.effects);
    CHECK(full == want.list);
}

// Unsigned 16-bit little-endian value at an offset.
int u16_at(const std::vector<std::uint8_t>& b, std::size_t o) {
    return static_cast<int>(b[o] | (b[o + 1] << 8));
}

// The first groups: the ships of one empire in orbit at one star (slot order), by the slot of their first ship.
std::vector<std::vector<int>> groups_of(const MovementState& s) {
    std::vector<std::vector<int>> out;
    std::vector<bool> used(static_cast<std::size_t>(s.num_ships), false);
    for (int i = 0; i < s.num_ships && out.size() < 4; ++i) {
        const int owner = s.ships.i8(i, 0x63);
        if (used[static_cast<std::size_t>(i)] || s.ships.u8(i, 0x64) != 0 || owner >= 8 || owner < 0) {
            continue;
        }
        const int star = s.ships.i16(i, 0x65);
        if (star < 0 || star >= 72) {
            continue;
        }
        std::vector<int> group;
        for (int j = 0; j < s.num_ships; ++j) {
            if (s.ships.u8(j, 0x64) == 0 && s.ships.i8(j, 0x63) == owner && s.ships.i16(j, 0x65) == star) {
                group.push_back(j);
                used[static_cast<std::size_t>(j)] = true;
            }
        }
        out.push_back(group);
    }
    return out;
}

}  // namespace

TEST_CASE("fleet movement: the C++ port reproduces the model on the player's saves", "[movement][data]") {
    const std::string cases_path = env_value("OPENMOO2_MOVEMENT_CASES");
    const std::string save_dir = env_value("MOO2_SAVE_DIR");
    if (cases_path.empty() || save_dir.empty()) {
        SKIP("OPENMOO2_MOVEMENT_CASES and MOO2_SAVE_DIR are not set");
    }
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto movement_rules = MovementRules::from_rule_file(*file);
    const auto leader_rules = LeaderRules::from_rule_file(*file);
    REQUIRE((movement_rules && leader_rules));
    const auto cases = read_cases(cases_path);
    REQUIRE_FALSE(cases.empty());
    int compared = 0;
    int stages = 0;
    int moving = 0;
    for (const auto& c : cases) {
        const auto saved = save::read_save_file(fs::path(save_dir) / c.name);
        REQUIRE(saved.has_value());
        auto loaded = save::to_economy_state(*saved, c.name);
        REQUIRE(loaded.has_value());
        const sim::EconomyState& eco = *loaded;
        std::ifstream raw_in(fs::path(save_dir) / c.name, std::ios::binary);
        const std::vector<std::uint8_t> raw((std::istreambuf_iterator<char>(raw_in)), std::istreambuf_iterator<char>());
        REQUIRE(raw.size() == 208000);  // every offset read below is inside the file
        MovementState start;
        start.players = eco.players;
        start.ships = eco.ships;
        std::copy(eco.stars.bytes().begin(), eco.stars.bytes().end(),
                  start.stars.bytes().begin());  // the extra record stays 0
        start.leaders = eco.leaders;
        start.colonies = eco.colonies;
        start.planets = eco.planets;
        start.num_players = eco.num_players;
        start.num_ships = u16_at(raw, 0x21F56);
        start.num_stars = u16_at(raw, 0x17AD1);
        start.num_colonies = u16_at(raw, 0x25B);
        start.game_mode = raw[0x2D];
        start.rng = eco.rng;
        for (int i = 0; i < start.num_ships; ++i) {
            moving += (start.ships.u8(i, 0x64) == 1 || start.ships.u8(i, 0x64) == 2) ? 1 : 0;
        }
        const auto run = [&](const char* name, auto body) {
            const auto it = c.stages.find(name);
            if (it == c.stages.end() || it->second.skip) {
                return;
            }
            MovementState s = start;
            Movement m(s, *movement_rules, *leader_rules);
            std::vector<std::int32_t> list;
            bool error = false;
            body(s, m, list, error);
            INFO(c.name << " " << name);
            CHECK(error == it->second.error);
            if (!it->second.error) {
                expect_stage(start, s, list, it->second, c.name + " " + name);
            }
            ++stages;
        };
        run("pass", [](MovementState&, Movement& m, std::vector<std::int32_t>&, bool&) { m.movement_pass(); });
        run("empires", [](MovementState&, Movement& m, std::vector<std::int32_t>&, bool&) { m.update_empires(); });
        run("etas", [](MovementState&, Movement& m, std::vector<std::int32_t>&, bool& error) {
            error = !m.recompute_etas(-1);
        });
        run("plan", [](MovementState& s, Movement& m, std::vector<std::int32_t>& list, bool& error) {
            for (const auto& group : groups_of(s)) {
                for (int dest = 0; dest <= s.num_stars; ++dest) {
                    const auto trip = m.plan_trip(group, dest);
                    if (!trip) {
                        error = true;
                        return;
                    }
                    list.insert(list.end(), trip->begin(), trip->end());
                }
            }
        });
        run("order", [](MovementState& s, Movement& m, std::vector<std::int32_t>& list, bool& error) {
            for (const auto& group : groups_of(s)) {
                const int dest = (s.ships.i16(group.front(), 0x65) + 7) % std::max(1, s.num_stars);
                const auto trip = m.plan_trip(group, dest);
                if (!trip) {
                    error = true;
                    return;
                }
                m.set_destination(group, dest, *trip);
                list.insert(list.end(), trip->begin(), trip->end());
            }
        });
        run("recall",
            [](MovementState&, Movement& m, std::vector<std::int32_t>&, bool& error) { error = !m.recall_pass(); });
        run("retreat", [](MovementState& s, Movement& m, std::vector<std::int32_t>&, bool& error) {
            int n = 0;
            for (int i = 0; i < s.num_ships; ++i) {
                if (s.ships.u8(i, 0x64) == 0) {
                    if (n % 3 == 0) {
                        s.ships.w8(i, 0x64, 9);
                    }
                    ++n;
                }
            }
            error = !m.retreat_pass();
        });
        ++compared;
    }
    std::cout << "fleet movement save parity: " << compared << " saves, " << stages << " stages compared, " << moving
              << " moving ships at the start\n";
}
