// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the planets list with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/planets-list.md "Verification"). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_PLANETS_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> [key=<c>] [click=x,y] [hover=x,y] [ignore=x,y,w,h]...
//
// The steps replay in order on a fresh list: `key=` sends a key (a digit 1..5 switches a restriction, `u` and `d` are
// the arrow keys up and down, `x` escape), `click=` a left click, `hover=` moves the pointer. Every pixel of the
// 640x480 screen is compared with the capture except the `ignore` rectangles (the mouse pointer of the capture, for
// instance). Part 2 (#146) cases: clicks on the scroll arrows (427,457 down, 427,25 up) and on map stars; the warning
// box of a star without listed planets (ignore the two light strips 160,180,25,125 and 455,180,25,125); saves with a
// colony ship (trip lines per hovered row, the colony button chosen) and with an ordered colony ship (row icon); for
// the ship cases ignore the map rectangle 443,17,180,116 (route line and letter markers are drawn in one animation
// phase only).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"

using namespace openmoo2;

namespace {

bool inside(const std::vector<render::Rect>& rects, render::Point p) {
    for (const render::Rect& r : rects) {
        if (r.contains(p)) {
            return true;
        }
    }
    return false;
}

sim::EconomyRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::EconomyRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

render::Point parse_point(const std::string& text) {
    const auto comma = text.find(',');
    return {std::stoi(text.substr(0, comma)), std::stoi(text.substr(comma + 1))};
}

}  // namespace

TEST_CASE("planets list: the screen equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][planets][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_PLANETS_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_PLANETS_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const sim::EconomyRules rules = classic_rules();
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
        std::vector<ui::InputEvent> steps;
        std::string word;
        while (words >> word) {
            ui::InputEvent e;
            if (word.rfind("key=", 0) == 0) {
                const char c = word[4];
                e.type = ui::InputEvent::Type::key_down;
                if (c == 'u' || c == 'd') {
                    e.key = c == 'u' ? ui::Key::up : ui::Key::down;
                } else if (c == 'x') {
                    e.key = ui::Key::escape;
                } else {
                    e.key = ui::Key::character;
                    e.character = c;
                }
                steps.push_back(e);
            } else if (word.rfind("click=", 0) == 0) {
                e.type = ui::InputEvent::Type::mouse_move;
                e.pos = parse_point(word.substr(6));
                steps.push_back(e);
                e.type = ui::InputEvent::Type::mouse_down;
                steps.push_back(e);
            } else if (word.rfind("hover=", 0) == 0) {
                e.type = ui::InputEvent::Type::mouse_move;
                e.pos = parse_point(word.substr(6));
                steps.push_back(e);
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
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto view = save::to_planets_list_view(*save, block->current_player, rules, save_path);
        REQUIRE(view);
        auto art = ui::load_planets_list_art(assets, *view);
        REQUIRE(art);
        ui::PlanetsListScreen screen(*view, *art);
        for (const ui::InputEvent& e : steps) {
            screen.handle(e);
        }
        ui::Surface surface;
        screen.draw(surface);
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
                    ++differ;
                }
            }
        }
        INFO(save_path << " vs " << capture_path << ": " << equal << " equal, " << differ << " differ (first at "
                       << first.x << "," << first.y << ")");
        CHECK(differ == 0);
        CHECK(equal > 250000);
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ");
        ++checked;
    }
    CHECK(checked > 0);
}

