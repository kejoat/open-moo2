// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The line of a long turn with the player's fonts (#2506): the whole program, and every picture it shows.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../made_up_hall.hpp"
#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/picture_windows.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_layout.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// What two pictures of one size do not share: the rectangle round it and how many dots.
struct Difference {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = -1;
    std::int32_t bottom = -1;
    int dots = 0;
};
Difference difference(const render::Rgba32Image& a, const render::Rgba32Image& b) {
    Difference out;
    out.left = a.size.w;
    out.top = a.size.h;
    for (std::int32_t y = 0; y < a.size.h; ++y) {
        for (std::int32_t x = 0; x < a.size.w; ++x) {
            const std::size_t at = static_cast<std::size_t>(y) * a.pitch() + static_cast<std::size_t>(x) * 4;
            if (a.bytes[at] == b.bytes[at] && a.bytes[at + 1] == b.bytes[at + 1] &&
                a.bytes[at + 2] == b.bytes[at + 2]) {
                continue;
            }
            out.left = std::min(out.left, x);
            out.top = std::min(out.top, y);
            out.right = std::max(out.right, x);
            out.bottom = std::max(out.bottom, y);
            ++out.dots;
        }
    }
    return out;
}

// The turn of a save with a council, each part of it longer than half a second; keys answer every window.
struct Council {
    std::vector<std::pair<render::Size, Difference>> signs{};  // each sign's picture, against the one before it
};
Council play_council(const fs::path& folder, const std::string& data, const fs::path& save, render::Size window,
                     app::PointerStyle pointer = app::PointerStyle::system) {
    app::Options o;
    o.headless = o.mute = o.skip_intro = true;
    o.window_size = window;
    o.canvas_from_window = true;
    o.pointer = pointer;
    o.language = Language::english;
    o.data_dir = data;
    o.load = content::to_utf8(save);
    o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    o.save_dir = content::to_utf8(folder / "saves");
    o.test_slow_turn = 700;
    // The rules of the save, the turn, then whatever it asks.
    std::string script = "at 25 key enter\nat 60 key t\n";
    for (int tick = 90; tick < 1000; tick += 50) {
        script += "at " + std::to_string(tick) + " key enter\n";
    }
    std::ofstream(folder / "script.txt", std::ios::binary) << script;
    o.input_script = content::to_utf8(folder / "script.txt");
    o.frames = 1020;
    Council out;
    render::Rgba32Image before;
    render::Rgba32Image last;
    std::int64_t counted = 0;
    // A sign is counted right after its picture, so it is `last` when the next picture comes.
    o.test_picture = [&](const render::Rgba32Image& picture, std::string_view) {
        if (app::busy_signs_shown() > counted) {
            counted = app::busy_signs_shown();
            if (before.size == last.size) {
                out.signs.emplace_back(last.size, difference(before, last));
            }
        }
        before = std::exchange(last, picture);
    };
    CHECK(app::run(o) == 0);
    return out;
}

}  // namespace

