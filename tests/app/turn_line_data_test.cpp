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

#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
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