// Trip times of the colony ship the planner reports, against the arrival times the original's list showed. A case file
// (OPENMOO2_TRIP_CASES, local) holds lines `<save.GAM> <star name>=<turns> ...` (turns 255 = "cannot reach").
TEST_CASE("planets list: the trip planner's arrival times equal the original's (needs OPENMOO2_TRIP_CASES)",
          "[planets][data]") {
    const std::string cases_file = content::environment_variable("OPENMOO2_TRIP_CASES");
    if (cases_file.empty()) {
        SKIP("OPENMOO2_TRIP_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    const sim::EconomyRules rules = classic_rules();
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string save_path;
        words >> save_path;
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto view = save::to_planets_list_view(*save, block->current_player, rules, save_path);
        REQUIRE(view);
        REQUIRE_FALSE(view->ships.empty());
        std::string word;
        while (words >> word) {
            const auto eq = word.find('=');
            const std::string name = word.substr(0, eq);
            const int turns = std::stoi(word.substr(eq + 1));
            const auto star = std::find_if(view->stars.begin(), view->stars.end(),
                                           [&](const sim::PlanetsMapStar& s) { return s.name == name; });
            REQUIRE(star != view->stars.end());
            const auto index = static_cast<std::size_t>(star - view->stars.begin());
            const std::int32_t ship = sim::nearest_ship(*view, 1, index);
            const int got = ship < 0 ? 255 : view->ships[static_cast<std::size_t>(ship)].eta[index];
            INFO(save_path << " star " << name);
            CHECK(got == turns);
            ++checked;
        }
    }
    CHECK(checked > 0);
}

// The notice box after a SEND order over this screen (#205): its text ramp starts at 0xA0 (the screen group of the map,
// docs/re/planets-list.md "Open points"), the shades 0xDC / 0x34 of the original. OPENMOO2_PLANETS_NOTICE_CASES (local)
// holds lines `<save.GAM> <capture.png> <H string> <ship name> <star name> <eta>` (spaces in names written as `_`); the
// list is drawn in its start state and the box over it; every pixel of the box is compared.
TEST_CASE("planets list: the notice box after an order equals DOSBox captures (needs OPENMOO2_PLANETS_NOTICE_CASES)",
          "[ui][planets][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_PLANETS_NOTICE_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_PLANETS_NOTICE_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const sim::EconomyRules rules = classic_rules();
    auto notice_art = ui::load_notice_box_art(assets);
    auto fonts = assets.fonts();
    auto h_strings = assets.h_strings();
    REQUIRE(notice_art);
    REQUIRE(fonts);
    REQUIRE(h_strings);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        INFO(line);
        std::stringstream words(line);
        std::string save_path;
        std::string capture_path;
        std::string number;
        std::string ship;
        std::string star;
        int eta = 0;
        words >> save_path >> capture_path >> number >> ship >> star >> eta;
        std::ranges::replace(ship, '_', ' ');
        std::ranges::replace(star, '_', ' ');
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto view = save::to_planets_list_view(*save, block->current_player, rules, save_path);
        REQUIRE(view);
        auto art = ui::load_planets_list_art(assets, *view);
        REQUIRE(art);
        ui::PlanetsListScreen screen(*view, *art);
        ui::Surface surface;
        screen.draw(surface);
        const std::string text = format_game_text(
            std::string{(*h_strings)->at(std::stoul(number, nullptr, 0)).value()},
            std::array<FormatArg, 3>{std::string_view{ship}, std::string_view{star}, static_cast<std::int32_t>(eta)});
        ui::draw_notice_box(surface, **notice_art, **fonts, text, ui::kNoticeTextBaseMap);
        const formats::Palette pal = surface.rgb_palette();
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        const render::Rect box{ui::kNoticeBoxX, 183, 380, 114};  // two lines of text
        int differ = 0;
        render::Point first{-1, -1};
        for (std::int32_t y = box.y; y < box.y + box.h; ++y) {
            for (std::int32_t x = box.x; x < box.x + box.w; ++x) {
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (png->rgb[at] != c.r || png->rgb[at + 1] != c.g || png->rgb[at + 2] != c.b) {
                    if (differ == 0) {
                        first = {x, y};
                    }
                    ++differ;
                }
            }
        }
        INFO("differing pixels " << differ << ", first at " << first.x << "," << first.y);
        CHECK(differ == 0);
        ++checked;
    }
    CHECK(checked > 0);
}

// The questions the SEND flow asks before an order (#205): the second ship for a planet, the re-route, the monster guard,
// and the message for the same planet. OPENMOO2_PLANETS_QUESTION_CASES (local) holds lines
// `<save.GAM> <capture.png> <q|n> <H string> [argument...]` (`q` = YES / NO question, `n` = notice box; arguments
// 1 to 3: a number or a text with spaces written as `_`). The list is drawn in its start state, the box over it, and
// every pixel of the box area is compared.
TEST_CASE("planets list: the SEND questions equal DOSBox captures (needs OPENMOO2_PLANETS_QUESTION_CASES)",
          "[ui][planets][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_PLANETS_QUESTION_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_PLANETS_QUESTION_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const sim::EconomyRules rules = classic_rules();
    auto confirm_art = ui::load_confirm_box_art(assets);
    auto notice_art = ui::load_notice_box_art(assets);
    auto fonts = assets.fonts();
    auto h_strings = assets.h_strings();
    REQUIRE(confirm_art);
    REQUIRE(notice_art);
    REQUIRE(fonts);
    REQUIRE(h_strings);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        INFO(line);
        std::stringstream words(line);
        std::string save_path;
        std::string capture_path;
        std::string kind;
        std::string number;
        words >> save_path >> capture_path >> kind >> number;
        std::vector<FormatArg> args;
        std::string word;
        while (words >> word) {
            if (std::ranges::all_of(word, [](char c) { return c >= '0' && c <= '9'; })) {
                args.emplace_back(static_cast<std::int32_t>(std::stoi(word)));
            } else {
                std::ranges::replace(word, '_', ' ');
                args.emplace_back(word);
            }
        }
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto view = save::to_planets_list_view(*save, block->current_player, rules, save_path);
        REQUIRE(view);
        auto art = ui::load_planets_list_art(assets, *view);
        REQUIRE(art);
        ui::PlanetsListScreen screen(*view, *art);
        ui::Surface surface;
        screen.draw(surface);
        const std::string text = format_game_text(std::string{(*h_strings)->at(std::stoul(number, nullptr, 0)).value()}, args);
        if (kind == "q") {
            ui::draw_confirm_box(surface, **confirm_art, **fonts, text, ui::box_text_base(ui::kQuestionKindBase, 0));
        } else {
            ui::draw_notice_box(surface, **notice_art, **fonts, text, ui::kNoticeTextBaseMap);
        }
        const formats::Palette pal = surface.rgb_palette();
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        const render::Rect box = kind == "q" ? render::Rect{161, 117, 312, 224} : render::Rect{ui::kNoticeBoxX, 183, 380, 114};
        int differ = 0;
        render::Point first{-1, -1};
        for (std::int32_t y = box.y; y < box.y + box.h; ++y) {
            for (std::int32_t x = box.x; x < box.x + box.w; ++x) {
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (png->rgb[at] != c.r || png->rgb[at + 1] != c.g || png->rgb[at + 2] != c.b) {
                    if (differ == 0) {
                        first = {x, y};
                    }
                    ++differ;
                }
            }
        }
        INFO("differing pixels " << differ << ", first at " << first.x << "," << first.y);
        CHECK(differ == 0);
        ++checked;
    }
    CHECK(checked > 0);
}
