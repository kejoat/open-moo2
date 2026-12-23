// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test of the turn loop (issue #141): runs one whole turn of the C++ loop on the player's real saves
// and compares the draws of every step with the draws recorded in the original (docs/re/turn-sequence.md section 6,
// original/tools/turn_seq_export.py). Runs only when OPENMOO2_TURN_PAIRS names a folder with `NAME.GAM` (the save the
// recording started from) and `NAME.draws` (the exported recording). Neither is in the repository; the test runs on the
// owner's PC only.
//
// Steps without a port replay the recorded draws, so the later steps start from the right state; before every step the
// generator is set to the recorded state, so each step is compared on its own. The result is one table row per step
// and recording: draws of the C++ step against the recorded ones, and the first draw that differs (its n or state).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_windows.hpp"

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

// One recorded draw: range, generator state and the routine of the original that drew.
struct RecDraw {
    std::uint32_t n = 0;
    std::uint32_t state = 0;
    std::string routine;
};

// A recorded turn: the start state and the draws of every step.
struct Recording {
    std::uint32_t start = 0;
    std::map<int, std::vector<RecDraw>> by_step;  // all runs of a step, concatenated
    int last_step = 0;
};

// Parses a `NAME.draws` file.
Recording read_recording(const fs::path& path) {
    std::ifstream in(path);
    Recording rec;
    std::string line;
    int step = 0;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "turn") {
            std::string hex;
            std::int64_t stardate = 0;
            ls >> stardate >> hex;
            rec.start = static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
        } else if (key == "step") {
            ls >> step;
            rec.by_step[step];  // present even without draws
            rec.last_step = std::max(rec.last_step, step);
        } else if (key == "d") {
            RecDraw d;
            std::string hex;
            ls >> d.n >> hex >> d.routine;
            d.state = static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
            rec.by_step[step].push_back(d);
        }
    }
    return rec;
}

// The draws of every step must match. One exception: in the recording `battle1` the human chose a target in step 25
// (the remake's turn has no human here, so it plays on with the next battle).
bool may_differ(const std::string& recording, int step) {
    return recording == "battle1" && step == 25;
}

// One line of the result table: a step and how its draws compare.
struct Row {
    int step = 0;
    const char* label = "";
    StepKind kind{};
    bool hooked = false;
    bool recorded = false;
    std::size_t cpp = 0;
    std::size_t rec = 0;
    std::string first_diff;  // empty = equal
};

// ---- table contents after the turn (turn pairs with an after-save) ----
constexpr int kTableCount = 7;
// The record tables of a turn state, by name, in the order of tables_of().
const char* const kTableNames[kTableCount] = {"players", "colonies", "planets", "stars", "leaders", "events", "ships"};

// The record tables of a state, for comparing them one by one.
std::array<const RecordTable*, kTableCount> tables_of(const TurnState& t) {
    return {&t.players, &t.colonies, &t.planets, &t.stars, &t.leaders, &t.events, &t.ships};
}

using Snapshot = std::array<std::vector<std::uint8_t>, kTableCount>;

// A copy of the tables, taken before a step.
Snapshot snapshot_of(const TurnState& t) {
    Snapshot s;
    const auto tabs = tables_of(t);
    for (std::size_t i = 0; i < tabs.size(); ++i) {
        s[i] = tabs[i]->bytes();
    }
    return s;
}

// Which step wrote each byte last (0 = none) and how many bytes each step changed per table.
struct Writers {
    std::array<std::vector<std::uint8_t>, kTableCount> last_step{};
    std::map<int, std::array<std::size_t, kTableCount>> changed;  // step -> changed bytes per table
};

