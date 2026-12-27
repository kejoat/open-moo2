// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated step-by-step comparison of whole turns (issues #192, #210, docs/re/turn-sequence.md): the references of
// original/tools/oracle/turn_steps_ref.py hold a save and what every step of the original's end-of-turn routine (run
// in the routine oracle) drew and changed. The C++ loop runs the same turn; after every step the tables, the counts,
// the draws and the generator state are compared, then the original's state is taken over, so that every step of every
// turn is checked on its own. Runs only when OPENMOO2_TURN_STEPS names a folder of references (the player's data:
// never in the repository). OPENMOO2_TURN_STEPS_ONLY limits the run to the references whose name contains the text,
// OPENMOO2_TURN_STEPS_VERBOSE prints every differing byte, OPENMOO2_TURN_STEPS_LIST the effects and notes of a step
// that differs.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_reports.hpp"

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

// What the original did in one step: generator state, draws, calls and changed bytes.
struct RefStep {
    std::uint32_t state = 0;
    std::vector<std::uint32_t> draws;
    std::vector<std::string> calls;
    std::vector<std::pair<std::size_t, std::vector<std::uint8_t>>> bytes;  // save file offset, new bytes
};

// The reference of one recorded turn.
struct Reference {
    RefStep init;
    std::map<int, RefStep> steps;
    bool complete = false;
};

// Parses a reference file.
Reference read_reference(const fs::path& path) {
    Reference ref;
    RefStep* at = &ref.init;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "step") {
            int n = 0;
            std::string hex;
            ls >> n >> hex;
            at = &ref.steps[n];
            at->state = static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
        } else if (key == "d") {
            std::uint32_t n = 0;
            ls >> n;
            at->draws.push_back(n);
        } else if (key == "c") {
            at->calls.push_back(line.substr(2));
        } else if (key == "b") {
            std::string off;
            std::string hex;
            ls >> off >> hex;
            std::vector<std::uint8_t> v;
            for (std::size_t k = 0; k + 1 < hex.size(); k += 2) {
                v.push_back(static_cast<std::uint8_t>(std::stoul(hex.substr(k, 2), nullptr, 16)));
            }
            at->bytes.emplace_back(std::stoul(off, nullptr, 16), std::move(v));
        } else if (key == "end") {
            ref.complete = true;
        }
    }
    return ref;
}

constexpr int kTables = 7;
const char* const kTableNames[kTables] = {"players", "colonies", "planets", "stars", "leaders", "events", "ships"};

// The record tables of a state, for comparing them one by one.
std::array<RecordTable*, kTables> tables_of(TurnState& t) {
    return {&t.players, &t.colonies, &t.planets, &t.stars, &t.leaders, &t.events, &t.ships};
}

// The original's state after a step as a turn state.
TurnState state_of(const std::vector<std::uint8_t>& image, const std::string& name) {
    const auto parsed = save::parse_save(image, name);
    REQUIRE(parsed.has_value());
    auto state = save::to_turn_state(*parsed, name);
    REQUIRE(state.has_value());
    return std::move(*state);
}

// Writes a step's changed bytes into a table image.
void apply(std::vector<std::uint8_t>& image, const RefStep& step) {
    for (const auto& [off, v] : step.bytes) {
        for (std::size_t k = 0; k < v.size() && off + k < image.size(); ++k) {
            image[off + k] = v[k];
        }
    }
}

// Takes the original's state over: the tables, the counts, the generator and the globals a later step reads.
void take_over(TurnState& ts, TurnState& orig) {
    const auto mine = tables_of(ts);
    const auto theirs = tables_of(orig);
    for (std::size_t t = 0; t < mine.size(); ++t) {
        *mine[t] = *theirs[t];
    }
    ts.num_colonies = orig.num_colonies;
    ts.num_ships = orig.num_ships;
    ts.rng.set_seed(orig.rng.seed());
    ts.interesting = orig.interesting;
    ts.reports_done = orig.reports_done;
    ts.history_index = orig.history_index;
    ts.history_scale = orig.history_scale;
    ts.event_world.last_event = orig.event_world.last_event;
    ts.event_world.delay = orig.event_world.delay;
    ts.event_world.mode = orig.event_world.mode;
    ts.diplomacy.mode = orig.diplomacy.mode;
    ts.council.session = orig.council.session;
    ts.council.winner = orig.council.winner;
    ts.council.next_turn = orig.council.next_turn;
    ts.invaders = orig.invaders;
}

