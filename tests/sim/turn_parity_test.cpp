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
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
namespace fs = std::filesystem;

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

struct RecDraw {
    std::uint32_t n = 0;
    std::uint32_t state = 0;
    std::string routine;
};

struct Recording {
    std::uint32_t start = 0;
    std::map<int, std::vector<RecDraw>> by_step;  // all runs of a step, concatenated
    int last_step = 0;
};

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

// Steps whose draws the C++ loop must reproduce exactly (verified 2026-12-15 on 7 recordings of 7 saves); the others
// are only reported: 22 (a colony founded by an unported step), 26 (the stardate of the last event is not in a save)
// and 44 (state of the unported steps), see docs/re/turn-sequence.md "C++ turn loop". Grows with the ports.
const std::vector<int>& must_match_steps() {
    static const std::vector<int> steps = {8, 9, 10, 16, 21, 31, 47};
    return steps;
}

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
        const auto saved = save::read_save_file(fs::path(dir) / (name + ".GAM"));
        if (!saved.has_value()) {
            std::cout << "turn parity " << name << ": skipped, " << saved.error().message << "\n";
            continue;
        }
        auto loaded = save::to_turn_state(*saved, name);
        REQUIRE(loaded.has_value());
        TurnState ts = std::move(*loaded);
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
        hooks.ai_ratings = [&rec](TurnState& s) {
            const auto it = rec.by_step.find(kStepAiResearchPass);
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
        hooks.before_step = [&](TurnState& s, int) { s.rng.set_seed(rec_state); };
        hooks.after_step = [&](TurnState& s, const StepRun& run) {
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
        std::cout << "  first differing ported step: " << (first.empty() ? "none" : first) << "\n";
        for (const int step : must_match_steps()) {
            for (const Row& row : rows) {
                if (row.step == step && row.recorded) {
                    INFO(name << " step " << step << " " << row.label << ": " << row.first_diff);
                    CHECK(row.first_diff.empty());
                }
            }
        }
    }
    std::cout << "turn parity summary (recordings matched / compared per step):";
    for (const auto& [step, n] : compared) {
        std::cout << " " << step << ":" << matched[step] << "/" << n;
    }
    std::cout << "\n";
}
