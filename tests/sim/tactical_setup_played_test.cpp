// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated test of the set-up and the end of a tactical battle on the campaign tables (issue #187 part 5,
// docs/re/tactical-ai.md section 13): the cases of original/tools/oracle/tactical_setup_ref.py hold a save, the fight,
// the battle state the original's combat routine built at its round loop, the state at the end of the loop and the save
// after the routine (the original's whole routine with AUTO for both sides, run in the routine oracle). The C++ turn
// entry run_tactical_battle must build the same state, play the same battle and leave the same tables. Runs only when
// OPENMOO2_TACTICAL_SETUP_CASES names a folder of cases (the player's data: never in the repository).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/turn_state.hpp"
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

// One recorded battle set-up: the fight, the viewer, the settings and what the original made of it.
struct SetupCase {
    BattleFight fight;
    int viewer = 0;
    std::array<int, 6> settings{};
    bool ended = false;  // the original's battle ended within the oracle's budget (there is an after-save)
    int result = 0;
    int shortcut = 0;
    std::vector<std::uint32_t> round_rng;  // the random state at the head of rounds 2, 3, ...
    std::string setup;
    std::string end;
};

// Parses one case file.
SetupCase read_case(const fs::path& path) {
    SetupCase c;
    std::ifstream in(path);
    std::string line;
    std::string* text = nullptr;
    while (std::getline(in, line)) {
        if (line == "=== setup") {
            text = &c.setup;
            continue;
        }
        if (line == "=== end") {
            text = &c.end;
            continue;
        }
        if (text != nullptr) {
            *text += line + "\n";
            continue;
        }
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "fight") {
            ls >> c.fight.attacker >> c.fight.defender >> c.fight.star >> c.fight.colony >> c.fight.ai_retreat;
        } else if (key == "fa" || key == "fd") {
            int n = 0;
            ls >> n;
            auto& v = key == "fa" ? c.fight.fa : c.fight.fd;
            for (int k = 0; k < n; ++k) {
                int s = 0;
                ls >> s;
                v.push_back(s);
            }
        } else if (key == "viewer") {
            ls >> c.viewer;
        } else if (key == "settings") {
            for (int& v : c.settings) {
                ls >> v;
            }
        } else if (key == "result") {
            std::string r;
            ls >> r;
            c.ended = r != "none";
            c.result = c.ended ? std::stoi(r) : 0;
        } else if (key == "shortcut") {
            ls >> c.shortcut;
        } else if (key == "round_rng") {
            int k = 0;
            std::string hex;
            ls >> k >> hex;
            c.round_rng.push_back(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
        }
    }
    return c;
}

// The words the set-up does not write keep what earlier battles left in the original's memory; the record names of
// the orbital bases are texts of the original's executable (a screen hook here). They are taken from the original's
// state before comparing.
void take_unwritten(TacticalState& got, const TacticalState& want) {
    for (int TacticalState::* f :
         {&TacticalState::current, &TacticalState::turn_ptr, &TacticalState::fleet_aim, &TacticalState::side_auto,
          &TacticalState::move_c2, &TacticalState::boarding, &TacticalState::taken, &TacticalState::refresh,
          &TacticalState::order_snap, &TacticalState::bio_flag, &TacticalState::bio_count, &TacticalState::bomb_flag,
          // the oracle sets both AUTO words at the loop head; a battle decided before its first round keeps 0 here
          &TacticalState::auto_attacker, &TacticalState::auto_defender}) {
        got.*f = want.*f;
    }
    got.grid = want.grid;
    got.turn_list = want.turn_list;
    got.end_flags = want.end_flags;
    const int att = got.combat.attacker_player;
    const int def = got.combat.defender_player;
    for (std::size_t k = 0; k < got.combat.ordnance.size(); ++k) {
        if (static_cast<int>(k) != (att & 15) && static_cast<int>(k) != (def & 15)) {
            got.combat.ordnance[k] = want.combat.ordnance[k];
        }
    }
    for (std::size_t k = 0; k < got.combat.fighter_beam_weapon.size(); ++k) {
        if (static_cast<int>(k) != att && static_cast<int>(k) != def) {
            got.combat.fighter_beam_weapon[k] = want.combat.fighter_beam_weapon[k];
            got.combat.fighter_bomb_weapon[k] = want.combat.fighter_bomb_weapon[k];
        }
    }
    // the cases keep only the campaign ships, colonies and planets of the battle (the end compares the whole tables)
    for (auto [g, w] : {std::pair<RecordTable*, const RecordTable*>{&got.combat.ship_tab, &want.combat.ship_tab},
                        {&got.combat.colony_tab, &want.combat.colony_tab},
                        {&got.planets, &want.planets}}) {
        for (int i = 0; i < std::min(g->count(), w->count()); ++i) {
            const auto rec = w->record(i);
            if (std::all_of(rec.begin(), rec.end(), [](std::uint8_t b) { return b == 0; })) {
                for (int k = 0; k < g->record_size(); ++k) {
                    g->w8(i, k, 0);
                }
            }
        }
    }
    const int n = std::min(got.combat.ships.count(), want.combat.ships.count());
    for (int i = 0; i < n; ++i) {
        for (int k = 0xC6; k < 0xCA; ++k) {  // the ship picture pointer of the screen
            got.combat.ships.w8(i, k, want.combat.ships.u8(i, k));
        }
    }
    for (int i = 0; i < n; ++i) {
        if (got.combat.ships.i16(i, 0x1E) == -1) {
            for (int k = 0; k < 0x1E; ++k) {
                got.combat.ships.w8(i, k, want.combat.ships.u8(i, k));
            }
        }
    }
}

