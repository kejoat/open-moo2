// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated test of the battles of turn step 25 (issue #187 part 4, docs/re/turn-sequence.md section 9): the cases of
// original/tools/oracle/battle_search_ref.py hold a save, the save after the original's steps 5 and 25 (run in the
// routine oracle) and the draws and stand-in calls of the original. The C++ loop runs the same two steps (the human's
// answers in the select-combat dialog and the results of tactical battles are replayed from the case) and must end
// with the same draws, random state and tables. In the cases of --combat real the original fought the human's tactical
// battles with AUTO; the C++ turn fights them itself. Runs only when OPENMOO2_BATTLE_CASES names a folder of cases (the
// player's data: never in the repository).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/invaders.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"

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

// One case folder: the settings, the draws, the stand-in calls and the replayed answers.
struct BattleCase {
    std::string fight;
    int tactical_off = 1;
    std::uint32_t end = 0;
    std::vector<std::uint32_t> draws;
    std::deque<std::array<int, 4>> human;  // star, player, side, colony
    std::deque<int> tactical;
    std::deque<std::array<int, 3>> colony;   // colony, stage, choice
    std::deque<std::array<int, 5>> bombard;  // colony, flag +2, bomb hits, flag +5, biological hits
    bool combat_real = false;                // the original's own tactical battles ran (AUTO for both sides)
    std::array<int, 6> settings{};           // its option bytes
    bool bombard_real = false;               // the original's own bombardment ran: `bombard` holds its results
    std::vector<std::vector<std::string>> calls;
};

// Parses one case file.
BattleCase read_case(const fs::path& path) {
    BattleCase c;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "tactical_off") {
            ls >> c.tactical_off;
        } else if (key == "fight") {
            ls >> c.fight;
        } else if (key == "end") {
            std::string hex;
            ls >> hex;
            c.end = static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
        } else if (key == "draw") {
            std::uint32_t n = 0;
            ls >> n;
            c.draws.push_back(n);
        } else if (key == "human_answer") {
            std::array<int, 4> a{};
            ls >> a[0] >> a[1] >> a[2] >> a[3];
            c.human.push_back(a);
        } else if (key == "bombard") {
            std::string how;
            ls >> how;
            c.bombard_real = how == "real";
        } else if (key == "combat") {
            std::string how;
            ls >> how;
            c.combat_real = how == "real";
        } else if (key == "settings") {
            for (int& v : c.settings) {
                ls >> v;
            }
        } else if (key == "tactical_bombardment" || key == "bombard_result") {
            std::array<int, 5> a{};
            ls >> a[0] >> a[1] >> a[2] >> a[3] >> a[4];
            c.bombard.push_back(a);
        } else if (key == "colony_answer") {
            std::array<int, 3> a{};
            ls >> a[0] >> a[1] >> a[2];
            c.colony.push_back(a);
        } else if (key == "tactical_result") {
            int r = 0;
            ls >> r;
            c.tactical.push_back(r);
        } else if (key == "call") {
            std::vector<std::string> v;
            std::string w;
            while (ls >> w) {
                v.push_back(w);
            }
            c.calls.push_back(v);
        }
    }
    return c;
}

constexpr int kTables = 7;
const char* const kTableNames[kTables] = {"players", "colonies", "planets", "stars", "leaders", "events", "ships"};

// The record tables of a state, for comparing them one by one.
std::array<const RecordTable*, kTables> tables_of(const TurnState& t) {
    return {&t.players, &t.colonies, &t.planets, &t.stars, &t.leaders, &t.events, &t.ships};
}

// Bytes that differ, with the first few printed.
std::size_t compare_tables(const std::string& name, const TurnState& ours, const TurnState& orig) {
    std::size_t total = 0;
    const auto a = tables_of(ours);
    const auto b = tables_of(orig);
    for (std::size_t t = 0; t < static_cast<std::size_t>(kTables); ++t) {
        const auto& x = a[t]->bytes();
        const auto& y = b[t]->bytes();
        const auto rec = static_cast<std::size_t>(a[t]->record_size());
        std::size_t shown = 0;
        for (std::size_t i = 0; i < std::min(x.size(), y.size()); ++i) {
            if (x[i] != y[i]) {
                ++total;
                if (shown++ < 6) {
                    std::cout << "  " << name << ": " << kTableNames[t] << " record " << i / rec << " +0x" << std::hex
                              << i % rec << std::dec << ": C++ " << int(x[i]) << " original " << int(y[i]) << "\n";
                }
            }
        }
    }
    return total;
}

}  // namespace

