// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the tactical combat screen with DOSBox captures of the original (needs the player's own data
// and set-up files, owner's PC only; docs/re/tactical-combat-screen.md "Verification"). Runs when MOO2_LBX_DIR names
// the data folder and OPENMOO2_TACTICAL_CASES a local text file with one case per line:
//
//   <setup.txt> <capture.png> [ignore=x,y,w,h]...
//
// Every pixel of the 640x480 screen is compared with the capture except the `ignore` rectangles and the panel's text
// windows, portrait and radar, which the remake does not draw yet (kTextWindows).
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;

namespace {

// Ship name, systems title, tab row, weapon list, portrait, systems list and the radar of the bottom panel.
const std::vector<render::Rect> kTextWindows{{15, 360, 88, 16},   {401, 360, 89, 16}, {100, 360, 180, 20},
                                             {114, 378, 150, 89}, {10, 375, 96, 80},  {401, 379, 88, 89},
                                             {498, 355, 130, 115}};

// True when the pixel lies in one of the ignored rectangles.
bool inside(const std::vector<render::Rect>& rects, render::Point p) {
    for (const render::Rect& r : rects) {
        if (r.contains(p)) {
            return true;
        }
    }
    return false;
}

// The whole file.
std::string read_all(const std::string& path) {
    std::ifstream f(content::from_utf8(path), std::ios::binary);
    return std::string{std::istreambuf_iterator<char>(f), {}};
}

}  // namespace

TEST_CASE("tactical screen: the screen equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][tactical][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_TACTICAL_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TACTICAL_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#' || line.starts_with("anim ") || line.starts_with("battle ")) {
            // anim, battle: tactical_anim_test.cpp
            continue;
        }
        std::stringstream words(line);
        std::string setup_path;
        std::string capture_path;
        words >> setup_path >> capture_path;
        std::vector<render::Rect> ignore = kTextWindows;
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
        auto setup = ui::parse_tactical_setup(read_all(setup_path));
        REQUIRE(setup);
        auto art = ui::load_tactical_art(assets, *setup);
        REQUIRE(art);
        ui::Surface surface;
        ui::draw_tactical(surface, **art, *setup);
        const formats::Palette pal = surface.rgb_palette();
        const std::string bytes = read_all(capture_path);
        auto png = formats::decode_png(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        int equal = 0;
        int differ = 0;
        render::Point first{-1, -1};
        std::ostringstream where;
        int listed = 0;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                if (inside(ignore, {x, y})) {
                    continue;
                }
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                    ++equal;
                } else {
                    if (differ == 0) {
                        first = {x, y};
                    }
                    if (listed++ < 12) {
                        where << " (" << x << ',' << y << ") got " << int(c.r) << ',' << int(c.g) << ',' << int(c.b)
                              << " want " << int(png->rgb[at]) << ',' << int(png->rgb[at + 1]) << ','
                              << int(png->rgb[at + 2]) << ';';
                    }
                    ++differ;
                }
            }
        }
        INFO(setup_path << " vs " << capture_path << ": " << equal << " equal, " << differ << " differ (first at "
                        << first.x << "," << first.y << ")" << where.str());
        CHECK(differ == 0);
        CHECK(equal > 200000);  // the ignored windows must not hide most of the screen
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ");
        ++checked;
    }
    CHECK(checked > 0);
}
