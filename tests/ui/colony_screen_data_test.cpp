// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the colony screen with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/colony-screen.md "Verification"). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_COLONY_CASES a local text file with one case per line:
//
//   <save.GAM> <colony slot> <capture.png> [pointer=x,y] [carrying] [ignore=x,y,w,h]...
//
// The whole picture is compared pixel for pixel. Not compared: the pixels under the landscape's translucent values
// (blend_cover.hpp), the pointer picture at `pointer` (which also chooses the hovered thing; with `carrying` the idle
// colonists hang there) and the `ignore` rectangles. The blinking parts depend on the moment of the capture: every
// phase of the original's clock is tried and the best one counts.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "blend_cover.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/ui/colony_screen.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint32_t kClockPeriod = 300;  // both animations repeat after 3 seconds
constexpr std::uint32_t kClockStep = 10;

std::vector<std::int32_t> numbers(const std::string& text, std::size_t count) {
    std::stringstream in(text);
    std::string part;
    std::vector<std::int32_t> v;
    while (std::getline(in, part, ',')) {
        v.push_back(std::stoi(part));
    }
    REQUIRE(v.size() == count);
    return v;
}

}  // namespace

TEST_CASE("colony screen: the picture equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][colony][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_COLONY_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_COLONY_CASES is not set");
    }
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules);
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string save_path;
        std::string capture_path;
        unsigned colony = 0;
        words >> save_path >> colony >> capture_path;
        std::vector<render::Rect> ignore;
        ui::ColonyFrameState state;
        std::string word;
        while (words >> word) {
            if (word.starts_with("ignore=")) {
                const auto v = numbers(word.substr(7), 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            } else {
                if (word == "carrying") {
                    state.carrying = true;
                    continue;
                }
                REQUIRE(word.starts_with("pointer="));
                const auto v = numbers(word.substr(8), 2);
                state.pointer = render::Point{v[0], v[1]};
                ignore.push_back({v[0], v[1], 24, 24});  // the pointer picture
            }
        }
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        const auto slot = static_cast<std::uint16_t>(colony);
        auto view = save::to_colony_view(*save, slot, block->current_player, save_path);
        REQUIRE(view);
        auto panel = save::to_colony_panel_view(*save, rules->economy, slot, block->current_player, save_path);
        REQUIRE(panel);
        auto art = ui::load_colony_screen_art(assets, *view, &*panel);
        INFO((art ? std::string{} : art.error()));
        REQUIRE(art);
        if (state.pointer) {
            state.hover = ui::colony_hover_at(**art, *state.pointer);
        }
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        std::vector<char> skip = ui::blend_cover(**art);
        for (const render::Rect& r : ignore) {
            for (std::int32_t y = std::max(0, r.y); y < std::min(480, r.y + r.h); ++y) {
                for (std::int32_t x = std::max(0, r.x); x < std::min(640, r.x + r.w); ++x) {
                    skip[static_cast<std::size_t>(y) * 640U + static_cast<std::size_t>(x)] = 1;
                }
            }
        }
        struct Result {
            int differ = 0x7FFFFFFF;
            std::uint32_t clock = 0;
            std::map<std::pair<int, int>, int> tiles{};  // differing pixels by 16 x 16 tile
        };
        Result best;
        for (state.clock = 0; state.clock < kClockPeriod; state.clock += kClockStep) {
            ui::Surface surface;
            ui::draw_colony_screen(surface, **art, state);
            const formats::Palette pal = surface.rgb_palette();
            Result now{.differ = 0, .clock = state.clock};
            for (std::int32_t y = 0; y < 480; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    const std::size_t at = static_cast<std::size_t>(y) * 640U + static_cast<std::size_t>(x);
                    if (skip[at] != 0) {
                        continue;
                    }
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    if (png->rgb[at * 3] != c.r || png->rgb[at * 3 + 1] != c.g || png->rgb[at * 3 + 2] != c.b) {
                        ++now.differ;
                        ++now.tiles[{y / 16, x / 16}];
                    }
                }
            }
            if (now.differ < best.differ) {
                best = std::move(now);
            }
        }
        std::string where;
        for (const auto& [tile, count] : best.tiles) {
            if (where.size() < 600) {
                where += std::format(" ({},{}):{}", tile.second * 16, tile.first * 16, count);
            }
        }
        const auto skipped = std::ranges::count(skip, 1);
        WARN(capture_path << ": " << best.differ << " of " << 640 * 480 - skipped << " pixels differ, " << skipped
                          << " not compared, clock " << best.clock << where);
        CHECK(best.differ == 0);
        CHECK(skipped < 640 * 480 / 4);
        ++checked;
    }
    CHECK(checked > 0);
}