// Prints which record bytes the step changed differently than the original.
void report_tables(const std::string& name, const Snapshot& before, const TurnState& ours, const TurnState& orig,
                   const Writers& w) {
    const Snapshot mine = snapshot_of(ours);
    const Snapshot want = snapshot_of(orig);
    struct Cell {
        std::size_t touched = 0;
        std::size_t equal = 0;
    };
    std::map<int, std::array<Cell, kTableCount>> per_step;
    std::array<std::size_t, kTableCount> missed{};      // the original changed the byte, no C++ step touched it
    std::array<std::size_t, kTableCount> wrong{};       // a C++ step touched it and the end value differs
    std::array<std::size_t, kTableCount> collateral{};  // C++ changed a byte the original left alone
    std::array<std::map<int, std::size_t>, kTableCount> missed_off;
    std::array<std::map<int, std::size_t>, kTableCount> wrong_off;
    for (std::size_t t = 0; t < kTableCount; ++t) {
        const int rec = tables_of(ours)[t]->record_size();
        const std::size_t n = std::min({mine[t].size(), want[t].size(), before[t].size()});
        for (std::size_t i = 0; i < n; ++i) {
            const int step = w.last_step[t][i];
            const bool orig_changed = want[t][i] != before[t][i];
            const bool equal = mine[t][i] == want[t][i];
            if (step != 0) {
                ++per_step[step][t].touched;
                if (equal) {
                    ++per_step[step][t].equal;
                } else {
                    ++wrong[t];
                    if (wrong[t] <= 4 || !env_value("OPENMOO2_TURN_WRONG").empty()) {
                        std::cout << "    wrong " << kTableNames[t] << " record " << i / static_cast<std::size_t>(rec)
                                  << " +0x" << std::hex << i % static_cast<std::size_t>(rec) << std::dec << ": before "
                                  << int(before[t][i]) << " C++ " << int(mine[t][i]) << " original " << int(want[t][i])
                                  << " (step " << step << ")\n";
                    }
                    ++wrong_off[t][static_cast<int>(i % static_cast<std::size_t>(rec))];
                    if (!orig_changed) {
                        ++collateral[t];
                    }
                }
            } else if (orig_changed) {
                ++missed[t];
                ++missed_off[t][static_cast<int>(i % static_cast<std::size_t>(rec))];
            }
        }
    }
    std::cout << "table parity " << name << " (after the whole turn; per step: bytes the C++ step changed that end up "
              << "equal / changed):\n";
    for (const auto& [step, cells] : per_step) {
        std::cout << "  step " << step << ":";
        for (std::size_t t = 0; t < kTableCount; ++t) {
            if (cells[t].touched != 0) {
                std::cout << " " << kTableNames[t] << " " << cells[t].equal << "/" << cells[t].touched;
            }
        }
        std::cout << "\n";
    }
    const auto top = [](const std::map<int, std::size_t>& m) {
        std::vector<std::pair<std::size_t, int>> v;
        for (const auto& [off, n] : m) {
            v.emplace_back(n, off);
        }
        std::sort(v.rbegin(), v.rend());
        std::ostringstream o;
        for (std::size_t i = 0; i < v.size() && i < 6; ++i) {
            o << " +0x" << std::hex << v[i].second << std::dec << "(" << v[i].first << ")";
        }
        return o.str();
    };
    for (std::size_t t = 0; t < kTableCount; ++t) {
        const bool same = mine[t] == want[t];
        std::cout << "  table " << kTableNames[t] << ": " << (same ? "IDENTICAL" : "differs") << ", wrong " << wrong[t]
                  << " (not in the original " << collateral[t] << "), missed " << missed[t];
        if (!same) {
            if (wrong[t] != 0) {
                std::cout << "; wrong at" << top(wrong_off[t]);
            }
            if (missed[t] != 0) {
                std::cout << "; missed at" << top(missed_off[t]);
            }
        }
        std::cout << "\n";
    }
}

