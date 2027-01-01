// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A game with one wrong byte in a record is refused when it is loaded, or it can be played: the turn never reads or
// writes outside a table and always ends (#1561). links_fuzz.cpp asks the same of the reader alone. Made-up games, no
// game data. The short test takes a sample of the bytes; the hidden one (Unix only, best with the sanitizers) takes
// every byte of the records of a star, planet, colony, ship, leader and empire in use, each case in a process of its
// own, and names every fault once:
//     openmoo2_tests "[.damaged-turns]"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#ifdef __unix__
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <thread>
#endif

#include "../new_game_input.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"
#include "wide_game.hpp"

using namespace openmoo2;

namespace {

// The rules of a turn, battles included; `fixes` = with what the Remake recommends.
sim::TurnRules all_rules(bool fixes) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = sim::TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    if (fixes) {
        const auto ids =
            sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
        sim::apply_rule_fixes(*rules, ids);
    }
    return *rules;
}

// A game to damage: its image in memory, the shape of the image and the rules it is played by.
struct Game {
    std::string name;
    save::Bytes image;
    save::SaveLayout layout;
    sim::TurnRules rules;
};

// Every empire knows every other and is at war with it.
void all_at_war(sim::TurnState& s) {
    constexpr int kContact = 0x584, kTreaty = 0x627, kWar = 5;
    for (int p = 0; p < s.num_players; ++p) {
        for (int q = 0; q < s.num_players; ++q) {
            if (p != q) {
                s.players.w8_of(p, kContact, q, 1);
                s.players.w8_of(p, kTreaty, q, kWar);
            }
        }
    }
}

// Hires the first free leaders, half for ships and half for stars, so that their records are in use.
void hire_leaders(sim::TurnState& s) {
    constexpr int kIsColonial = 0x23, kPost = 0x35, kStatus = 0x39, kEmpire = 0x3A, kOfficer = 0x74, kOwner = 0x63;
    constexpr int kGovernors = 0x42;
    int leader = 0;
    for (int e = 0; e < s.num_players; ++e) {
        for (int i = 0; i < s.num_ships; ++i) {
            if (s.ships.i8(i, kOwner) == e && s.ships.u8(i, 0x64) == 0 && s.ships.i16(i, kOfficer) == -1) {
                s.leaders.w8(leader, kIsColonial, 0);
                s.leaders.w16(leader, kPost, i);
                s.leaders.w8(leader, kStatus, 0);
                s.leaders.w8(leader, kEmpire, e);
                s.ships.w16(i, kOfficer, leader);
                ++leader;
                break;
            }
        }
        for (int c = 0; c < s.num_colonies; ++c) {
            const int star = s.planets.u8(s.colonies.i16(c, 2), 2);
            if (s.colonies.i8(c, 0) == e && s.stars.u8_of(star, kGovernors, e) == 0xFF) {
                s.leaders.w8(leader, kIsColonial, 1);
                s.leaders.w16(leader, kPost, star);
                s.leaders.w8(leader, kStatus, 0);
                s.leaders.w8(leader, kEmpire, e);
                s.stars.w8_of(star, kGovernors, e, leader);
                ++leader;
                break;
            }
        }
    }
}

// `game` after so many turns of war without a human.
Game played(std::string name, save::SaveFile game, int turns, bool fixes) {
    constexpr std::size_t kControl = 0x28;
    game.players[0].raw[kControl] = 0;
    sim::TurnRules rules = all_rules(fixes);
    auto state = save::to_turn_state(game, name);
    REQUIRE(state.has_value());
    for (int turn = 0; turn < turns; ++turn) {
        if (turn % 10 == 9) {
            all_at_war(*state);
        }
        const sim::TurnReport report = sim::run_turn(*state, rules);
        INFO(name << ", turn " << turn << ": " << report.error);
        REQUIRE(report.ok);
        state->effects.clear();
    }
    hire_leaders(*state);
    REQUIRE_FALSE(save::apply_turn_state(game, *state, name).has_value());
    REQUIRE_FALSE(save::broken_link(game).has_value());
    const auto image = save::serialize_save(game, name);
    REQUIRE(image.has_value());
    return {.name = std::move(name), .image = *image, .layout = save::SaveLayout::of(game), .rules = std::move(rules)};
}