TEST_CASE("turn line: a long turn writes it under GAME, without a box (#2506, needs MOO2_LBX_DIR)",
          "[app][turn][turn-line][input-script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    constexpr std::array<sim::HumanSetup, 1> kHuman{{{5, 0}}};
    sim::NewGameSettings settings;
    settings.players = 3;
    settings.galaxy_size = 0;
    settings.tech_level = 1;
    auto game = save::build_new_game_save(
        test::make_input(settings, 0x2506, test::plain_picks(), std::span<const sim::HumanSetup>{kHuman}), "line");
    REQUIRE(game.has_value());
    game->header.stardate_x10 = 35001;  // the home star has its name
    // Something to research and to build, so no question stands in the way.
    constexpr std::size_t kFieldState = 0xC4;
    constexpr std::size_t kFields = 83;
    constexpr std::uint8_t kResearchable = 2;
    const auto& human = game->players[0].raw;
    std::size_t field = 1;
    while (field < kFields && human[kFieldState + field] != kResearchable) {
        ++field;
    }
    REQUIRE(field < kFields);
    game->players[0].research_target = static_cast<std::uint8_t>(field);
    for (save::Colony& colony : game->colonies) {
        colony.queue[0] = sim::kQueueTradeGoods;
    }
    const fs::path root = test::unique_root("turn-line", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    for (const int columns : {640, 1000}) {
        for (const bool german : {false, true}) {
            INFO("columns " << columns << (german ? ", German" : ", English"));
            const fs::path folder = root / (std::to_string(columns) + (german ? "de" : "en"));
            fs::create_directories(folder / "saves");
            const fs::path file = folder / "START.GAM";
            REQUIRE(save::write_original_save_file(file, *game).has_value());
            // Escape closes the choice of the rules, which the Remake offers for a save of the original.
            std::ofstream(folder / "script.txt", std::ios::binary) << "at 10 key escape\nat 40 key t\nat 60 move 5 5\n";
            app::Options o;
            o.headless = true;
            o.mute = true;
            o.skip_intro = true;
            o.window_size = {columns, 480};
            o.canvas_width = columns;
            o.presentation = app::Presentation::modern;
            o.pointer = app::PointerStyle::system;
            o.language = german ? Language::german : Language::english;
            o.data_dir = dir;
            o.load = content::to_utf8(file);
            o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
            o.save_dir = content::to_utf8(folder / "saves");
            o.input_script = content::to_utf8(folder / "script.txt");
            o.test_slow_turn = 700;
            // The sign is counted right after its picture: when the next picture comes, `sign` holds it and `map` the
            // one before.
            render::Rgba32Image map;
            render::Rgba32Image sign;
            o.test_picture = [&](const render::Rgba32Image& picture, std::string_view) {
                if (app::busy_signs_shown() == 0) {
                    map = std::exchange(sign, picture);
                }
            };
            REQUIRE(app::run(o) == 0);
            REQUIRE(app::busy_signs_shown() == 1);
            CHECK(app::wait_pointers_shown() == 1);
            REQUIRE(sign.size == render::Size{columns, 480});
            REQUIRE(map.size == sign.size);
            const Difference line = difference(map, sign);
            const render::Rect button = ui::MapLayout::for_canvas(sign.size).place(ui::kGameButton);
            CHECK(line.dots > 300);
            CHECK(line.dots < (line.right - line.left + 1) * (line.bottom - line.top + 1) * 4 / 5);
            CHECK(line.right - line.left > (german ? 150 : 100));
            CHECK(std::abs((line.left + line.right) - (2 * button.x + button.w)) <= 8);
            CHECK(line.top >= button.y + button.h);
            CHECK(line.bottom <= button.y + button.h + 24);
        }
    }
    fs::remove_all(root);
}

TEST_CASE("turn line: over a council in the player's own picture it stands in the middle (#2506, needs MOO2_LBX_DIR)",
          "[app][turn][turn-line][council][input-script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string council_save = content::environment_variable("OPENMOO2_COUNCIL_SAVE");
    if (dir.empty() || council_save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_COUNCIL_SAVE is not set");
    }
    const fs::path root = test::unique_root("turn-line-council", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    const render::Size window{1280, 720};
    const fs::path pictures = app::own_pictures_folder(root / "saves", app::OwnPicture::council);
    fs::create_directories(pictures);
    const formats::RgbImage hall = test::painted_hall(window, test::hall_windows(window));
    const auto png = formats::encode_png_rgb(hall.width, hall.height, hall.rgb);
    std::ofstream(pictures / "16x9.png", std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    std::ofstream(pictures / "16x9.txt", std::ios::binary)
        << render::write_hall_places(window, {.windows = test::hall_windows(window)});
    const Council council = play_council(root, dir, content::from_utf8(council_save), window);
    int scenes = 0;
    for (const auto& [size, line] : council.signs) {
        if (size != window) {
            continue;  // the map has fewer dots than the window
        }
        ++scenes;
        INFO("from " << line.left << "," << line.top << " to " << line.right << "," << line.bottom);
        CHECK(line.dots > 100);
        CHECK(std::abs((line.left + line.right) - window.w) <= 20);
        CHECK(line.bottom < window.h / 10);
    }
    CHECK(scenes > 0);
    fs::remove_all(root);
}

TEST_CASE("turn line: the waiting pointer comes again after a pause that shows nothing (#2506, needs MOO2_LBX_DIR)",
          "[app][turn][turn-line][council][input-script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string council_save = content::environment_variable("OPENMOO2_COUNCIL_SAVE");
    if (dir.empty() || council_save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_COUNCIL_SAVE is not set");
    }
    // The person is out of the game when the council meets: nobody votes for him, and no window opens.
    auto loaded = save::load_save_with_sidecar(content::from_utf8(council_save));
    REQUIRE(loaded.has_value());
    constexpr std::size_t kEliminated = 0x24;
    constexpr std::size_t kControl = 0x28;
    constexpr std::uint8_t kPerson = 100;
    int people = 0;
    for (auto& player : loaded->save.players) {
        if (player.raw[kControl] == kPerson) {
            player.raw[kEliminated] = 1;
            ++people;
        }
    }
    REQUIRE(people == 1);
    const fs::path root = test::unique_root("turn-line-nobody", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    fs::create_directories(root / "saves");
    REQUIRE(save::write_original_save_file(root / "START.GAM", loaded->save).has_value());
    (void)play_council(root, dir, root / "START.GAM", {640, 480});
    CHECK(app::wait_pointers_shown() > app::busy_signs_shown());
    CHECK(app::wait_pointers_ended() == app::wait_pointers_shown());
    // The pointers of a race wait with their own picture, which stays over the pause: handed over once for each sign.
    (void)play_council(root, dir, root / "START.GAM", {640, 480}, app::PointerStyle::first_race);
    CHECK(app::busy_signs_shown() > 0);
    CHECK(app::clocks_shown() == app::busy_signs_shown());
    CHECK(app::wait_pointers_shown() == 0);
    fs::remove_all(root);
}