// Checks on the after-save that hold in every turn pair: a colony founded in the turn (slot free before, used after)
// equals the original's record byte for byte (step 15 settling), and every treasury equals the original's once the cash
// finds of the stars the empire claimed in the turn are added (a one-shot special 2 or 3 gives 50 or 100 BC and becomes
// the marker 50 / 60 plus the empire; the discovery routine is not ported).
void check_after_turn(const std::string& name, const Snapshot& before, const TurnState& ours, const TurnState& orig,
                      const TurnRules& rules) {
    const auto rec = static_cast<std::size_t>(kColonyRecord);
    const int n = std::min(ours.num_colonies, orig.num_colonies);
    for (int c = 0; c < n; ++c) {
        const auto base = static_cast<std::size_t>(c) * rec;
        if (before[1][base] == 0xFF && ours.colonies.u8(c, 0) != 0xFF) {
            INFO(name << ": colony " << c << " founded in the turn");
            for (std::size_t o = 0; o < rec; ++o) {
                INFO("+0x" << std::hex << o);
                CHECK(ours.colonies.u8(c, static_cast<int>(o)) == orig.colonies.u8(c, static_cast<int>(o)));
            }
        }
    }
    // Report probe (#191): where the original's after-save has the bit of an empire set, ours has it set too (the
    // original sets it only once no report is pending; the player of the recording clicked them away).
    INFO(name << ": reports_done");
    const auto read = std::make_unique<TurnState>(ours);
    for (int p = 0; p < read->num_players; ++p) {
        if (((orig.reports_done >> p) & 1) != 0) {
            read_turn_windows(*read, rules, static_cast<PlayerId>(p));
        }
    }
    CHECK((read->reports_done & orig.reports_done) == orig.reports_done);
    // History block (step 50, #177): the write position, the four scales and every graph array of every empire.
    INFO(name << ": history block");
    CHECK(ours.history_index == orig.history_index);
    CHECK(ours.history_scale == orig.history_scale);
    for (int e = 0; e < ours.num_players; ++e) {
        for (const int base : {0x8DF, 0xA3D, 0xB9B, 0xCF9}) {
            int wrong = 0;
            for (int j = 0; j < 350; ++j) {
                wrong += ours.players.u8(e, base + j) != orig.players.u8(e, base + j) ? 1 : 0;
            }
            INFO("empire " << e << " graph array +0x" << std::hex << base);
            CHECK(wrong == 0);
        }
    }
    // The empire flags of the turn (step 18 clears them, arrivals and shortfalls set them).
    CHECK(ours.interesting == orig.interesting);
    // The cash finds of the star discoveries (step 25) are ported: the treasuries are equal as they are.
    for (int e = 0; e < ours.num_players; ++e) {
        INFO(name << ": treasury of empire " << e);
        CHECK(static_cast<std::int32_t>(ours.players.u32(e, 0x32)) ==
              static_cast<std::int32_t>(orig.players.u32(e, 0x32)));
    }
    // Star controller bytes and specials (steps 40 and 25), colony slot reservations (step 40) and the crew experience
    // of every ship (step 27) equal the original's.
    for (int st = 0; st < ours.num_stars; ++st) {
        INFO(name << ": star " << st);
        CHECK(ours.stars.u8(st, 0x37) == orig.stars.u8(st, 0x37));
        CHECK(ours.stars.u8(st, 0x28) == orig.stars.u8(st, 0x28));
    }
    for (int c = 0; c < ours.num_colonies && c < orig.num_colonies; ++c) {
        INFO(name << ": colony slot " << c);
        CHECK(ours.colonies.u8(c, 1) == orig.colonies.u8(c, 1));
    }
    for (int sh = 0; sh < ours.num_ships && sh < orig.num_ships; ++sh) {
        INFO(name << ": ship " << sh);
        CHECK(ours.ships.u16(sh, 0x72) == orig.ships.u16(sh, 0x72));
        CHECK(ours.ships.u8(sh, 0x71) == orig.ships.u8(sh, 0x71));
    }
}

}  // namespace