// A record of the turn summary as "empire: bytes". The original leaves old bytes of its stack in the warp beast's
// record: behind its flag, as star and officer when the beast ate no ship, and as the officer's fate when there was
// none (0x100618). They are not compared.
std::string record_text(int empire, const MessageRecord& b) {
    std::ostringstream o;
    o << empire << ":";
    const auto kind = static_cast<MessageKind>(b[0]);
    const bool beast = kind == MessageKind::warp_beast;
    // The routines of five more kinds set their values only, the rest is what the stack held: bytes 2..5 of spy_caught
    // (0x101768), 2..6 of retreat_losses (0xE72EC), 2..4 of artifacts, 2 of the two
    // monster records.
    const std::size_t end = beast                                 ? 8
                            : kind == MessageKind::spy_caught     ? 6
                            : kind == MessageKind::retreat_losses ? 7
                            : kind == MessageKind::artifacts      ? 5
                            : kind == MessageKind::monster_born   ? 3
                            : kind == MessageKind::monster_left   ? 3
                                                                  : b.size();
    const bool no_ship = beast && b[2] == 0xFF && b[3] == 0xFF;
    for (std::size_t i = 0; i < end; ++i) {
        const bool unset = (no_ship && i >= 4 && i <= 6) || (beast && b[5] == 0xFF && i == 6);
        o << " " << (unset ? 0 : static_cast<int>(b[i]));
    }
    return o.str();
}

// The records the original added in a step: "message" and six words, the 18 bytes and the empire in the last one.
std::vector<std::string> recorded_messages(const RefStep& step) {
    std::vector<std::string> out;
    for (const auto& call : step.calls) {
        std::istringstream ls(call);
        std::string name;
        ls >> name;
        if (name != "message") {
            continue;
        }
        std::array<std::uint8_t, kMessageRecordBytes + 6> raw{};
        for (std::size_t w = 0; w < 6; ++w) {
            long long v = 0;
            ls >> v;
            for (std::size_t k = 0; k < 4; ++k) {
                raw[4 * w + k] = static_cast<std::uint8_t>(static_cast<std::uint64_t>(v) >> (8 * k));
            }
        }
        MessageRecord b{};
        std::copy_n(raw.begin(), b.size(), b.begin());
        out.push_back(record_text(static_cast<std::int8_t>(raw[20]), b));
    }
    return out;
}

// The nebula pictures of the reference run, one per line: x y width height and the cells in hex. No file: none.
std::vector<MovementNebula> read_nebulae(const fs::path& path) {
    std::vector<MovementNebula> out;
    std::ifstream in(path);
    MovementNebula n;
    std::string hex;
    while (in >> n.x >> n.y >> n.w >> n.h >> hex) {
        n.cells.clear();
        for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
            n.cells.push_back(static_cast<std::uint8_t>(std::stoi(hex.substr(i, 2), nullptr, 16)));
        }
        out.push_back(n);
    }
    return out;
}

// The differing bytes of all tables as "table record +offset: C++ original" (at most `limit` of them).
std::size_t compare(TurnState& ours, TurnState& orig, std::size_t limit, std::ostringstream& out) {
    std::size_t total = 0;
    const auto a = tables_of(ours);
    const auto b = tables_of(orig);
    for (std::size_t t = 0; t < a.size(); ++t) {
        const auto& x = a[t]->bytes();
        const auto& y = b[t]->bytes();
        const auto rec = static_cast<std::size_t>(a[t]->record_size());
        for (std::size_t i = 0; i < std::min(x.size(), y.size()); ++i) {
            if (x[i] != y[i] && total++ < limit) {
                out << "    " << kTableNames[t] << " " << i / rec << " +0x" << std::hex << i % rec << std::dec
                    << ": C++ " << int(x[i]) << " original " << int(y[i]) << "\n";
            }
        }
    }
    if (ours.num_colonies != orig.num_colonies || ours.num_ships != orig.num_ships) {
        ++total;
        out << "    counts: colonies " << ours.num_colonies << " / " << orig.num_colonies << ", ships "
            << ours.num_ships << " / " << orig.num_ships << "\n";
    }
    if (ours.interesting != orig.interesting) {
        ++total;
        out << "    the per-empire flags differ:";
        for (std::size_t p = 0; p < ours.interesting.size(); ++p) {
            out << " " << int(ours.interesting[p]) << "/" << int(orig.interesting[p]);
        }
        out << "\n";
    }
    const auto invaders = [](const InvaderState& s) {
        std::ostringstream o;
        o << s.pressure << " " << s.offense_points << " " << s.defense_points << " /";
        for (const auto* t : {&s.defense, &s.built, &s.deployed}) {
            for (int k = 0; k < kInvaderDesigns; ++k) {
                o << " " << (*t)[static_cast<std::size_t>(k)];
            }
            o << " /";
        }
        o << " " << static_cast<int>(s.stopped) << " " << s.last_attack;
        return o.str();
    };
    if (invaders(ours.invaders) != invaders(orig.invaders)) {
        ++total;
        out << "    invaders: C++ " << invaders(ours.invaders) << "\n    original: " << invaders(orig.invaders) << "\n";
    }
    return total;
}

}  // namespace

