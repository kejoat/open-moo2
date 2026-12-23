// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The information screen against captures of the original in DOSBox, needs the player's own data: set MOO2_LBX_DIR to
// the data folder and OPENMOO2_INFO_CASES to a text file with one case per line:
//
//   <save.GAM> <capture.png> page=<0..4> [graphs=<bits>] [cards=<0|1>] [tab=<t>] [select=<k>] [list=<page>]
//       [pal191=r,g,b] [ignore=x,y,w,h]...
//
// Every pixel of the 640x480 screen is compared except the `ignore` rectangles (the capture's mouse pointer).
// `graphs` = the switched-on graphs (bit 0 population; default: what the save says), `cards` = the shown half of the
// race statistics, `tab` / `select` / `list` = tab, chosen entry and page of the technology lists, `pal191` = the
// colour the pulsing palette entry 191 had in the capture.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "diff_dump.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/info_screen.hpp"

using namespace openmoo2;

namespace {

// `expected` comma separated numbers.
std::vector<int> numbers_of(const std::string& text, std::size_t expected) {
    std::stringstream in(text);
    std::vector<int> out;
    for (std::string part; std::getline(in, part, ',');) {
        out.push_back(std::stoi(part));
    }
    REQUIRE(out.size() == expected);
    return out;
}

}  // namespace

TEST_CASE("information screen: every page equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][info][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_INFO_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_INFO_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    int checked = 0;
    for (std::string line; std::getline(cases, line);) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string save_path;
        std::string capture_path;
        words >> save_path >> capture_path;
        INFO(line);
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto turn = save::to_turn_state(*save, save_path);
        REQUIRE(turn);
        const sim::InfoView view = sim::make_info_view(
            *turn, turn->current_player, save::queued_messages(*save, turn->current_player), assets.language() == 4);
        auto art = ui::load_info_art(assets, view);
        if (!art) {
            FAIL(art.error());
        }
        ui::InfoState state = ui::initial_info_state(view);
        std::vector<render::Rect> ignore;
        std::optional<formats::Rgb> pulse;
        int select = -1;
        int row = 0;  // the chosen entry of the page of a category
        int list = 1;
        for (std::string word; words >> word;) {
            const std::size_t equals = word.find('=');
            REQUIRE(equals != std::string::npos);
            const std::string key = word.substr(0, equals);
            const std::string value = word.substr(equals + 1);
            if (key == "page") {
                state.page = static_cast<ui::InfoPage>(std::stoi(value));
            } else if (key == "graphs") {
                for (std::size_t g = 0; g < state.graphs.size(); ++g) {
                    state.graphs[g] = ((std::stoi(value) >> g) & 1) != 0;
                }
            } else if (key == "cards") {
                state.race_page = static_cast<std::size_t>(std::stoi(value));
            } else if (key == "tab") {
                state.technology.tab = static_cast<std::size_t>(std::stoi(value));
            } else if (key == "select") {
                select = std::stoi(value);
            } else if (key == "list") {
                list = std::stoi(value);
            } else if (key == "message") {
                state.chosen_messages = std::vector<int>(8, std::stoi(value));
            } else if (key == "category") {
                state.category = std::stoi(value);
            } else if (key == "row") {
                row = std::stoi(value);
            } else if (key == "topic") {
                state.topic = std::stoi(value);
            } else if (key == "hover") {
                state.hovered = std::stoi(value);
            } else if (key == "pal191") {
                const auto v = numbers_of(value, 3);
                pulse = formats::Rgb{static_cast<std::uint8_t>(v[0]), static_cast<std::uint8_t>(v[1]),
                                     static_cast<std::uint8_t>(v[2])};
            } else {
                REQUIRE(key == "ignore");
                const auto v = numbers_of(value, 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            }
        }
        state.summary_page = static_cast<std::size_t>(list - 1);
        state.category_page = state.summary_page;
        if (state.category >= 0) {
            const auto& entries = (*art)->reference.categories.at(static_cast<std::size_t>(state.category)).entries;
            const auto first = std::ranges::find(entries, state.category_page, &ui::InfoListEntry::page);
            state.chosen_entry = static_cast<std::size_t>(first - entries.begin() + row);
        }
        state.technology.chosen[state.technology.tab] = select;
        state.technology.page[state.technology.tab] = list;
        ui::Surface surface;
        ui::draw_info(surface, **art, view, state);
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        formats::Palette pal = surface.rgb_palette();
        if (pulse) {
            pal.colors[191] = *pulse;
        }
        test::dump_screen_case(capture_path, surface, pal, *png);
        int equal = 0;
        int differ = 0;
        std::map<std::pair<int, int>, int> blocks;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                bool skip = false;
                for (const render::Rect& r : ignore) {
                    skip = skip || r.contains({x, y});
                }
                if (skip) {
                    continue;
                }
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                    ++equal;
                } else {
                    ++differ;
                    ++blocks[{y / 32 * 32, x / 32 * 32}];
                }
            }
        }
        std::ostringstream where;
        for (const auto& [corner, count] : blocks) {
            where << " (y" << corner.first << " x" << corner.second << "):" << count;
        }
        INFO(capture_path << ": " << equal << " equal, " << differ << " differ in" << where.str());
        CHECK(differ == 0);
        ++checked;
    }
    CHECK(checked > 0);
}
