// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pointers of the races in the running program (#2426, #2440), with a script and the player's data: whose set is
// shown when, that Classic never has one, and that no picture or movement changes what a click does.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../made_up_png.hpp"
#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/own_pointers.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/pointer.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr std::uint8_t kPlayed = 5;  // the race of the game below

app::PointerStyle race_style(int race) {
    return static_cast<app::PointerStyle>(static_cast<int>(app::PointerStyle::first_race) + race);
}

// One run of the program: the main menu (tick 148), then the saved game: the map (262), the list of colonies with a
// click on it (326, 332), and the map again (412).
struct Run {
    std::string name;
    bool classic = false;
    app::PointerStyle pointer = app::PointerStyle::system;
    bool with_pointer = true;  // in the pictures
};

class Runs {
public:
    explicit Runs(std::string data) : data_(std::move(data)) {
        constexpr std::array<sim::HumanSetup, 1> kHuman{{{kPlayed, 0}}};
        sim::NewGameSettings settings;
        settings.players = 3;
        settings.galaxy_size = 0;
        settings.tech_level = 1;
        auto game = save::build_new_game_save(
            test::make_input(settings, 0x2426, test::plain_picks(), std::span<const sim::HumanSetup>{kHuman}), "p");
        REQUIRE(game.has_value());
        game->header.stardate_x10 = 35001;
        for (save::Colony& colony : game->colonies) {
            colony.queue[0] = sim::kQueueTradeGoods;
        }
        game_ = std::move(*game);
    }

