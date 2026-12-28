// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How large the recording and the save of a long game get, what a save costs, and what stays in memory: the numbers of
// docs/design/replay.md. Not part of a normal run (hidden tag). MOO2_LBX_DIR and one of the two:
// OPENMOO2_REPLAY_PERF_SAVE (a game to load), OPENMOO2_REPLAY_PERF_NEW (a seed: 13 empires, 254 stars). Turns:
// OPENMOO2_REPLAY_PERF_TURNS (150), of them kept as after a battle by hand: OPENMOO2_REPLAY_PERF_KEPT (percent, 0).
// OPENMOO2_REPLAY_PERF_OUT = a file for the played game, so that two programs can measure the same one.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_options.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
// clang-format off
#include <windows.h>
#include <psapi.h>
// clang-format on
#endif

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The memory this process has for itself, in bytes; 0 = not known here.
std::size_t own_memory() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != 0) {
        return counters.PagefileUsage;
    }
#endif
    return 0;
}

// How long `work` takes, in ms.
double ms(const auto& work) {
    const auto from = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
}

// The shortest, the middle and the longest of some times: other programs run on the PC.
std::string spread(std::vector<double> times) {
    std::ranges::sort(times);
    return std::format("{:.1f} / {:.1f} / {:.1f} ms", times.front(), times[times.size() / 2], times.back());
}

int number_from(const char* name, int otherwise) {
    const std::string text = content::environment_variable(name);
    return text.empty() ? otherwise : std::stoi(text);
}

// The largest new game: 13 empires, 254 stars, more ship and colony records, the recommended rules.
void largest_game(app::Options& options, app::Session& s, std::uint32_t seed) {
    options.seed = seed;
    s.new_game_rule_options = sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake,
                                                  sim::default_preset(sim::RuleMode::remake));
    for (const char* option : {"opt.galaxy.triple_stars", "opt.galaxy.shape_32_9", "opt.galaxy.more_planets"}) {
        s.new_game_rule_options.emplace_back(option);
    }
    std::ranges::sort(s.new_game_rule_options);
    sim::NewGameSettings settings;
    settings.players = 13;
    settings.galaxy_size = 3;
    settings.difficulty = 4;
    settings.tech_level = 1;
    settings.tactical_combat = false;
    const auto map = app::start_new_game(options, s, settings, app::NewGameChoices{0, "RULER", 0, {}});
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
}

// One turn; `kept`: the recording keeps the game after it as an image, as when the player has decided something in it.
bool play_turn(app::Session& s, bool kept) {
    s.replay.catch_up(s);
    const app::ReplayRecorder::Mark mark = s.replay.mark();
    const std::shared_ptr<const save::SaveFile> before = s.save;
    const std::string error = app::end_turn(s);
    if (!error.empty()) {
        std::cout << "stopped: " << error << '\n';
        return false;
    }
    if (kept) {
        s.replay.back_to(mark);
        s.replay.turned(s, {.kind = app::ReplayEntry::Kind::taken}, *before);
    }
    s.pending_reports.clear();
    s.pending_news.clear();
    s.pending_effects.clear();
    s.pending_invaders.reset();
    return true;
}

}  // namespace

TEST_CASE("replay: size and time of a long game", "[.replay-perf]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_REPLAY_PERF_SAVE");
    const std::string fresh = content::environment_variable("OPENMOO2_REPLAY_PERF_NEW");
    if (data.empty() || (save.empty() && fresh.empty())) {
        SKIP("MOO2_LBX_DIR, or both OPENMOO2_REPLAY_PERF_SAVE and OPENMOO2_REPLAY_PERF_NEW, are not set");
    }
    const int turns = number_from("OPENMOO2_REPLAY_PERF_TURNS", 150);
    const int kept = number_from("OPENMOO2_REPLAY_PERF_KEPT", 0);
    const fs::path folder = test::unique_root("openmoo2-replay-perf");
    fs::create_directories(folder);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded.has_value());
    app::Options options;
    options.data_dir = data;
    app::Session s;
    s.rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    s.game_mode = save::SidecarMode::modern;
    s.program_mode = save::SidecarMode::modern;
    s.comforts = ComfortFeatures{};
    s.save_dir = folder;
    s.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
    app::open_assets(s);
    if (save.empty()) {
        largest_game(options, s, static_cast<std::uint32_t>(std::stoul(fresh)));
    } else {
        options.load = save;
        double open = 0;
        open = ms([&] { REQUIRE(app::open_galaxy_map(options, s)); });
        std::cout << "loaded in " << open << " ms\n";
    }
    s.replay.catch_up(s);  // a new game: the recording begins with the first step
    REQUIRE(s.replay.recording());

    // The game goes on; every 100 turns a line with the size of the recording and the time to put it into a save.
    int played = 0;
    double turn_ms = 0;
    app::ReplayBytes record;
    const auto tell = [&] {
        double encode = 0;
        for (int i = 0; i < 5; ++i) {
            encode += ms([&] { record = s.replay.encode(s, *s.save); });
        }
        std::cout << "turn " << played << ": stars " << s.save->star_count << ", empires " << s.save->player_count
                  << ", colonies " << s.save->header.colony_slot_high_water << ", ships " << s.save->ship_count
                  << ", entries " << s.replay.record()->entries.size() << ", recording " << record.size()
                  << " bytes, encode " << encode / 5 << " ms, mean turn " << turn_ms / std::max(played, 1)
                  << " ms, memory " << own_memory() << '\n'
                  << std::flush;
    };
    tell();
    while (played < turns) {
        bool going = false;
        turn_ms += ms([&] { going = play_turn(s, (played * 37) % 100 < kept); });
        if (!going) {
            break;
        }
        s.game_end.reset();
        if (++played % 100 == 0) {
            tell();
        }
    }
    if (const std::string out = content::environment_variable("OPENMOO2_REPLAY_PERF_OUT"); !out.empty()) {
        CHECK(app::write_game_save(s, *s.save, content::from_utf8(out)).empty());
    }

    // Twelve turns, each with a save into a file of its own; then slot 10 again and again.
    const std::size_t memory = own_memory();
    std::vector<double> each;
    std::uintmax_t size = 0;
    for (int n = 0; n < 12; ++n) {
        REQUIRE(play_turn(s, true));
        s.game_end.reset();
        const fs::path file = folder / (std::to_string(n) + ".omsave");
        each.push_back(ms([&] { REQUIRE(app::write_game_save(s, *s.save, file).empty()); }));
        size = fs::file_size(file);
    }
    std::cout << "12 saves: " << size << " bytes, " << spread(each) << ", memory " << memory << " -> " << own_memory()
              << '\n';
    each.clear();
    for (int n = 0; n < 12; ++n) {
        each.push_back(ms([&] { REQUIRE(app::write_auto_save(s).empty()); }));
    }
    std::cout << "slot 10 twelve times: " << spread(each) << ", looked into " << s.own_files->full_checks << " times\n";
    tell();
    app::ReplayRecorder again;
    std::cout << "the recording read again: " << ms([&] { again.load(s, record); }) << " ms\n";
    CHECK(again.recording());
    if (kept == 0 && turns > 0) {  // played again: as long as the game itself took
        std::unique_ptr<app::ReplayPlayer> player;
        const double open = ms([&] { player = std::move(*app::ReplayPlayer::open(s)); });
        const double whole = ms([&] { REQUIRE(player->go_to(player->turns() - 1)); });
        const double back = ms([&] { REQUIRE(player->go_to(player->turns() - 11)); });
        std::cout << "watched: open " << open << " ms, all " << whole << " ms, back 10 turns " << back << " ms\n";
    }
}