TEST_CASE("turn loop: every step of a turn equals the original's", "[turn][steps][data]") {
    const std::string dir = env_value("OPENMOO2_TURN_STEPS");
    if (dir.empty()) {
        SKIP("OPENMOO2_TURN_STEPS is not set");
    }
    const std::string only = env_value("OPENMOO2_TURN_STEPS_ONLY");
    const bool verbose = !env_value("OPENMOO2_TURN_STEPS_VERBOSE").empty();
    const bool list = !env_value("OPENMOO2_TURN_STEPS_LIST").empty();
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    std::vector<fs::path> cases;
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.path().extension() == ".steps" && e.path().stem().string().find(only) != std::string::npos) {
            cases.push_back(e.path());
        }
    }
    std::sort(cases.begin(), cases.end());
    REQUIRE_FALSE(cases.empty());

    int equal_turns = 0;
    std::size_t compared_records = 0;
    std::map<int, int> step_runs;
    std::map<int, int> step_differs;
    for (const auto& path : cases) {
        const std::string name = path.stem().string();
        const Reference ref = read_reference(path);
        std::ifstream in(fs::path(dir) / (name + ".GAM"), std::ios::binary);
        std::vector<std::uint8_t> image;
        for (std::istreambuf_iterator<char> it(in), end; it != end; ++it) {
            image.push_back(static_cast<std::uint8_t>(*it));
        }
        apply(image, ref.init);
        TurnState ts = state_of(image, name);
        ts.movement_shell.nebulae = read_nebulae(fs::path(dir) / (name + ".neb"));
        // The program's texts are neutral strings in the reference run (docstring of the tool).
        for (int k = 0; k < 6; ++k) {
            std::string n;
            for (int i = 0; i < 3 + k; ++i) {
                n.push_back(static_cast<char>(97 + (k * 3 + i) % 26));
            }
            ts.hull_names.push_back(n);
        }
        ts.colony_ship_name = "colony";
        ts.transport_name = "transport";
        ts.scout_name = "scout";
        ts.outpost_ship_name = "outpost";
        ts.invader_names = {"size0", "size1", "size2", "size3", "size4"};
        // the text pointers 0x18A66C..0x18A67C
        ts.monster_names = {"t66c", "t670", "t674", "t678", "t67c"};
        for (int k = 0; k < 14 * 48; ++k) {
            ts.ship_names.push_back("n" + std::to_string(k));
        }
        ts.ship_name_format = "%s %d";
        ts.ship_name_format_short = "%s%d";
        std::vector<int> wrong;
        TurnHooks hooks;
        // As the reference run: its "council_vote ROW" and "council_answer ROW", else abstains and refuses a ruling.
        CouncilPlan plan = kCouncilNobody;
        for (const auto& [number, step] : ref.steps) {
            for (const auto& call : step.calls) {
                std::istringstream ls(call);
                std::string word;
                int row = 0;
                if (ls >> word >> row && word.starts_with("council_")) {
                    (word == "council_vote" ? plan.vote : plan.answer) = row;
                }
            }
        }
        hooks.council_vote = [&plan](const CouncilState&, const CouncilRules&) { return plan; };
        // The leader's scene before a planned attack: "sneak_attack_popup WORDINGS ATTACKER MESSAGE"; older references
        // have only its name, the original drew nothing there.
        std::deque<std::array<int, 3>> speeches;
        for (const auto& [number, step] : ref.steps) {
            for (const auto& call : step.calls) {
                if (std::istringstream ls(call); call.starts_with("sneak_attack_popup")) {
                    std::string word;
                    std::array<int, 3> v{0, -1, -1};
                    ls >> word >> v[0] >> v[1] >> v[2];
                    speeches.push_back(v);
                }
            }
        }
        const std::size_t recorded_speeches = speeches.size();
        std::size_t heard = 0;
        hooks.battle_speech = [&](TurnState&, EconomyState&, int attacker, int /*defender*/, int message) {
            ++heard;
            if (speeches.empty()) {
                return 0;
            }
            const auto want = speeches.front();
            speeches.pop_front();
            CHECK((want[1] == -1 || (want[1] == attacker && want[2] == message)));
            return want[0];
        };
        for (int k = 1; k <= kTurnStepCount; ++k) {  // a reference of a few steps only: the others do nothing
            if (ref.steps.find(k) == ref.steps.end()) {
                hooks.replace[static_cast<std::size_t>(k)] = [](TurnState&) {};
            }
        }
        hooks.after_step = [&](TurnState& s, const StepRun& run) {
            const auto it = ref.steps.find(run.step);
            if (it == ref.steps.end()) {
                return;
            }
            const RefStep& want = it->second;
            apply(image, want);
            TurnState orig = state_of(image, name);
            std::vector<std::uint32_t> got;
            for (std::size_t k = run.first_draw; k < s.draws.size(); ++k) {
                got.push_back(s.draws[k].n);
            }
            std::ostringstream out;
            const std::size_t diff = compare(s, orig, verbose ? 100000 : 8, out);
            ++step_runs[run.step];
            std::vector<std::string> records;
            for (const auto& e : s.effects) {
                if (const auto m = message_of(e); m && e.step == run.step) {
                    records.push_back(record_text(m->first, message_bytes(m->second)));
                }
            }
            const std::vector<std::string> original_records = recorded_messages(want);
            compared_records += original_records.size();
            const bool same_records = records == original_records;
            if (!same_records) {
                out << "    summary records: C++ " << records.size() << ", original " << original_records.size()
                    << "\n";
                for (std::size_t i = 0; i < std::max(records.size(), original_records.size()); ++i) {
                    const std::string a = i < records.size() ? records[i] : "-";
                    const std::string b = i < original_records.size() ? original_records[i] : "-";
                    if (a != b) {
                        out << "      " << a << "   original " << b << "\n";
                    }
                }
            }
            if (!same_records || diff != 0 || got != want.draws || s.rng.seed() != want.state) {
                ++step_differs[run.step];
                wrong.push_back(run.step);
                std::size_t first = 0;
                while (first < got.size() && first < want.draws.size() && got[first] == want.draws[first]) {
                    ++first;
                }
                std::cout << name << " step " << run.step << " " << run.label << ": draws " << got.size() << "/"
                          << want.draws.size();
                if (got != want.draws) {
                    std::cout << " (first difference at " << first << ": C++ "
                              << (first < got.size() ? static_cast<long>(got[first]) : -1L) << " original "
                              << (first < want.draws.size() ? static_cast<long>(want.draws[first]) : -1L) << ")";
                }
                std::cout << ", bytes " << diff << "\n" << out.str();
                if (list) {
                    for (const auto& c : want.calls) {
                        std::cout << "    original call " << c << "\n";
                    }
                    for (const auto& e : s.effects) {
                        if (e.step == run.step) {
                            std::cout << "    effect " << e.source;
                            for (const auto v : e.v) {
                                std::cout << " " << v;
                            }
                            std::cout << "\n";
                        }
                    }
                    for (const auto& note : s.notes) {
                        std::cout << "    note " << note << "\n";
                    }
                }
            }
            take_over(s, orig);
        };
        const TurnReport rep = run_turn(ts, *rules, hooks);
        CHECK(heard == recorded_speeches);
        const bool same = rep.ok && ref.complete && wrong.empty();
        equal_turns += same ? 1 : 0;
        std::cout << "turn " << name << ": " << (same ? "EQUAL" : "differs in steps");
        for (const int s : wrong) {
            std::cout << " " << s;
        }
        std::cout << (ref.complete ? "" : " (the reference is incomplete)") << (rep.ok ? "" : ", " + rep.error) << "\n";
        CHECK(same);
    }
    std::cout << "turns with every step equal: " << equal_turns << " of " << cases.size() << "\n";
    std::cout << "summary records compared: " << compared_records << "\n";
    for (const auto& [step, n] : step_differs) {
        std::cout << "  step " << step << ": differs in " << n << " of " << step_runs[step] << "\n";
    }
}