// The game of the original's size, with the empires' records of that size.
Game eight(int turns, bool fixes) {
    auto game = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
    REQUIRE(game.has_value());
    return played(fixes ? "five empires, fixes" : "five empires", std::move(*game), turns, fixes);
}

// The same for a game of 13 empires, whose records are longer.
Game thirteen(int turns) {
    const auto game = save::build_new_game_save(test::make_input(8, 3, 1, 0x2468ACE0), "test");
    REQUIRE(game.has_value());
    return played("thirteen empires", test::many_empires(*game), turns, true);
}

// Bytes of the image and the values they get.
struct Damage {
    std::vector<std::pair<std::size_t, std::uint8_t>> bytes{};
    std::string place{};
};

// Every byte of the header, of `each` records in use of every table and of what follows the tables, with the values
// that mean "none", the ends of a signed byte, and the numbers right behind the last star and the last empire; two
// bytes together as the largest and the smallest number of 16 bits; and `drawn` times per record three such changes at
// once, which no check of a single number sees.
std::vector<Damage> damages(const Game& game, std::size_t each, std::size_t drawn = 0) {
    const auto read = save::parse_save(game.image, "damages", game.layout);
    REQUIRE(read.has_value());
    const save::SaveFile& s = *read;
    std::vector<Damage> out;
    std::array<std::uint8_t, 7> values{0xFF,
                                       0x7F,
                                       0x80,
                                       static_cast<std::uint8_t>(s.star_count),
                                       static_cast<std::uint8_t>(s.star_count + 1),
                                       static_cast<std::uint8_t>(s.player_count),
                                       static_cast<std::uint8_t>(s.player_count + 1)};
    std::ranges::sort(values);
    std::uint32_t seed = 1488;
    const auto random = [&seed](std::size_t n) {
        seed = seed * 1664525U + 1013904223U;
        return static_cast<std::size_t>(seed >> 8) % n;
    };
    const auto add = [&](const char* table, std::size_t first, std::size_t size, std::size_t count, auto&& in_use) {
        std::size_t taken = 0;
        for (std::size_t k = 0; k < count && taken < each; ++k) {
            if (!in_use(k)) {
                continue;
            }
            ++taken;
            for (std::size_t o = 0; o < size; ++o) {
                const std::size_t at = first + k * size + o;
                for (std::size_t v = 0; v < values.size(); ++v) {
                    if (values[v] != game.image[at] && (v == 0 || values[v] != values[v - 1])) {
                        out.push_back({.bytes = {{at, values[v]}},
                                       .place = std::string{table} + " " + std::to_string(k) + " +" +
                                                std::to_string(o) + " = " + std::to_string(values[v])});
                    }
                }
                for (const int word : {0x7FFF, 0x8000, 0xFFFF}) {
                    if (o + 1 < size) {
                        out.push_back({.bytes = {{at, static_cast<std::uint8_t>(word & 0xFF)},
                                                 {at + 1, static_cast<std::uint8_t>(word >> 8)}},
                                       .place = std::string{table} + " " + std::to_string(k) + " +" +
                                                std::to_string(o) + " = " + std::to_string(word)});
                    }
                }
            }
            for (std::size_t n = 0; n < drawn; ++n) {
                Damage d{.bytes = {}, .place = std::string{table} + " " + std::to_string(k)};
                for (int change = 0; change < 3; ++change) {
                    const std::size_t o = random(size - 1);
                    const std::uint8_t value = values[random(values.size())];
                    d.bytes.emplace_back(first + k * size + o, value);
                    if (random(2) == 0) {
                        d.bytes.emplace_back(first + k * size + o + 1, value);
                    }
                    d.place += " +" + std::to_string(o) + " = " + std::to_string(value);
                }
                out.push_back(std::move(d));
            }
        }
    };
    const save::SaveLayout& l = game.layout;
    constexpr std::size_t kLeader = 0x3B, kLeaders = 67, kLeaderStatus = 0x39;
    const std::size_t stars = l.star_offset(), players = l.at(save::kPlayerOffset);
    const auto always = [](std::size_t) { return true; };
    add("header", 0, save::kHeaderSize, 1, always);
    add("rest", l.tail_offset(), game.image.size() - l.tail_offset(), 1, always);  // events, messages, marks
    add("star", stars, l.star_size(), s.star_count, [&](std::size_t k) {
        return std::ranges::any_of(
            s.stars[k].orbit, [&](std::uint16_t p) { return p < s.planets.size() && s.planets[p].colony != 0xFFFF; });
    });
    add("planet", l.at(save::kPlanetOffset), save::kPlanetSize, s.planet_count,
        [&](std::size_t k) { return s.planets[k].colony != 0xFFFF; });
    add("colony", save::kColonyOffset, l.colony_size(), s.header.colony_slot_high_water,
        [&](std::size_t k) { return s.colonies[k].used() && s.colonies[k].population > 0; });
    add("ship", l.at(save::kShipOffset), save::kShipSize, s.ship_count,
        [&](std::size_t k) { return s.ships[k].used(); });
    add("leader", l.star_gap_offset(), kLeader, kLeaders,
        [&](std::size_t k) { return s.star_gap[k * kLeader + kLeaderStatus] == 0; });
    add("empire", players, l.player_size(), s.player_count, [](std::size_t k) { return k > 0; });
    return out;
}

