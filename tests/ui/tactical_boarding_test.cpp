// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The box after a boarding (issue #252, docs/re/tactical-boarding.md): the numbers of the fight come out of the rules,
// and the box equals DOSBox captures of the original (needs the player's data; owner's PC only). Runs when MOO2_LBX_DIR
// names the data and OPENMOO2_BOARDING_CASES a local text file, one case per line:
//
//   <setup.txt> <capture.png> <ship name without spaces, _ for a space> <bonus a> <bonus b> <start a> <start b> <left
//   a> <left b> <result> [ignore=x,y,w,h]...
//
// The set-up (any battle, docs/tools/tactical-state.md) gives the palette the box lies on; only the box's rectangle is
// compared (the screen behind it is not the box's business).
#include "openmoo2/ui/tactical_boarding.hpp"

#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;

namespace {
std::string read_all(const std::string& path) {
    std::ifstream f(content::from_utf8(path), std::ios::binary);
    return std::string{std::istreambuf_iterator<char>(f), {}};
}
constexpr render::Rect kBox{136, 150, 368, 180};  // inside the frame: its rim lets the screen behind it show
}  // namespace

TEST_CASE("tactical boarding: the box equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][tactical][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_BOARDING_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BOARDING_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    auto art = ui::load_tactical_panel_art(assets);
    REQUIRE(art);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string setup_path, capture_path, name;
        ui::TacticalBoardingBox box;
        sim::BoardingReport& r = box.report;
        words >> setup_path >> capture_path >> name >> r.bonus_a >> r.bonus_b >> r.start_a >> r.start_b >> r.left_a >>
            r.left_b >> r.result;
        for (char& c : name) {
            c = c == '_' ? ' ' : c;
        }
        box.name = name;
        std::vector<render::Rect> ignore;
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
        auto file = sim::parse_tactical_state(read_all(setup_path));
        REQUIRE(file);
        const ui::TacticalSetup setup = ui::tactical_setup_from_state(file->state, 0);
        auto map_art = ui::load_tactical_art(assets, setup);
        REQUIRE(map_art);
        ui::Surface surface;
        ui::draw_tactical(surface, **map_art, setup);
        ui::draw_tactical_boarding(surface, **art, box);
        const formats::Palette pal = surface.rgb_palette();
        const std::string bytes = read_all(capture_path);
        auto png = formats::decode_png(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
        REQUIRE(png);
        if (const std::string dump = content::environment_variable("OPENMOO2_BOARDING_DUMP"); !dump.empty()) {
            std::vector<std::uint8_t> rgb(640 * 480 * 3);  // what the remake draws, for looking at
            for (std::size_t i = 0; i < 640 * 480; ++i) {
                const formats::Rgb c = pal.colors[surface.pixels().at(
                    {static_cast<std::int32_t>(i % 640), static_cast<std::int32_t>(i / 640)})];
                rgb[i * 3] = c.r, rgb[i * 3 + 1] = c.g, rgb[i * 3 + 2] = c.b;
            }
            const auto bytes_out = formats::encode_png_rgb(640, 480, rgb);
            std::ofstream out(content::from_utf8(dump + "/got" + std::to_string(checked) + ".png"), std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes_out.data()), static_cast<std::streamsize>(bytes_out.size()));
        }
        int equal = 0, differ = 0;
        std::map<int, int> rows, cols;
        std::ostringstream where;
        for (std::int32_t y = kBox.y; y < kBox.y + kBox.h; ++y) {
            for (std::int32_t x = kBox.x; x < kBox.x + kBox.w; ++x) {
                bool skip = false;
                for (const render::Rect& i : ignore) {
                    skip = skip || i.contains({x, y});
                }
                if (skip) {
                    continue;
                }
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                    ++equal;
                } else {
                    if (differ < 8) {
                        where << " (" << x << ',' << y << ") got " << int(c.r) << ',' << int(c.g) << ',' << int(c.b)
                              << " want " << int(png->rgb[at]) << ',' << int(png->rgb[at + 1]) << ','
                              << int(png->rgb[at + 2]) << ';';
                    }
                    ++differ;
                    ++rows[y];
                    if (y > 150 && y < 330) {
                        ++cols[x];
                    }
                }
            }
        }
        for (const auto& [x, n] : cols) {
            where << " col" << x << ":" << n;
        }
        INFO(capture_path << ": " << equal << " equal, " << differ << " differ" << where.str());
        CHECK(differ == 0);
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ" << where.str());
        ++checked;
    }
    CHECK(checked > 0);
}

TEST_CASE("tactical boarding: the report of a capture stack's fight", "[ui][tactical]") {
    // The numbers the box shows are the rules' own: see tests/sim for the fight itself; here the text's choice.
    ui::TacticalTexts texts;
    texts.messages = {{0x31, "a"}, {0x32, "b"}, {0x33, "c"}};
    CHECK(ui::boarding_result_text(texts, 0) == "c");
    CHECK(ui::boarding_result_text(texts, 1) == "b");
    CHECK(ui::boarding_result_text(texts, 2) == "a");
}