TEST_CASE("battles: step 25 equals the original's battle search on the oracle cases", "[turn][battles][data]") {
    const std::string dir = env_value("OPENMOO2_BATTLE_CASES");
    if (dir.empty()) {
        SKIP("OPENMOO2_BATTLE_CASES is not set");
    }
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    std::vector<fs::path> cases;
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.path().extension() == ".case") {
            cases.push_back(e.path());
        }
    }
    std::sort(cases.begin(), cases.end());
    REQUIRE_FALSE(cases.empty());
    // The hull class names the design routines write (a technology captured with a colony refreshes the designs) are
    // the player's texts; the reference run gives the original neutral names, the same as these.
    std::vector<std::string> hull_names;
    for (int k = 0; k < 6; ++k) {
        std::string n;
        for (int i = 0; i < 3 + k; ++i) {
            n.push_back(static_cast<char>(97 + (k * 3 + i) % 26));
        }
        hull_names.push_back(n);
    }
    int equal = 0, run = 0, battles = 0, bombardments = 0, with_switch = 0;
    for (const auto& path : cases) {
        const std::string name = path.stem().string();
        BattleCase bc = read_case(path);
        if (bc.fight != "real") {
            continue;  // the cases with a stand-in battle routine are for the search alone (not this test)
        }
        auto before = save::read_save_file(fs::path(dir) / (name + ".GAM"));
        const auto after = save::read_save_file(fs::path(dir) / (name + ".after.GAM"));
        REQUIRE(before.has_value());
        REQUIRE(after.has_value());
        save::apply_load_fixups(*before);  // the original loaded the file
        auto loaded = save::to_turn_state(*before, name);
        auto wanted = save::to_turn_state(*after, name + ".after");
        REQUIRE(loaded.has_value());
        REQUIRE(wanted.has_value());
        TurnState ts = std::move(*loaded);
        TurnState orig = std::move(*wanted);
        // The recorder stands in for the routine that counts a ship of the invaders as home and only notes the calls
        // (0x6485F, battle_search_ref.py): what it would have counted (#1766).
        for (const auto& call : bc.calls) {
            if (call.size() == 2 && call[0] == "antaran_restock") {
                invader_ship_home(orig.invaders, std::stoi(call[1]));
            }
        }
        ts.options.tactical_combat_off = bc.tactical_off;  // the reference run sets the option, not the save
        ts.hull_names = hull_names;
        TurnHooks hooks;
        hooks.battles_alone = true;  // the recorder's stand-ins
        for (int k = 1; k <= kTurnStepCount; ++k) {
            if (k != 5 && k != kStepTurnBattleSearch) {
                hooks.replace[static_cast<std::size_t>(k)] = [](TurnState&) {};
            }
        }
        // The leader's scene before a planned attack: "sneak_attack_popup WORDINGS ATTACKER MESSAGE".
        std::size_t speeches = 0;
        hooks.battle_speech = [&bc, &speeches](TurnState&, EconomyState&, int attacker, int /*defender*/, int message) {
            std::size_t n = 0;
            for (const auto& call : bc.calls) {
                if (call.front() == "sneak_attack_popup" && call.size() == 4 && n++ == speeches) {
                    ++speeches;
                    CHECK(std::stoi(call[2]) == attacker);
                    CHECK(std::stoi(call[3]) == message);
                    return std::stoi(call[1]);
                }
            }
            return 0;
        };
        hooks.battle_target = [&bc](TurnState&, EconomyState&, int star, int human) {
            if (bc.human.empty()) {
                return std::pair<int, int>{-1, -1};
            }
            const auto a = bc.human.front();
            bc.human.pop_front();
            CHECK(a[0] == star);
            CHECK(a[1] == human);
            return std::pair<int, int>{a[2], a[3]};
        };
        if (bc.combat_real) {  // the turn's own battles with AUTO for both sides
            ts.tactical_settings = {bc.settings[0], bc.settings[1], bc.settings[2],
                                    bc.settings[3], bc.settings[4], bc.settings[5]};
            std::ifstream in(fs::path(dir) / (name + ".state"));
            std::ostringstream text;
            text << in.rdbuf();
            if (const auto first = parse_tactical_state(text.str()); first.has_value()) {
                ts.effect_pictures = first->pictures;
            }
        }
        const auto drawn_battle = [&bc](TurnState&, EconomyState&, const BattleFight&) {
            if (bc.tactical.empty()) {
                return 0;
            }
            const int r = bc.tactical.front();
            bc.tactical.pop_front();
            return r;
        };
        if (!bc.combat_real) {
            hooks.tactical_battle = drawn_battle;
        }
        hooks.colony_choice = [&bc](TurnState&, EconomyState&, const ColonyChoice& q) {
            if (bc.colony.empty()) {
                return -1;
            }
            const auto a = bc.colony.front();
            bc.colony.pop_front();
            CHECK(a[0] == q.colony);
            CHECK(a[1] == q.stage);
            return a[2];
        };
        const auto drawn = [&bc](TurnState&, EconomyState&, const std::vector<int>&, BombRecord& rec) {
            if (bc.bombard.empty()) {
                return;
            }
            const auto a = bc.bombard.front();
            bc.bombard.pop_front();
            CHECK(a[0] == rec[1]);
            rec[2] = static_cast<std::uint8_t>(a[1]);
            rec[3] = static_cast<std::uint8_t>(a[2] & 0xFF);
            rec[4] = static_cast<std::uint8_t>((a[2] >> 8) & 0xFF);
            rec[5] = static_cast<std::uint8_t>(a[3]);
            rec[6] = static_cast<std::uint8_t>(a[4] & 0xFF);
            rec[7] = static_cast<std::uint8_t>((a[4] >> 8) & 0xFF);
        };
        if (!bc.bombard_real) {
            hooks.tactical_bombardment = drawn;
        } else if (!bc.combat_real) {
            // On in the Remake; a bombardment stays the original's (#987) but for weapon 40, which does nothing
            // in 1.31.
            bool special_torpedo = false;
            for (int s = 0; s < ts.ships.count(); ++s) {
                for (int k = 0; k < 8; ++k) {
                    special_torpedo = special_torpedo || ts.ships.u16(s, 0x1C + 8 * k) == 40;
                }
            }
            ts.tactical_options.screen_independent_rules = !special_torpedo;
            with_switch += special_torpedo ? 0 : 1;
        }
        const TurnReport rep = run_turn(ts, *rules, hooks);
        ++run;
        std::vector<std::uint32_t> got;
        for (const Draw& d : ts.draws) {
            got.push_back(d.n);
        }
        std::size_t first = 0;
        while (first < got.size() && first < bc.draws.size() && got[first] == bc.draws[first]) {
            ++first;
        }
        const std::size_t diff = compare_tables(name, ts, orig);
        const bool same = rep.ok && (bc.combat_real || got == bc.draws) && ts.rng.seed() == bc.end && diff == 0 &&
                          ts.interesting == orig.interesting && ts.invaders == orig.invaders;
        if (bc.bombard_real) {  // every bombardment, the trial ones too, has the original's hits
            std::deque<std::array<int, 5>> hits;
            for (const auto& e : ts.effects) {
                if (e.source == "battles" && e.v.size() == 6 && e.v[0] == 14) {
                    hits.push_back({static_cast<int>(e.v[1]), static_cast<int>(e.v[2]),
                                    static_cast<std::int16_t>(e.v[3]), static_cast<int>(e.v[4]),
                                    static_cast<std::int16_t>(e.v[5])});
                }
            }
            CHECK(hits == bc.bombard);
            bombardments += static_cast<int>(hits.size());
        }
        int fights = 0;
        for (const auto& e : ts.effects) {
            fights += e.source == "battles" && !e.v.empty() && e.v[0] == 1 ? 1 : 0;
        }
        battles += fights;
        std::cout << "battle case " << name << ": " << (same ? "EQUAL" : "differs") << ", draws " << got.size() << "/"
                  << bc.draws.size() << " (first difference at " << first << "), table bytes " << diff << ", battles "
                  << fights << (rep.ok ? "" : ", " + rep.error) << "\n";
        if (const std::string dump = env_value("OPENMOO2_BATTLE_DUMP"); !same && !dump.empty()) {
            std::ofstream out(fs::path(dump) / (name + ".cpp.txt"));
            for (const auto n : got) {
                out << "draw " << n << "\n";
            }
            for (const auto& e : ts.effects) {
                out << "effect " << e.step << " " << e.source;
                for (const auto v : e.v) {
                    out << " " << v;
                }
                out << "\n";
            }
            for (const auto& note : ts.notes) {
                out << "note " << note << "\n";
            }
        }
        if (!same && first < bc.draws.size()) {
            std::cout << "  draw " << first << ": C++ " << (first < got.size() ? static_cast<long>(got[first]) : -1L)
                      << " original " << bc.draws[first] << "\n";
        }
        equal += same ? 1 : 0;
        CHECK(same);
    }
    std::cout << "battle cases: " << equal << " of " << run << " equal, " << battles << " battles, " << bombardments
              << " tactical bombardments (" << with_switch << " cases with the Remake's switch)\n";
}