// Loads the damaged game as the program does and plays it on. Returns whether it was let in. With `strays` the colonies
// afterwards that belong to no empire of the game are counted there; `stopped` gets the reason of a turn that did not
// run.
bool load_and_play(const Game& game, const Damage& damage, int turns, int* strays = nullptr,
                   std::string* stopped = nullptr) {
    save::Bytes image = game.image;
    for (const auto& [at, value] : damage.bytes) {
        image[at] = value;
    }
    auto read = save::parse_save(image, "damaged", game.layout);
    if (!read) {
        return false;
    }
    (void)save::take_up_offers(*read);
    (void)save::take_surplus_away(*read);
    (void)save::mend_kinds(*read);
    (void)save::mend_links(*read, false);
    if (save::broken_link(*read).has_value() || !save::to_game_state(*read, "damaged").has_value()) {
        return false;
    }
    auto state = save::to_turn_state(*read, "damaged");
    if (!state) {
        return false;
    }
    for (int turn = 0; turn < turns; ++turn) {
        if (const sim::TurnReport report = sim::run_turn(*state, game.rules); !report.ok) {
            if (stopped != nullptr) {
                *stopped = report.error;
            }
            break;  // the program tells the reason, and the game stays as it was
        }
    }
    for (int c = 0; strays != nullptr && c < state->num_colonies; ++c) {
        const int owner = state->colonies.i8(c, 0);  // -1: a free record
        *strays += owner < -1 || owner >= state->num_players ? 1 : 0;
    }
    if (!save::apply_turn_state(*read, *state, "damaged").has_value()) {
        (void)save::to_game_state(*read, "damaged");
    }
    return true;
}

}  // namespace

TEST_CASE("damaged turns: a game with one wrong byte is refused or played on (#1561)", "[save][turn][links]") {
    constexpr std::size_t kSample = 140;
    for (const Game& game : {eight(25, false), eight(25, true)}) {
        const std::vector<Damage> all = damages(game, 1);
        std::size_t played = 0;
        for (std::size_t n = game.name.size(); n < all.size(); n += all.size() / kSample) {
            INFO(game.name << ": " << all[n].place);
            played += load_and_play(game, all[n], 1) ? std::size_t{1} : std::size_t{0};
        }
        CHECK(played > kSample / 2);
        // What it once ended at: an empire that gives itself up to number 128.
        constexpr std::size_t kMaster = 0xE72;
        const std::size_t second = game.layout.at(save::kPlayerOffset) + game.layout.player_size();
        int strays = 0;
        CHECK(
            load_and_play(game, {.bytes = {{second + kMaster, std::uint8_t{128}}}, .place = "its master"}, 1, &strays));
        CHECK(strays == 0);
    }
    // And stars that go to empire 13 of 13, the first number behind the last.
    const Game wide = thirteen(0);
    const auto read = save::parse_save(wide.image, "wide", wide.layout);
    REQUIRE(read.has_value());
    constexpr std::size_t kClaims = 0x67;
    Damage claims{.bytes = {}, .place = "the claims of empire 1"};
    for (std::size_t s = 0; s < read->star_count; ++s) {
        claims.bytes.emplace_back(wide.layout.star_offset() + s * wide.layout.star_size() + kClaims + 1,
                                  std::uint8_t{13});
    }
    int strays = 0;
    CHECK(load_and_play(wide, claims, 1, &strays));
    CHECK(strays == 0);
}

