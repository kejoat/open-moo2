// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the colony screen with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/colony-screen.md "Verification"). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_COLONY_CASES a local text file with one case per line:
//
//   <save.GAM> <colony slot> <capture.png> [ignore=x,y,w,h]...
//
// Every layer the remake draws is compared pixel for pixel with the capture where it writes a colour (index below
// 0xF0; the panel is not darkened yet). Pixels of other layers that cover it later are handled by drawing the layers
// in the original's order into one sentinel surface per group; `ignore` rectangles hold things the remake does not
// draw yet (texts, roads, vegetation, military icons ...). The blend tables are checked on the translucent pixels of
// the buildings and satellites (their pads): the result over the backdrop must equal the capture wherever no road or
// plant, which the remake does not draw yet, lay under the pad.
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "blend_cover.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/ui/colony_screen.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint8_t kSentinel = 0xFF;
// Share of the blended pad pixels that must equal the capture: the rest lies over roads and plants (drawn since #196;
// the ratio could be checked again).
constexpr int kPadEqualPercent = 80;

// Text drawn by the original on every colony screen and not by the remake yet: the title, the population text, the
// production panel's texts, the system panel (left box), the officer / military / morale readouts and the roads and
// vegetation that depend on the save are added per case with ignore=.
const std::vector<render::Rect> kNotDrawnYet = {
    {200, 0, 240, 30}, {440, 0, 200, 22}, {517, 17, 123, 141}, {0, 20, 122, 130}};

bool inside(const std::vector<render::Rect>& rects, render::Point p) {
    for (const render::Rect& r : rects) {
        if (r.contains(p)) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("colony screen: the layers equal DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][colony][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_COLONY_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_COLONY_CASES is not set");
    }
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
        std::vector<render::Rect> ignore = kNotDrawnYet;
        std::string word;
        while (words >> word) {
            REQUIRE(word.rfind("ignore=", 0) == 0);
            std::stringstream numbers(word.substr(7));
            std::string part;
            std::vector<int> v;
            while (std::getline(numbers, part, ',')) {
                v.push_back(std::stoi(part));
            }
            REQUIRE(v.size() == 4);
            ignore.push_back({v[0], v[1], v[2], v[3]});
        }
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto state_view =
            save::to_colony_view(*save, static_cast<std::uint16_t>(colony), block->current_player, save_path);
        REQUIRE(state_view);
        auto art = ui::load_colony_screen_art(assets, *state_view);
        REQUIRE(art);
        ui::Surface full;
        ui::draw_colony_screen(full, **art);
        const formats::Palette pal = full.rgb_palette();
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        // Layers on a sentinel surface, later layers over earlier ones as in the original: panel + readouts + buttons
        // (the panel area), buildings + satellites (the grid area).
        ui::Surface layers;
        layers.pixels().fill(kSentinel);
        ui::draw_colony_panel(layers, **art);
        ui::draw_colony_buildings(layers, **art);
        ui::draw_colony_satellites(layers, **art);
        ui::draw_colony_readouts(layers, **art);
        ui::draw_colony_buttons(layers, **art);
        int equal = 0;
        int differ = 0;
        int skipped = 0;
        render::Point first{-1, -1};
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const std::uint8_t index = layers.pixels().at({x, y});
                if (index == kSentinel || index >= 0xF0 || inside(ignore, {x, y})) {
                    ++skipped;
                    continue;
                }
                const formats::Rgb c = pal.colors[index];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                    ++equal;
                } else {
                    if (differ == 0) {
                        first = {x, y};
                    }
                    ++differ;
                }
            }
        }
        // Translucent pixels: draw buildings and satellites over the backdrop and note the pixels whose last write was
        // a blend class; they must equal the capture (roads and plants under a pad are not drawn, hence a ratio).
        ui::Surface pad;
        ui::draw_colony_backdrop(pad, **art);
        std::vector<char> blended(640U * 480U, 0);
        const auto put = [&](const render::Sprite& sprite, render::Point at) {
            pad.draw(sprite, at);
            if (sprite.coding != render::Sprite::Coding::rle) {
                return;
            }
            for (const render::SpriteRun& run : sprite.runs) {
                for (std::uint32_t k = 0; k < run.count; ++k) {
                    const std::int32_t x = at.x + run.column + static_cast<std::int32_t>(k);
                    const std::int32_t y = at.y + run.row;
                    if (x >= 0 && x < 640 && y >= 0 && y < 480) {
                        blended[static_cast<std::size_t>(y) * 640U + static_cast<std::size_t>(x)] =
                            sprite.bytes[run.offset + k] >= 0xF0 ? 1 : 0;
                    }
                }
            }
        };
        pad.set_clip(ui::kWholeScreen);
        for (const auto& [a, b] : ui::cell_draw_order()) {
            if ((*art)->buildings[a][b]) {
                put(*(*art)->buildings[a][b], {0, 0});
            }
        }
        for (const ui::PlacedSprite& sat : (*art)->satellites) {
            if (sat.sprite) {
                put(*sat.sprite, sat.at);
            }
        }
        int pad_equal = 0;
        int pad_differ = 0;
        for (std::int32_t y = 150; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                if (blended[static_cast<std::size_t>(y) * 640U + static_cast<std::size_t>(x)] == 0 ||
                    inside(ignore, {x, y})) {
                    continue;
                }
                const formats::Rgb c = pal.colors[pad.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b ? pad_equal : pad_differ)++;
            }
        }
        WARN(capture_path << ": blended pad pixels " << pad_equal << " equal, " << pad_differ << " differ");
        CHECK(pad_equal > 0);
        CHECK(pad_equal * 100 >= (pad_equal + pad_differ) * kPadEqualPercent);
        // The whole landscape below the panel (backdrop, roads, plants, buildings, satellites) must equal the capture
        // apart from the translucent pixels (tests/ui/blend_cover.hpp) and what is not drawn yet.
        ui::Surface land;
        ui::draw_colony_backdrop(land, **art);
        ui::draw_colony_roads(land, **art);
        ui::draw_colony_buildings(land, **art);
        ui::draw_colony_satellites(land, **art);
        const std::vector<char> cover = ui::blend_cover(**art);
        const std::vector<render::Rect> not_landscape = {{0, 451, 100, 29}, {544, 351, 96, 129}};
        int land_equal = 0;
        int land_differ = 0;
        render::Point land_first{-1, -1};
        for (std::int32_t y = 195; y < 480; ++y) {  // below the panel frames (the taller one ends at y 190)
            for (std::int32_t x = 0; x < 640; ++x) {
                if (inside(ignore, {x, y}) || inside(not_landscape, {x, y}) ||
                    cover[static_cast<std::size_t>(y) * 640U + static_cast<std::size_t>(x)] != 0) {
                    continue;
                }
                const formats::Rgb c = pal.colors[land.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                    ++land_equal;
                } else {
                    if (land_differ++ == 0) {
                        land_first = {x, y};
                    }
                }
            }
        }
        WARN(capture_path << ": landscape " << land_equal << " equal, " << land_differ << " differ (first at "
                          << land_first.x << "," << land_first.y << ")");
        CHECK(land_differ == 0);
        INFO(save_path << " colony " << colony << " vs " << capture_path << ": " << equal << " equal, " << differ
                       << " differ (first at " << first.x << "," << first.y << "), " << skipped << " skipped");
        CHECK(differ == 0);
        CHECK(equal > 1000);
        WARN(capture_path << ": " << equal << " colour pixels equal, " << differ << " differ");
        ++checked;
    }
    CHECK(checked > 0);
}
