// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the race report with DOSBox captures of the original (needs the player's own data and saves,
// owner's PC only; docs/re/diplomacy-report.md "Verification"). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_REPORT_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> empire=<n> [tab=<t>] [select=<k>] [pal191=r,g,b] [ignore=x,y,w,h]...
//
// Every pixel of the 640x480 screen is compared with the capture except the `ignore` rectangles (the capture's mouse
// pointer). `select` is the chosen entry counted over the tab's groups (the original chooses the entry under the
// pointer; default the last), `pal191` the colour the pulsing palette entry 191 had in the capture.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/ui/report_screen.hpp"

using namespace openmoo2;

TEST_CASE("race report: the static parts equal DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][report][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_REPORT_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_REPORT_CASES is not set");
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
        words >> save_path >> capture_path;
        std::vector<render::Rect> ignore;
        std::size_t empire = 0;
        std::size_t tab = 0;
        int select = -1;
        std::optional<formats::Rgb> pulse;
        std::string word;
        while (words >> word) {
            if (word.rfind("empire=", 0) == 0) {
                empire = static_cast<std::size_t>(std::stoi(word.substr(7)));
            } else if (word.rfind("select=", 0) == 0) {
                select = std::stoi(word.substr(7));
            } else if (word.rfind("pal191=", 0) == 0) {
                std::stringstream numbers(word.substr(7));
                std::string part;
                std::vector<int> v;
                while (std::getline(numbers, part, ',')) {
                    v.push_back(std::stoi(part));
                }
                REQUIRE(v.size() == 3);
                pulse = formats::Rgb{static_cast<std::uint8_t>(v[0]), static_cast<std::uint8_t>(v[1]),
                                     static_cast<std::uint8_t>(v[2])};
            } else if (word.rfind("tab=", 0) == 0) {
                tab = static_cast<std::size_t>(std::stoi(word.substr(4)));
            } else {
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
        }
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto view = save::to_report_view(*save, empire, save_path);
        REQUIRE(view);
        auto art = ui::load_report_art(assets, *view);
        REQUIRE(art);
        ui::Surface surface;
        ui::ReportState state;
        state.tab = tab;
        state.chosen[tab] = select;
        ui::draw_report(surface, **art, *view, state);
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
        int equal = 0;
        int differ = 0;
        int shown = 0;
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
                    if (shown < 14) {
                        ++shown;
                        WARN("at " << x << "," << y << ": ours index " << int(surface.pixels().at({x, y})) << " rgb "
                                   << int(c.r) << "," << int(c.g) << "," << int(c.b) << " capture " << int(png->rgb[at])
                                   << "," << int(png->rgb[at + 1]) << "," << int(png->rgb[at + 2]));
                    }
                }
            }
        }
        // OPENMOO2_REPORT_DUMP=<folder>: the capture and our drawing as palette index files (analysis of the right
        // half).
        if (const std::string dump = content::environment_variable("OPENMOO2_REPORT_DUMP"); !dump.empty()) {
            std::map<std::uint32_t, std::uint8_t> index_of;
            for (int k = 255; k >= 0; --k) {
                const formats::Rgb& rgb = pal.colors[static_cast<std::size_t>(k)];
                index_of[(static_cast<std::uint32_t>(rgb.r) << 16) | (static_cast<std::uint32_t>(rgb.g) << 8) | rgb.b] =
                    static_cast<std::uint8_t>(k);
            }
            std::string cap_idx;
            std::string our_idx;
            for (std::size_t p = 0; p < 640U * 480U; ++p) {
                const std::uint32_t key = (static_cast<std::uint32_t>(png->rgb[p * 3]) << 16) |
                                          (static_cast<std::uint32_t>(png->rgb[p * 3 + 1]) << 8) | png->rgb[p * 3 + 2];
                const auto it = index_of.find(key);
                cap_idx.push_back(static_cast<char>(it == index_of.end() ? 255 : it->second));
                our_idx.push_back(static_cast<char>(
                    surface.pixels().at({static_cast<std::int32_t>(p % 640), static_cast<std::int32_t>(p / 640)})));
            }
            const std::string stem = std::filesystem::path(capture_path).stem().string();
            std::ofstream(std::filesystem::path(content::from_utf8(dump)) / (stem + ".cap.idx"), std::ios::binary)
                .write(cap_idx.data(), static_cast<std::streamsize>(cap_idx.size()));
            std::ofstream(std::filesystem::path(content::from_utf8(dump)) / (stem + ".ours.idx"), std::ios::binary)
                .write(our_idx.data(), static_cast<std::streamsize>(our_idx.size()));
        }
        std::ostringstream where;
        for (const auto& [k, v] : blocks) {
            where << " (y" << k.first << " x" << k.second << "):" << v;
        }
        INFO(capture_path << ": " << equal << " equal, " << differ << " differ in" << where.str());
        CHECK(differ == 0);
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ in" << where.str());
        ++checked;
    }
    CHECK(checked > 0);
}