// What the rules know of a race: its number, its colour, the character of its computer player and its 31 picks, in use
// and chosen anew. Only the government has to be one there is; whatever else stands there, the turn runs.
TEST_CASE("damaged turns: no value of a race that is let in keeps a turn from running (#2880)", "[save][turn][links]") {
    constexpr std::size_t kGovernment = 0x89F, kPicks = 31;
    std::vector<std::size_t> places{0x25, 0x26, 0x27, 0x205, 0x206};
    for (std::size_t k = 0; k < 2 * kPicks; ++k) {
        places.push_back(kGovernment + k);
    }
    const Game game = eight(12, true);
    const std::size_t second = game.layout.at(save::kPlayerOffset) + game.layout.player_size();
    for (const std::size_t place : places) {
        for (const int value : {8, 14, 127, 128, 255}) {
            INFO("byte " << place << " = " << value);
            const Damage damage{.bytes = {{second + place, static_cast<std::uint8_t>(value)}}, .place = "a race"};
            std::string stopped;
            CHECK(load_and_play(game, damage, 2, nullptr, &stopped) == (place != kGovernment));
            CHECK(stopped.empty());
        }
    }
}

// The player's own games in the folder OPENMOO2_DAMAGED_GAMES (never part of the repository), without one the made-up
// ones; all of them in this one process: what stands in last.txt there is what the program ended at, if it did.
TEST_CASE("damaged turns: games that were played", "[.damaged-games]") {
    const std::string dir = content::environment_variable("OPENMOO2_DAMAGED_GAMES");
    if (dir.empty()) {
        SKIP("OPENMOO2_DAMAGED_GAMES is not set");
    }
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".txt") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    std::vector<Game> games;
    for (const auto& file : files) {
        const auto read = save::read_save_file(file);
        REQUIRE(read.has_value());
        const auto image = save::serialize_save(*read, "game");
        REQUIRE(image.has_value());
        games.push_back({.name = file.filename().string(),
                         .image = *image,
                         .layout = save::SaveLayout::of(*read),
                         .rules = all_rules(true)});
    }
    if (games.empty()) {
        games = {eight(60, false), eight(60, true), thirteen(30)};
    }
    for (const Game& game : games) {
        const std::vector<Damage> all = damages(game, 1, 1000);
        std::size_t let_in = 0;
        for (const Damage& d : all) {
            std::ofstream(std::filesystem::path(dir) / "last.txt") << game.name << ", " << d.place << "\n";
            let_in += load_and_play(game, d, 1) ? std::size_t{1} : std::size_t{0};
        }
        std::cout << game.name << ": " << all.size() << " cases, " << let_in << " played a turn\n";
    }
}

