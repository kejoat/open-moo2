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

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
#include "openmoo2/ui/tactical_options.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;

namespace {
// The whole file.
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

TEST_CASE("tactical boarding: the lines after a raid", "[ui][tactical]") {
    ui::TacticalTexts texts;
    texts.messages = {{0x2B, "drive\n"}, {0x2C, "shield "}, {0x15, "computer"}, {0x2D, "hurt\n"},
                      {0x2E, "gone\n"},  {0x2F, "nothing"}, {0x5D, "defence "}, {0x5E, "raider"},
                      {0x5F, "raiders"}, {0x60, "marine"},  {0x61, "marines"}};
    auto names = std::make_shared<std::vector<std::string>>(600);
    (*names)[ui::kDesignNameWeapon + 3] = "gun";
    (*names)[ui::kDesignNameWeaponPlural + 3] = "guns";
    (*names)[ui::kDesignNameSpecial + 9] = "device";
    texts.names = names;
    sim::RaidReport r;
    r.bonus_b = 8;
    CHECK(ui::raid_report_text(texts, r) == "defence 8\n\nnothing");
    r.lost_a = 1;
    r.lost_b = 2;
    CHECK(ui::raid_report_text(texts, r) == "defence 8\n\nnothing\n1 raider\n2 marines");
    texts.messages[0x5C] = "attack ";
    r.bonus_a = 12;  // with fix.ui.troop_numbers (#857)
    CHECK(ui::raid_report_text(texts, r) == "attack 12\ndefence 8\n\nnothing\n1 raider\n2 marines");
    r.bonus_a.reset();
    r.drive = 2;
    r.shield = 1;
    r.computer = 3;
    r.computer_gone = true;
    r.weapons[1] = {1, 3};
    r.weapons[4] = {2, 3};
    r.specials[0] = {2, 9};
    r.lost_a = 0;
    CHECK(ui::raid_report_text(texts, r) ==
          "defence 8\n\ndrive\nshield hurt\ncomputer gone\n1 gun gone\n2 guns gone\n2 device gone\n\n2 marines");
}

// A wide canvas keeps the boxes and the options panel in the middle: the same picture, moved by half the extra width
// (docs/design/widescreen.md). Compared with the 640 column picture, so it needs only the data (MOO2_LBX_DIR).
TEST_CASE("tactical boarding: the box and the options panel stay in the middle of a wide canvas",
          "[ui][tactical][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    auto art = ui::load_tactical_panel_art(assets);
    REQUIRE(art);
    auto options = ui::load_tactical_options_art(assets);
    REQUIRE(options);
    ui::TacticalBoardingBox box;
    box.name = "X";
    box.report = {.start_a = 10, .start_b = 3, .left_a = 1, .left_b = 0, .result = 1};
    ui::TacticalOptionsPanel panel;
    panel.open();
    while (panel.sliding()) {
        panel.step();
    }
    ui::Surface narrow;
    ui::draw_tactical_boarding(narrow, **art, box);
    ui::draw_tactical_options(narrow, **options, panel);
    for (const std::int32_t width : {704, 854, 1066, 1280}) {
        ui::Surface wide;
        wide.set_width(width);
        ui::draw_tactical_boarding(wide, **art, box);
        ui::draw_tactical_options(wide, **options, panel);
        const std::int32_t dx = (width - 640) / 2;
        int differ = 0;
        int drawn = 0;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                differ += narrow.pixels().at({x, y}) != wide.pixels().at({x + dx, y}) ? 1 : 0;
                drawn += narrow.pixels().at({x, y}) != 0 ? 1 : 0;
            }
            for (std::int32_t x = 0; x < dx; ++x) {  // nothing is left behind in the new columns
                differ += wide.pixels().at({x, y}) != 0 ? 1 : 0;
                differ += wide.pixels().at({640 + dx + x, y}) != 0 ? 1 : 0;
            }
        }
        INFO("canvas " << width);
        CHECK(drawn > 30000);
        CHECK(differ == 0);
    }
    // More rows (#507): the box in the middle, the options on the panel at the bottom.
    for (const std::int32_t more : {45, 60, 240}) {
        CAPTURE(more);
        ui::Surface low_box, low_options, tall_box, tall_options;
        ui::draw_tactical_boarding(low_box, **art, box);
        ui::draw_tactical_options(low_options, **options, panel);
        tall_box.set_size({640, 480 + more});
        tall_options.set_size({640, 480 + more});
        ui::draw_tactical_boarding(tall_box, **art, box);
        ui::draw_tactical_options(tall_options, **options, panel);
        int differ = 0;
        const auto compare = [&differ, more](const ui::Surface& low, const ui::Surface& tall, std::int32_t down) {
            for (std::int32_t y = 0; y < 480 + more; ++y) {
                const auto row = tall.pixels().row(y);
                const bool same = y >= down && y < 480 + down ? std::ranges::equal(row, low.pixels().row(y - down))
                                                              : std::ranges::count(row, std::uint8_t{0}) == 640;
                differ += same ? 0 : 1;
            }
        };
        compare(low_box, tall_box, more / 2);
        compare(low_options, tall_options, more);
        CHECK(differ == 0);
    }
}
