// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pointers of the races in the running program (#2426, #2440), with a script and the player's data: whose set is
// shown when, that Classic never has one, and that no picture or movement changes what a click does.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

#include "../made_up_png.hpp"
#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/own_pointers.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/sim/commands.hpp"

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
        const std::vector<std::uint8_t> own = test::square_png(32, {250, 0, 250, 255});
        std::ofstream(folder / "pictures" / "pointers" / "normal.png", std::ios::binary)
            .write(reinterpret_cast<const char*>(own.data()), static_cast<std::streamsize>(own.size()));
        std::ofstream(folder / "script.txt", std::ios::binary) << "at 140 move 300 90\n"
                                                                  "at 200 key c\n"
                                                                  "at 250 move 300 200\n"
                                                                  "at 300 key c\n"
                                                                  "at 325 click 300 200\n"
                                                                  "at 400 key escape\n";
        app::Options o;
        o.headless = true;
        o.mute = true;
        o.skip_intro = true;
        o.window_size = {640, 480};
        o.presentation = run.classic ? app::Presentation::classic : app::Presentation::modern;
        o.pointer = run.pointer;
        o.snap_pointer = run.with_pointer;
        o.data_dir = data_;
        o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        o.save_dir = content::to_utf8(folder / "saves");
        o.input_script = content::to_utf8(folder / "script.txt");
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

private:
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