#ifdef __unix__
namespace {

// The line of a report that says what went wrong, and the first place in our own sources below it.
std::string fault_of(const std::filesystem::path& file, int status) {
    std::ifstream in(file);
    std::string line, what, where;
    while (std::getline(in, line)) {
        if (what.empty() &&
            (line.find("runtime error:") != std::string::npos || line.find("Assertion") != std::string::npos ||
             line.find("terminate called") != std::string::npos ||
             line.find("ERROR: AddressSanitizer") != std::string::npos)) {
            what = line;
        }
        if (line.find("    #") != std::string::npos && line.find("/src/sim/src/") != std::string::npos &&
            std::ranges::count(where, '\n') < 3) {
            where += "\n        " + line.substr(line.rfind("/src/") + 1);
        } else if (line.find("    #") != std::string::npos && line.find("/src/save/src/") != std::string::npos &&
                   std::ranges::count(where, '\n') < 3) {
            where += "\n        " + line.substr(line.rfind("/src/") + 1);
        }
    }
    if (what.empty()) {
        what = WIFSIGNALED(status) && WTERMSIG(status) == SIGALRM ? "does not end" : "status " + std::to_string(status);
    }
    // Numbers of a process and addresses differ from run to run.
    if (const auto at = what.find("==ERROR: "); at != std::string::npos) {
        what = what.substr(at + 2, what.find(" on ") - at - 2);
    }
    return what + where;
}

}  // namespace

TEST_CASE("damaged turns: every byte of the records in use", "[.damaged-turns]") {
    constexpr unsigned kLongest = 120;  // seconds of a case; a turn takes less than one
    constexpr int kTurns = 2;
    constexpr std::size_t kStep = 1;                          // 1 = every case
    constexpr int kRefused = 40, kPlayed = 41, kNoFile = 42;  // the sanitizers end a process with 1
    const unsigned jobs = std::max(2U, std::thread::hardware_concurrency()) - 1;
    const auto dir = std::filesystem::temp_directory_path() / ("openmoo2-damaged-" + std::to_string(getpid()));
    std::filesystem::create_directories(dir);
    struct Fault {
        std::size_t times = 0;
        std::vector<std::string> places{};
    };
    std::map<std::string, Fault> faults;
    for (const Game& game : {eight(60, false), eight(60, true), thirteen(30)}) {
        const std::vector<Damage> all = damages(game, 1, 2000);
        std::map<pid_t, std::size_t> running;
        std::size_t let_in = 0;
        const auto begin = std::chrono::steady_clock::now();
        const auto collect = [&] {
            int status = 0;
            const pid_t done = wait(&status);
            const auto it = running.find(done);
            if (it == running.end()) {
                return;
            }
            const auto file = dir / std::to_string(it->second);
            const bool good = WIFEXITED(status) && (WEXITSTATUS(status) == kRefused || WEXITSTATUS(status) == kPlayed);
            let_in += WIFEXITED(status) && WEXITSTATUS(status) == kPlayed ? std::size_t{1} : std::size_t{0};
            if (!good) {
                Fault& f = faults[fault_of(file, status)];
                ++f.times;
                if (f.places.size() < 4) {
                    f.places.push_back(game.name + ", " + all[it->second].place);
                }
            }
            std::filesystem::remove(file);
            running.erase(it);
        };
        for (std::size_t n = 0; n < all.size(); n += kStep) {
            while (running.size() >= jobs) {
                collect();
            }
            std::cout.flush();
            const pid_t child = fork();
            REQUIRE(child >= 0);
            if (child == 0) {
                if (std::freopen((dir / std::to_string(n)).c_str(), "w", stderr) == nullptr) {
                    _exit(kNoFile);  // counted as a fault: nobody could read what went wrong
                }
                std::setvbuf(stderr, nullptr, _IONBF, 0);  // what an assertion says must be in the file
                std::signal(SIGABRT, SIG_DFL);
                std::signal(SIGSEGV, SIG_DFL);
                alarm(kLongest);
                _exit(load_and_play(game, all[n], kTurns) ? kPlayed : kRefused);
            }
            running.emplace(child, n);
        }
        while (!running.empty()) {
            collect();
        }
        std::cout << game.name << ": " << (all.size() + kStep - 1) / kStep << " cases, " << let_in << " played "
                  << kTurns << " turns, "
                  << std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - begin).count()
                  << " s\n";
    }
    std::filesystem::remove_all(dir);
    for (const auto& [what, fault] : faults) {
        std::cout << "FAULT " << fault.times << " x " << what << "\n";
        for (const std::string& place : fault.places) {
            std::cout << "      " << place << "\n";
        }
    }
    CHECK(faults.empty());
}
#endif
