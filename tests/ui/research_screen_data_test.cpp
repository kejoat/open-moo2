// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the research box with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/research-screen.md). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_RESEARCH_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> [hover=<slot>,<line>] [ignore=x,y,w,h]...
//
// The box is drawn over a blank screen with the map's base palette and every pixel it writes inside the box rectangle
// is compared with the capture: texts, pictures, hover highlight. Not compared: the palette index 0xEF (the original
// pulses that colour) and the `ignore` rectangles (the mouse pointer, which is part of the capture).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "diff_dump.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/ui/research_screen.hpp"

using namespace openmoo2;

namespace {
constexpr std::uint8_t kSentinel = 0xFF;
}

TEST_CASE("research box: the screen equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][research][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_RESEARCH_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_RESEARCH_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    auto base = assets.font_palette(0);
    REQUIRE(base);
    auto frame = assets.picture("BUFFER0.LBX", 0);
    REQUIRE(frame);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string save_path;
        std::string capture_path;
        words >> save_path >> capture_path;
        std::vector<render::Rect> ignore;
        std::optional<std::pair<std::size_t, std::size_t>> hover;
        std::string word;
        while (words >> word) {
            std::vector<int> v;
            const auto numbers = [&](std::size_t from) {
                std::stringstream n(word.substr(from));
                std::string part;
                v.clear();
                while (std::getline(n, part, ',')) {
                    v.push_back(std::stoi(part));
                }
            };
            if (word.rfind("ignore=", 0) == 0) {
                numbers(7);
                REQUIRE(v.size() == 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            } else {
                REQUIRE(word.rfind("hover=", 0) == 0);
                numbers(6);
                REQUIRE(v.size() == 2);
                hover = {static_cast<std::size_t>(v[0]), static_cast<std::size_t>(v[1])};
            }
        }
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto state = save::to_research_state(*save, save_path);
        REQUIRE(state);
        auto view = sim::research_box_view(*state, static_cast<int>(block->current_player), rules->research);
        REQUIRE(view);
        auto art = ui::load_research_box_art(assets, *view);
        REQUIRE(art);
        ui::Surface surface;
        surface.set_palette((*base)->colours);
        if ((*frame)->palette) {
            surface.apply(*(*frame)->palette);
        }
        surface.pixels().fill(kSentinel);
        ui::ResearchBoxState box_state;
        if (hover) {
            box_state.slot = hover->first;
            box_state.line[hover->first] = hover->second;
        }
        ui::draw_research_box(surface, **art, box_state);
        const formats::Palette pal = surface.rgb_palette();
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        int equal = 0;
        int differ = 0;
        render::Point first{-1, -1};
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const std::uint8_t index = surface.pixels().at({x, y});
                bool skip = index == kSentinel || index == ui::kResearchHighlightColour;
                for (const render::Rect& r : ignore) {
                    skip = skip || r.contains({x, y});
                }
                if (skip) {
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
        test::dump_screen_case(capture_path, surface, pal, *png);
        INFO(save_path << " vs " << capture_path << ": " << equal << " equal, " << differ << " differ (first at "
                       << first.x << "," << first.y << ")");
        CHECK(differ == 0);
        CHECK(equal > 200000);
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ");
        ++checked;
    }
    CHECK(checked > 0);
}