constexpr int kTables = 6;
const char* const kTableNames[kTables] = {"players", "colonies", "planets", "stars", "leaders", "ships"};

std::size_t compare_tables(const std::string& name, const TurnState& ours, const TurnState& orig) {
    const std::array<const RecordTable*, kTables> a = {&ours.players, &ours.colonies, &ours.planets,
                                                       &ours.stars,   &ours.leaders,  &ours.ships};
    const std::array<const RecordTable*, kTables> b = {&orig.players, &orig.colonies, &orig.planets,
                                                       &orig.stars,   &orig.leaders,  &orig.ships};
    std::size_t total = 0;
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

TEST_CASE("tactical set-up and end equal the original's combat routine on the oracle cases", "[tactical][data]") {
    const std::string dir = env_value("OPENMOO2_TACTICAL_SETUP_CASES");
    if (dir.empty()) {
        SKIP("OPENMOO2_TACTICAL_SETUP_CASES is not set");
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
    const std::string dump = env_value("OPENMOO2_TACTICAL_SETUP_DUMP");
    const std::string only = env_value("OPENMOO2_TACTICAL_SETUP_ONLY");  // a part of the case names to run
    const bool play_all = !env_value("OPENMOO2_TACTICAL_SETUP_PLAY_ALL").empty();
    // The same with the switch for ships without a drive: no empire has one in these battles, but the guards have none.
    const bool with_switch = GENERATE(false, true);
    CAPTURE(with_switch);
    int guards = 0;
    int setups = 0;
    int setups_equal = 0;
    int ends = 0;
    int ends_equal = 0;
    int unsupported = 0;
    for (const auto& path : cases) {
        const std::string name = path.stem().string();
        if (!only.empty() && name.find(only) == std::string::npos) {
            continue;
        }
        const SetupCase sc = read_case(path);
        if (play_all) {
            std::cout << name << " ..." << std::endl;  // NOLINT(performance-avoid-endl): shows a battle that hangs
        }
        auto before = save::read_save_file(fs::path(dir) / (name + ".GAM"));
        REQUIRE(before.has_value());
        save::apply_load_fixups(*before);  // the original loaded the file
        auto loaded = save::to_turn_state(*before, name);
        REQUIRE(loaded.has_value());
        TurnState ts = std::move(*loaded);
        ts.current_player = sc.viewer;
        ts.tactical_options.fast_without_drive = with_switch;
        guards += layout_of(ts.players).from_guardian(sc.fight.defender) ? 1 : 0;
        ts.tactical_settings = {sc.settings[0], sc.settings[1], sc.settings[2],
                                sc.settings[3], sc.settings[4], sc.settings[5]};
        auto want_setup = parse_tactical_state(sc.setup);
        auto want_end = parse_tactical_state(sc.end);
        if (want_setup) {
            ts.effect_pictures = want_setup->pictures;
            ts.tactical_side_modes = want_setup->state.side_mode;  // left over from the battle before
            ts.tactical_fighter_beam = want_setup->state.combat.fighter_beam_weapon;
            ts.tactical_fighter_bomb = want_setup->state.combat.fighter_bomb_weapon;
        }
        std::string setup_diff = "no set-up";
        int first_round = 0;
        std::string end_diff;
        TurnHooks hooks;
        hooks.tactical_probe = [&](TurnState&, const TacticalSetup& s, int phase) {
            if (phase == 0 && want_setup) {
                TacticalState got = s.state;
                take_unwritten(got, want_setup->state);
                setup_diff = compare_tactical_states(got, want_setup->state);
                if (!setup_diff.empty() && !dump.empty()) {  // both states as text, to diff them by hand
                    std::ofstream(fs::path(dump) / (name + ".got.txt")) << format_tactical_state(got);
                    std::ofstream(fs::path(dump) / (name + ".want.txt")) << format_tactical_state(want_setup->state);
                }
                if (setup_diff.empty() && !sc.round_rng.empty()) {
                    // the first round whose random state differs (a hint where a played battle leaves the original)
                    TacticalState copy = s.state;
                    TacticalBattle b(copy, rules->combat, rules->tactical, ts.effect_pictures, ts.tactical_options);
                    copy.auto_attacker = 1;
                    copy.auto_defender = 1;
                    std::vector<Draw> draws;
                    copy.combat.rng.set_log(&draws);
                    for (std::size_t k = 0; k < sc.round_rng.size(); ++k) {
                        draws.clear();
                        (void)b.play_round();
                        if (copy.combat.rng.seed() != sc.round_rng[k]) {
                            first_round = static_cast<int>(k) + 1;
                            if (play_all) {
                                std::cout << name << ": the draws of round " << first_round << ":";
                                for (const Draw& d : draws) {
                                    std::cout << " " << d.n;
                                }
                                std::cout << "\n";
                            }
                            break;
                        }
                    }
                    copy.combat.rng.set_log(nullptr);
                }
                // the battles the original did not end in the oracle are compared up to here
                return sc.ended || play_all;
            }
            if (phase == 1 && want_end) {
                TacticalState got = s.state;
                take_unwritten(got, want_end->state);
                end_diff = compare_tactical_states(got, want_end->state);
            }
            return true;
        };
        std::string why;
        const auto result = run_tactical_battle(ts, *rules, hooks, sc.fight, &why);
        if (!sc.setup.empty()) {
            ++setups;
            setups_equal += setup_diff.empty() ? 1 : 0;
            if (!setup_diff.empty()) {
                std::cout << name << ": set-up differs: " << setup_diff << "\n";
            }
        }
        if (!sc.ended) {
            if (play_all) {
                std::cout << name << ": the original's battle did not end in the oracle; C++: "
                          << (result ? std::to_string(*result) : "not played: " + why) << "\n";
            }
            continue;
        }
        if (!result) {
            ++unsupported;
            std::cout << name << ": not played: " << why << "\n";
            continue;
        }
        if (!sc.ended) {
            continue;
        }
        ++ends;
        const auto after = save::read_save_file(fs::path(dir) / (name + ".after.GAM"));
        REQUIRE(after.has_value());
        auto wanted = save::to_turn_state(*after, name + ".after");
        REQUIRE(wanted.has_value());
        const std::size_t diff = compare_tables(name, ts, *wanted);
        const bool counters = ts.invaders == wanted->invaders;
        const bool same =
            diff == 0 && counters && *result == sc.result && end_diff.empty() && ts.rng.seed() == wanted->rng.seed();
        ends_equal += same ? 1 : 0;
        if (!same) {
            std::cout << name << ": end differs: result " << *result << " want " << sc.result << ", " << diff
                      << " table bytes, " << (counters ? "" : "the invader counters, ") << "loop end "
                      << (end_diff.empty() ? "equal" : end_diff) << ", first round apart " << first_round << "\n";
        }
    }
    std::cout << "tactical set-up cases" << (with_switch ? " with the switch" : "") << ", " << guards
              << " against guards or monsters: " << setups_equal << "/" << setups << " set-ups equal, " << ends_equal
              << "/" << ends << " ends equal, " << unsupported << " not played (fall back to the auto-resolve)\n";
    CHECK(setups_equal == setups);
    CHECK(ends_equal == ends);
}
