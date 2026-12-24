// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test: the C++ leaders, events, council and end-of-game code on the player's real saves against the
// models (original/tools/leaders.py, events.py, council.py, endgame.py). Runs only when OPENMOO2_LEADERS_CASES names a
// case file written by original/tools/leaders_save_cases.py and MOO2_SAVE_DIR the folder with the saves. Neither is in
// the repository; the test runs on the owner's PC only.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "event_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/endgame.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/leaders.hpp"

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

// The stage's changed bytes, generator state, effects and returned values against the model's.
void expect_stage(const std::vector<const RecordTable*>& start, const std::vector<const RecordTable*>& got,
                  std::uint32_t rng, const std::vector<std::vector<std::int32_t>>& effects,
                  const std::vector<std::int32_t>& list, const Stage& want, const std::string& tag) {
    INFO(tag);
    std::vector<std::vector<std::uint8_t>> bytes;
    for (const auto* t : start) {
        bytes.push_back(t->bytes());
    }
    for (const auto& d : want.diffs) {
        bytes[static_cast<std::size_t>(d[0])][static_cast<std::size_t>(d[1])] = static_cast<std::uint8_t>(d[2]);
    }
    bool tables_ok = true;
    std::uint32_t faults = 0;
    for (std::size_t i = 0; i < got.size(); ++i) {
        tables_ok = tables_ok && bytes[i] == got[i]->bytes();
        faults += got[i]->faults();
    }
    CHECK(tables_ok);
    CHECK(faults == 0);
    CHECK(rng == want.rng);
    CHECK(effects == want.effects);
    CHECK(list == want.list);
}

// Unsigned 32-bit little-endian value at an offset.
std::uint32_t u32_at(const std::vector<std::uint8_t>& b, std::size_t o) {
    return static_cast<std::uint32_t>(b[o]) | (static_cast<std::uint32_t>(b[o + 1]) << 8) |
           (static_cast<std::uint32_t>(b[o + 2]) << 16) | (static_cast<std::uint32_t>(b[o + 3]) << 24);
}
// Unsigned 16-bit little-endian value at an offset.
int u16_at(const std::vector<std::uint8_t>& b, std::size_t o) {
    return static_cast<int>(b[o] | (b[o + 1] << 8));
}
// Signed 16-bit little-endian value at an offset.
int s16_at(const std::vector<std::uint8_t>& b, std::size_t o) {
    return static_cast<std::int16_t>(u16_at(b, o));
}

// Effects as lists of numbers, the form of the case file.
template <class Effects>
std::vector<std::vector<std::int32_t>> flat_effects(const Effects& effects) {
    std::vector<std::vector<std::int32_t>> out;
    for (const auto& e : effects) {
        std::vector<std::int32_t> v{static_cast<std::int32_t>(e.kind)};
        v.insert(v.end(), e.v.begin(), e.v.end());
        out.push_back(std::move(v));
    }
    return out;
}

}  // namespace