TEST_CASE("turn loop: the draws of every step match the original's recorded turns", "[turn][data]") {
    const std::string dir = env_value("OPENMOO2_TURN_PAIRS");
    if (dir.empty()) {
        SKIP("OPENMOO2_TURN_PAIRS is not set");
    }
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());

    std::vector<fs::path> draws_files;
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.path().extension() == ".draws") {
            draws_files.push_back(e.path());
        }
    }
    std::sort(draws_files.begin(), draws_files.end());
    REQUIRE_FALSE(draws_files.empty());

    std::map<int, int> matched;   // step -> recordings where it matched
    std::map<int, int> compared;  // step -> recordings where it was compared
    for (const auto& draws_path : draws_files) {
        const std::string name = draws_path.stem().string();
        auto saved = save::read_save_file(fs::path(dir) / (name + ".GAM"));
        if (!saved.has_value()) {
            FAIL_CHECK("turn parity " << name << ": draws without a readable save: " << saved.error().message);
            continue;
        }
        save::apply_load_fixups(*saved);  // the original loaded the file
        auto loaded = save::to_turn_state(*saved, name);
        REQUIRE(loaded.has_value());
        TurnState ts = std::move(*loaded);
        // The AI designs are named from the player's ship name list (OPENMOO2_TURN_DATA = a folder with SHIPNAME.LBX).
        if (const std::string data_dir = env_value("OPENMOO2_TURN_DATA"); !data_dir.empty()) {
            content::DataFiles data{fs::path(data_dir)};
            auto names = content::load_ship_names(data);
            REQUIRE(names.has_value());
            ts.ship_names = std::move(*names);
        }
        const Recording rec = read_recording(draws_path);
        REQUIRE(ts.rng.seed() == rec.start);

        std::uint32_t rec_state = rec.start;
        std::vector<Row> rows;
        TurnHooks hooks;
        const auto replay = [&rec](int step) {
            return [&rec, step](TurnState& s) {
                const auto it = rec.by_step.find(step);
                if (it == rec.by_step.end()) {
                    return;
                }
                for (const RecDraw& d : it->second) {
                    (void)s.rng.rnd(d.n);
                }
            };
        };
        for (const StepInfo& info : turn_steps()) {
            if (info.kind == StepKind::not_ported) {
                hooks.replace[static_cast<std::size_t>(info.number)] = replay(info.number);
            }
        }
        // Step 25 runs the ported battle search (#187 part 4); a human never attacks here (no select-combat hook), so a
        // recording in which the human chose a target differs from the human's choice on (reported, not required).
        hooks.ai_ratings = [&rec](TurnState& s) {
            const auto it = rec.by_step.find(s.step);
            if (it == rec.by_step.end()) {
                return;
            }
            for (const RecDraw& d : it->second) {
                if (d.routine == "ai_empire_ratings") {
                    (void)s.rng.rnd(d.n);
                }
            }
        };
        // The AI ship design rolls an AI draws right after it gained a technology: everything of the recorded step 31
        // that is not the research check, from the position the C++ step has reached.
        // (Built in since part 4a; OPENMOO2_TURN_REPLAY_DESIGN=1 replays the recorded rolls instead.)
        if (env_value("OPENMOO2_TURN_REPLAY_DESIGN") == "1") {
            hooks.after_player_research = [&rec](TurnState& s, int) {
                const auto it = rec.by_step.find(kStepTurnPlayerEconomyStep);
                if (it == rec.by_step.end()) {
                    return;
                }
                std::size_t i = s.draws.size() - s.step_first_draw;
                while (i < it->second.size() && it->second[i].routine != "research_turn_check") {
                    (void)s.rng.rnd(it->second[i].n);
                    ++i;
                }
            };
        }
        const Snapshot start_tables = snapshot_of(ts);
        Snapshot prev = start_tables;
        Writers writers;
        for (std::size_t t = 0; t < kTableCount; ++t) {
            writers.last_step[t].assign(start_tables[t].size(), 0);
        }
        hooks.before_step = [&](TurnState& s, int) {
            s.rng.set_seed(rec_state);
            prev = snapshot_of(s);
        };
        std::vector<std::int64_t> treasury(static_cast<std::size_t>(ts.num_players));
        for (int p = 0; p < ts.num_players; ++p) {
            treasury[static_cast<std::size_t>(p)] = static_cast<std::int32_t>(ts.players.u32(p, 0x32));
        }
        std::ostringstream treasury_log;
        hooks.after_step = [&](TurnState& s, const StepRun& run) {
            for (int p = 0; p < s.num_players; ++p) {
                const std::int64_t now = static_cast<std::int32_t>(s.players.u32(p, 0x32));
                if (now != treasury[static_cast<std::size_t>(p)]) {
                    treasury_log << "  treasury empire " << p << " step " << run.step << ": "
                                 << treasury[static_cast<std::size_t>(p)] << " -> " << now << "\n";
                    treasury[static_cast<std::size_t>(p)] = now;
                }
            }
            {
                const Snapshot now = snapshot_of(s);
                auto& changed = writers.changed[run.step];
                for (std::size_t t = 0; t < kTableCount; ++t) {
                    for (std::size_t i = 0; i < now[t].size() && i < prev[t].size(); ++i) {
                        if (now[t][i] != prev[t][i]) {
                            writers.last_step[t][i] = static_cast<std::uint8_t>(run.step);
                            ++changed[t];
                        }
                    }
                }
            }
            Row row;
            row.step = run.step;
            row.label = run.label;
            row.kind = run.kind;
            row.hooked = run.hooked;
            row.cpp = run.draws;
            const auto it = rec.by_step.find(run.step);
            row.recorded = it != rec.by_step.end();
            if (row.recorded) {
                const auto& want = it->second;
                row.rec = want.size();
                for (std::size_t k = 0; k < std::max(want.size(), run.draws); ++k) {
                    if (k >= want.size() || k >= run.draws) {
                        row.first_diff = "draw " + std::to_string(k) + ": " +
                                         (k >= run.draws ? "C++ made no more"
                                                         : "recording has no more, C++ drew rnd(" +
                                                               std::to_string(s.draws[run.first_draw + k].n) + ")");
                        break;
                    }
                    const Draw got = s.draws[run.first_draw + k];
                    if (got.n != want[k].n || got.state != want[k].state) {
                        std::ostringstream o;
                        o << "draw " << k << " (" << want[k].routine << "): C++ rnd(" << got.n << ") -> " << std::hex
                          << got.state << ", recorded rnd(" << std::dec << want[k].n << ") -> " << std::hex
                          << want[k].state;
                        row.first_diff = o.str();
                        break;
                    }
                }
                if (!want.empty()) {
                    rec_state = want.back().state;
                }
            }
            rows.push_back(row);
        };
        const TurnReport rep = run_turn(ts, *rules, hooks);
        INFO(name << ": " << rep.error);
        CHECK(rep.ok);

        std::cout << "turn parity " << name << " (stardate " << ts.stardate - 1 << ", " << ts.num_players
                  << " empires, " << ts.num_colonies << " colony slots):\n";
        std::string first;
        for (const Row& row : rows) {
            if (!row.recorded) {
                continue;
            }
            ++compared[row.step];
            const bool ok = row.first_diff.empty();
            if (ok) {
                ++matched[row.step];
            } else if (first.empty() && row.kind != StepKind::not_ported) {
                first = std::to_string(row.step) + " " + row.label;
            }
            const char* mode = row.hooked ? "replay" : (row.kind == StepKind::not_ported ? "no-op " : "port  ");
            if (row.cpp != 0 || row.rec != 0 || !ok) {
                std::cout << "  " << (row.step < 10 ? " " : "") << row.step << " " << row.label << " [" << mode << "] "
                          << row.cpp << "/" << row.rec << " draws: " << (ok ? "match" : row.first_diff) << "\n";
            }
        }
        std::cout << treasury_log.str();
        std::cout << "  first differing ported step: " << (first.empty() ? "none" : first) << "\n";
        const fs::path after_path = fs::path(dir) / (name + ".after.GAM");
        if (fs::exists(after_path)) {
            const auto after_save = save::read_save_file(after_path);
            REQUIRE(after_save.has_value());
            auto after_state = save::to_turn_state(*after_save, name + ".after");
            REQUIRE(after_state.has_value());
            INFO(name << ": the after-save must be one turn later, or the recording is of no use here");
            REQUIRE(after_state->stardate == ts.stardate);
            report_tables(name, start_tables, ts, *after_state, writers);
            check_after_turn(name, start_tables, ts, *after_state, *rules);
            // Since #141 part 5 every table equals the original's after one whole turn (the AI design names need the
            // ship name list: OPENMOO2_TURN_DATA).
            const Snapshot mine = snapshot_of(ts);
            const Snapshot want = snapshot_of(*after_state);
            for (std::size_t t = 0; t < kTableCount; ++t) {
                if (t == 0 && ts.ship_names.empty()) {
                    continue;
                }
                INFO(name << ": table " << kTableNames[t] << " after the turn");
                CHECK(mine[t] == want[t]);
            }
            std::cout << "  stardate " << ts.stardate << " vs " << after_state->stardate << ", colonies "
                      << ts.num_colonies << " vs " << after_state->num_colonies << ", ships " << ts.num_ships << " vs "
                      << after_state->num_ships << "\n";
        }
        for (const Row& row : rows) {
            if (row.recorded && !may_differ(name, row.step)) {
                INFO(name << " step " << row.step << " " << row.label << ": " << row.first_diff);
                CHECK(row.first_diff.empty());
            }
        }
    }
    std::cout << "turn parity summary (recordings matched / compared per step):";
    for (const auto& [step, n] : compared) {
        std::cout << " " << step << ":" << matched[step] << "/" << n;
    }
    std::cout << "\n";
}