    // The pictures of the ticks, as files.
    std::vector<std::string> play(const Run& run) {
        INFO(run.name);
        const fs::path folder = root_ / run.name;
        fs::create_directories(folder / "saves");
        fs::create_directories(folder / "pictures" / "pointers");
        REQUIRE(save::write_original_save_file(folder / "saves" / "SAVE10.GAM", game_).has_value());
        put_own_pointer(folder);
        std::ofstream(folder / "script.txt", std::ios::binary) << "at 140 move 300 90\n"
                                                                  "at 200 key c\n"
                                                                  "at 250 move 300 200\n"
                                                                  "at 300 key c\n"
                                                                  "at 325 click 300 200\n"
                                                                  "at 400 key escape\n";
        app::Options o = options(folder);
        o.presentation = run.classic ? app::Presentation::classic : app::Presentation::modern;
        o.pointer = run.pointer;
        o.snap_pointer = run.with_pointer;
        std::vector<fs::path> files;
        for (const std::int64_t tick : {148, 262, 326, 332, 412}) {
            files.push_back(folder / (std::to_string(tick) + ".png"));
            o.snap_at.emplace_back(tick, content::to_utf8(files.back()));
        }
        REQUIRE(app::run(o) == 0);
        std::vector<std::string> out;
        for (const fs::path& file : files) {
            std::ifstream in(file, std::ios::binary);
            out.emplace_back(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            REQUIRE(out.back().size() > 1000);
        }
        return out;
    }

    // Loads the saved game `file`, saves it on the map and loads it again as `script` says. How often the clock has
    // come at the pointer, and its last picture.
    std::pair<std::int64_t, int> read_again(const std::string& name, app::PointerStyle pointer, const fs::path& file,
                                            const std::string& script, const std::string& settings = {}, int slow = 0) {
        const fs::path folder = root_ / name;
        fs::create_directories(folder / "saves");
        fs::create_directories(folder / "pictures" / "pointers");
        put_own_pointer(folder);
        fs::copy_file(file, folder / "saves" / file.filename());
        std::ofstream(folder / "script.txt", std::ios::binary) << script;
        app::Options o = options(folder);
        o.pointer = pointer;
        o.test_slow_turn = slow;
        if (!settings.empty()) {
            std::ofstream(folder / "settings.ini", std::ios::binary) << settings;
            o.settings_file = content::to_utf8(folder / "settings.ini");
        }
        o.load = content::to_utf8(folder / "saves" / file.filename());
        REQUIRE(app::run(o) == 0);
        // On a busy PC a turn of the script takes half a second: its sign (#2506) has the clock, too, one step further
        // each time, and every fourth step is the next picture. Neither is what is asked here, so the sign's clocks are
        // taken off and the four pictures of the clock count as its first one: 7 to 10 on the map, 15 to 18 in a
        // battle. Every other picture stays as it is, that would be a fault.
        const std::int64_t signs = pointer == app::PointerStyle::system ? 0 : app::busy_signs_shown();
        const auto first_of_clock = [](int picture) {
            for (const int first : {7, 15}) {
                if (picture >= first && picture < first + 4) {
                    return first;
                }
            }
            return picture;
        };
        return {app::clocks_shown() - signs, first_of_clock(app::clock_picture())};
    }

private:
    // One picture of the player's own, for the normal pointer.
    static void put_own_pointer(const fs::path& folder) {
        const std::vector<std::uint8_t> own = test::square_png(32, {250, 0, 250, 255});
        std::ofstream(folder / "pictures" / "pointers" / "normal.png", std::ios::binary)
            .write(reinterpret_cast<const char*>(own.data()), static_cast<std::streamsize>(own.size()));
    }
    // A silent run with folders of its own.
    [[nodiscard]] app::Options options(const fs::path& folder) const {
        app::Options o;
        o.headless = true;
        o.mute = true;
        o.skip_intro = true;
        o.window_size = {640, 480};
        o.data_dir = data_;
        o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        o.save_dir = content::to_utf8(folder / "saves");
        o.input_script = content::to_utf8(folder / "script.txt");
        return o;
    }

    std::string data_;
    save::SaveFile game_{};
    fs::path root_ = test::unique_root("pointer-sets", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
};

}  // namespace

TEST_CASE("pointer sets: whose pointer is shown when, and never in Classic (#2426, needs MOO2_LBX_DIR)",
          "[app][pointer][input-script][classic][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Runs runs(dir);
    const auto original = runs.play({.name = "original", .pointer = app::PointerStyle::original});
    const auto own_race = runs.play({.name = "own-race", .pointer = app::PointerStyle::own_race});
    const auto played = runs.play({.name = "played", .pointer = race_style(kPlayed)});
    const auto other = runs.play({.name = "other", .pointer = race_style(0)});
    const auto files = runs.play({.name = "files", .pointer = app::PointerStyle::own_files});
    // The main menu: the original's until a game has started.
    CHECK(own_race[0] == original[0]);
    CHECK(played[0] != original[0]);
    CHECK(other[0] != played[0]);
    CHECK(files[0] != original[0]);
    // In the game that of the race.
    for (std::size_t i = 1; i < own_race.size(); ++i) {
        INFO(i);
        CHECK(own_race[i] == played[i]);
        CHECK(own_race[i] != original[i]);
        CHECK(own_race[i] != other[i]);
        CHECK(files[i] != original[i]);
        CHECK(files[i] != played[i]);
    }
    // Classic: the original's pointer, whatever was chosen in the Remake.
    const auto classic = runs.play({.name = "classic", .classic = true, .pointer = app::PointerStyle::original});
    CHECK(runs.play({.name = "classic-race", .classic = true, .pointer = race_style(kPlayed)}) == classic);
    CHECK(runs.play({.name = "classic-own", .classic = true, .pointer = app::PointerStyle::own_race}) == classic);
    CHECK(runs.play({.name = "classic-files", .classic = true, .pointer = app::PointerStyle::own_files}) == classic);
}

TEST_CASE("pointer sets: no pointer and no movement changes what a click does (#2440, needs MOO2_LBX_DIR)",
          "[app][pointer][input-script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Runs runs(dir);
    // The screens alone, without the pointer: the same with every kind at every tick, also right after the click.
    const auto system = runs.play({.name = "system", .with_pointer = false});
    for (const auto& [name, style] : {std::pair<const char*, app::PointerStyle>{"race", race_style(kPlayed)},
                                      {"other-race", race_style(3)},
                                      {"own-files", app::PointerStyle::own_files}}) {
        INFO(name);
        CHECK(runs.play({.name = name, .pointer = style, .with_pointer = false}) == system);
    }
}

// As with the original's pointers (pointer_clock_data_test.cpp), and in a battle with the numbers of a battle: there 7
// to 10 are the ways of a ship, which a set without a waiting pointer of its own would show.
TEST_CASE("pointer sets: the waiting pointer while a game is read, also out of a battle (#2426, needs MOO2_LBX_DIR)",
          "[app][pointer][input-script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (dir.empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    // A turn with a battle by hand.
    const auto all = test::read_cases(content::from_utf8(cases));
    const auto found = std::ranges::find_if(
        all, [](const test::Case& c) { return c.save.filename() == fs::path{"f3503-on-real-101pc-2.GAM"}; });
    REQUIRE(found != all.end());
    Runs runs(dir);
    const std::string start = "at 10 key escape\nat 12 move 300 200\nat 40 key f5\n";
    const std::string on_map = start + "at 70 key f9\nat 109 move 310 210\nat 110 key y\nat 200 move 5 5\n";
    const std::string at_rest = start + "at 70 key f9\nat 110 key y\nat 200 move 5 5\n";
    const std::string in_battle = start +
                                  "at 70 key t\nat 310 key enter\nat 510 key enter\nat 710 key enter\n"
                                  "at 910 key enter\nat 1140 move 300 200\nat 1150 key f9\nat 1199 move 310 210\n"
                                  "at 1200 key y\nat 1260 move 5 5\n";
    const auto race = race_style(kPlayed);
    const auto own = app::PointerStyle::own_files;
    CHECK(runs.read_again("race-map", race, found->save, on_map) == std::pair<std::int64_t, int>{1, 7});
    CHECK(runs.read_again("race-rest", race, found->save, at_rest) == std::pair<std::int64_t, int>{0, 0});
    CHECK(runs.read_again("race-battle", race, found->save, in_battle) == std::pair<std::int64_t, int>{1, 15});
    CHECK(runs.read_again("own-battle", own, found->save, in_battle) == std::pair<std::int64_t, int>{1, 15});
    CHECK(runs.read_again("system-battle", app::PointerStyle::system, found->save, in_battle) ==
          std::pair<std::int64_t, int>{0, 0});
    // The game's own pointer in twice its size: the clock of a battle stays at the mouse, though the question over the
    // battle has closed, and also when the battle itself has and the rest of the turn takes long (#2506).
    const auto original = app::PointerStyle::original;
    const std::string twice = "pointer_scale = 200\n";
    CHECK(runs.read_again("original-battle", original, found->save, in_battle, twice) ==
          std::pair<std::int64_t, int>{1, 15});
    CHECK(app::clock_hot() == ui::kBattlePointerHot);
    std::string to_the_end = start +
                             "at 70 key t\nat 310 key enter\nat 510 key enter\nat 710 key enter\nat 910 key enter\n"
                             "at 1160 key a\n";
    for (int tick = 1500; tick < 4500; tick += 100) {
        to_the_end += "at " + std::to_string(tick) + " key enter\n";
    }
    CHECK(runs.read_again("original-battle-over", original, found->save, to_the_end, twice, 700).second >= 15);
    CHECK(app::clock_hot() == ui::kBattlePointerHot);
}