TEST_CASE("leaders, events, council and end of the game: the C++ ports reproduce the models on the player's saves",
          "[leaders][events][council][data]") {
    const std::string cases_path = env_value("OPENMOO2_LEADERS_CASES");
    const std::string save_dir = env_value("MOO2_SAVE_DIR");
    if (cases_path.empty() || save_dir.empty()) {
        SKIP("OPENMOO2_LEADERS_CASES and MOO2_SAVE_DIR are not set");
    }
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto leader_rules = LeaderRules::from_rule_file(*file);
    const auto event_rules = EventRules::from_rule_file(*file);
    const auto council_rules = CouncilRules::from_rule_file(*file);
    const auto end_rules = EndgameRules::from_rule_file(*file);
    REQUIRE((leader_rules && event_rules && council_rules && end_rules));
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
        REQUIRE(raw.size() == 208000);  // every offset read below is inside the file
        const int nstars = u16_at(raw, 0x17AD1);
        const std::int64_t stardate = u32_at(raw, 0x29);
        int human = 0;
        for (int p = 0; p < eco.num_players; ++p) {
            if (eco.players.u8(p, 0x28) == 100) {
                human = p;
                break;
            }
        }
        if (const auto it = c.stages.find("leaders"); it != c.stages.end() && !it->second.skip) {
            LeaderState start;
            start.players = eco.players;
            start.leaders = eco.leaders;
            start.ships = eco.ships;
            start.stars = eco.stars;
            start.num_players = eco.num_players;
            start.num_stars = nstars;
            start.stardate = stardate;
            start.rng = eco.rng;
            LeaderState s = start;
            Leaders(s, *leader_rules).turn();
            std::vector<std::vector<std::int32_t>> fx;
            for (const auto& e : s.effects) {
                fx.push_back({static_cast<std::int32_t>(e.kind), e.a, e.b});
            }
            expect_stage({&start.players, &start.leaders, &start.ships, &start.stars},
                         {&s.players, &s.leaders, &s.ships, &s.stars}, s.rng.seed(), fx, {}, it->second,
                         c.name + " leaders");
            ++stages;
        }
        if (const auto it = c.stages.find("events"); it != c.stages.end() && !it->second.skip) {
            EventWorld start;
            start.events = eco.events;
            start.players = eco.players;
            start.colonies = eco.colonies;
            start.planets = eco.planets;
            start.stars = eco.stars;
            start.ships = eco.ships;
            start.leaders = eco.leaders;
            start.num_players = eco.num_players;
            start.num_colonies = eco.num_colonies;
            start.num_ships = eco.num_ships;
            start.num_stars = nstars;
            start.stardate = stardate;
            start.difficulty = eco.difficulty;
            start.opt_events = raw[0x30];
            start.opt_invaders = raw[0x101];
            start.mode = u16_at(raw, 0x32840);
            start.last_event = stardate - 100;  // a fixed input, as in the case writer: an event is due
            start.delay = 5;
            start.rng = eco.rng;
            test::set_fixed_event_hooks(start, 1);
            EventWorld s = start;
            Events e(s, *event_rules);
            e.determine_event();
            e.turn_effects();
            expect_stage({&start.events, &start.players, &start.colonies, &start.planets, &start.stars, &start.ships,
                          &start.leaders},
                         {&s.events, &s.players, &s.colonies, &s.planets, &s.stars, &s.ships, &s.leaders}, s.rng.seed(),
                         flat_effects(s.effects), {}, it->second, c.name + " events");
            ++stages;
        }
        if (const auto it = c.stages.find("council"); it != c.stages.end() && !it->second.skip) {
            CouncilState start;
            start.players = eco.players;
            start.num_players = eco.num_players;
            start.rng = eco.rng;
            start.dip_mode = u16_at(raw, 0x32840);
            start.session = u16_at(raw, 0x32840);
            start.winner = -1;  // in no save: a load sets it to "nobody"
            start.next_turn = s16_at(raw, 0x32842);
            start.current = human;
            start.difficulty = eco.difficulty;
            start.mode = raw[0x2D];
            start.star_count = nstars;
            start.stardate = stardate;
            for (int s = 0; s < nstars; ++s) {
                start.marked_stars += eco.stars.u8(s, 0x14) != 0xFF ? 1 : 0;
                PerEmpire<std::uint8_t> row{};
                for (int p = 0; p < 8; ++p) {
                    row[static_cast<std::size_t>(p)] = static_cast<std::uint8_t>(eco.stars.u8(s, 0x67 + p));
                }
                start.star_marks.push_back(row);
            }
            CouncilState s = start;
            Council council(s, *council_rules);
            council.hold_council(2, 0);
            const bool over = council.end_check();
            std::vector<std::int32_t> list{s.session,
                                           s.winner,
                                           s.next_turn,
                                           s.cand[0],
                                           s.cand[1],
                                           s.side,
                                           s.state,
                                           s.chosen,
                                           s.voter,
                                           s.weight,
                                           s.total,
                                           s.tally[0],
                                           s.tally[1],
                                           s.cand_votes[0],
                                           s.cand_votes[1],
                                           s.dip_mode,
                                           static_cast<std::int32_t>(s.voters.size())};
            list.insert(list.end(), s.voters.begin(), s.voters.end());
            list.insert(list.end(), s.votes.begin(), s.votes.end());
            list.push_back(over ? 1 : 0);
            expect_stage({&start.players}, {&s.players}, s.rng.seed(), flat_effects(s.effects), list, it->second,
                         c.name + " council");
            ++stages;
        }
        if (const auto it = c.stages.find("endgame"); it != c.stages.end() && !it->second.skip) {
            EndgameState start;
            start.players = eco.players;
            start.colonies = eco.colonies;
            start.planets = eco.planets;
            start.stars = eco.stars;
            start.leaders = eco.leaders;
            start.ships = eco.ships;
            start.num_players = eco.num_players;
            start.num_colonies = eco.num_colonies;
            start.num_ships = eco.num_ships;
            start.num_stars = nstars;
            start.current = human;
            start.galaxy_size = raw[0x104];
            start.stardate = stardate;
            start.may_get = [](int, int) { return true; };
            EndgameState s = start;
            Endgame g(s, *end_rules);
            g.ship_icons_update();
            std::vector<std::int32_t> list;
            for (int e = 0; e < s.num_players; ++e) {
                const auto f = g.final_score(e);
                for (const int v : {f.conquest, f.tech, f.antares, f.orion, f.council, f.captured, f.people, f.time,
                                    f.total, f.percent, f.score}) {
                    list.push_back(v);
                }
            }
            expect_stage({&start.players, &start.colonies, &start.planets, &start.stars, &start.leaders, &start.ships},
                         {&s.players, &s.colonies, &s.planets, &s.stars, &s.leaders, &s.ships}, 0,
                         flat_effects(s.effects), list, it->second, c.name + " endgame");
            ++stages;
        }
        ++compared;
    }
    std::cout << "leaders/events/council/endgame save parity: " << compared << " saves, " << stages
              << " stages compared\n";
}
