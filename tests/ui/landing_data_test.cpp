// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the landing scene and the star name prompt over it with DOSBox captures of the original
// (needs the player's own data and saves, owner's PC only; docs/re/colonise-question.md "The landing scene"). Runs when
// MOO2_LBX_DIR names the data folder and OPENMOO2_LANDING_CASES a local text file with one case per line:
//
//   <save.GAM> <planet> <capture.png> scene|prompt|frame [ignore=x,y,w,h]...
//
// The save is the original's game after the landing (the colony exists); `scene` is the still scene after the
// animation (facts shown), `prompt` the star name prompt over it (with and without the cursor), `frame` a capture
// during the animation: every lander frame is tried and the best one must be equal (with or without the facts).
// Every pixel is compared, except the `ignore` rectangles (the mouse pointer).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/landing_screen.hpp"
#include "openmoo2/ui/new_game_screens.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kHPrime = 0xA0;         // the word for the first planet of a star
constexpr std::size_t kHStarPrompt = 0x100;   // the prompt's title for a colony's star
constexpr std::size_t kColonyClimate = 0xE2;  // colony byte

// True when the pixel lies in one of the ignored rectangles.
bool inside(const std::vector<render::Rect>& rects, render::Point p) {
    for (const render::Rect& r : rects) {
        if (r.contains(p)) {
            return true;
        }
    }
    return false;
}

// The classic rules from data/rules.
sim::EconomyRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::EconomyRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// Number of pixels that differ from the capture, and the first of them.
int differences(const ui::Surface& surface, const formats::RgbImage& png, const std::vector<render::Rect>& ignore,
                render::Point* first) {
    const formats::Palette pal = surface.rgb_palette();
    int differ = 0;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            if (inside(ignore, {x, y})) {
                continue;
            }
            const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
            const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
            if (png.rgb[at] != c.r || png.rgb[at + 1] != c.g || png.rgb[at + 2] != c.b) {
                if (differ == 0 && first != nullptr) {
                    *first = {x, y};
                }
                ++differ;
            }
        }
    }
    return differ;
}

}  // namespace

TEST_CASE(
    "landing scene: the scene and the star name prompt equal DOSBox captures of the original (needs "
    "MOO2_LBX_DIR)",
    "[ui][landing][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_LANDING_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_LANDING_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const sim::EconomyRules rules = classic_rules();
    auto e_strings = assets.e_strings();
    auto h_strings = assets.h_strings();
    REQUIRE(e_strings);
    REQUIRE(h_strings);
    auto prompt_art = ui::load_home_prompt_art(assets, kHStarPrompt);
    REQUIRE(prompt_art);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string save_path;
        std::string capture_path;
        std::string kind;
        unsigned planet = 0;
        words >> save_path >> planet >> capture_path >> kind;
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
        INFO(line);
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        REQUIRE(planet < save->planets.size());
        const save::Planet& p = save->planets[planet];
        REQUIRE(p.colony < save->colonies.size());
        const save::Colony& c = save->colonies[p.colony];
        const save::Star& star = save->stars[p.star];
        // The planet's name as the original prints it: the star's name and its place ("Prime" for the first).
        std::size_t place = 0;
        for (const std::uint16_t number : star.orbit) {
            place += number != 0xFFFFU ? 1 : 0;
            if (number == planet) {
                break;
            }
        }
        const std::string numeral =
            place == 1 ? std::string{(*h_strings)->at(kHPrime).value()} : save::roman_planet_number(place);
        ui::LandingFacts facts{.planet_name = std::format("{} {}", star.name, numeral),
                               .race = save->players[c.owner].race,
                               .size = p.size,
                               .climate = c.raw[kColonyClimate],
                               .richness = p.richness,
                               .gravity = p.gravity,
                               .special = p.special,
                               .max_population = 0};
        auto list = save::to_colonies_list_view(*save, c.owner, rules, save_path, {});
        REQUIRE(list);
        for (const auto& row : list->rows) {
            if (row.colony == p.colony) {
                facts.max_population = row.max_population;
            }
        }
        const ui::LandingTexts texts = ui::landing_texts(**e_strings, facts);
        auto art = ui::load_landing_art(assets, facts.climate, p.scenery);
        REQUIRE(art);
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        const std::size_t last = (*art)->landers.size() - 1;
        const auto render_case = [&](ui::Surface& surface, std::size_t frame, bool cursor) {
            ui::draw_landing_scene(surface, **art, texts, frame);
            if (kind == "prompt") {
                ui::RulerNameState state{.name = star.name, .cursor_on = cursor};
                ui::draw_home_prompt(surface, **prompt_art, state, ui::kLandingPromptPlace);
            }
        };
        int best = std::numeric_limits<int>::max();
        std::size_t best_frame = 0;
        bool best_cursor = false;
        render::Point first{-1, -1};
        REQUIRE((kind == "scene" || kind == "prompt" || kind == "frame"));
        const std::size_t from = kind == "frame" ? 0 : last;
        for (std::size_t f = from; f <= last; ++f) {
            for (const bool cursor : {false, true}) {
                if (cursor && kind != "prompt") {
                    continue;
                }
                ui::Surface surface;
                render_case(surface, f, cursor);
                render::Point at{-1, -1};
                const int d = differences(surface, *png, ignore, &at);
                if (d < best) {
                    best = d;
                    best_frame = f;
                    best_cursor = cursor;
                    first = at;
                }
            }
        }
        // OPENMOO2_LANDING_DUMP (a folder): the best picture of each case as <capture name>-remake.png, for a look.
        if (const std::string dump = content::environment_variable("OPENMOO2_LANDING_DUMP"); !dump.empty()) {
            ui::Surface surface;
            render_case(surface, best_frame, best_cursor);
            const formats::Palette pal = surface.rgb_palette();
            std::vector<std::uint8_t> rgb(640 * 480 * 3);
            for (std::size_t i = 0; i < 640 * 480; ++i) {
                const formats::Rgb colour = pal.colors[surface.pixels().at(
                    {static_cast<std::int32_t>(i % 640), static_cast<std::int32_t>(i / 640)})];
                rgb[3 * i] = colour.r;
                rgb[3 * i + 1] = colour.g;
                rgb[3 * i + 2] = colour.b;
            }
            const auto out = formats::encode_png_rgb(640, 480, rgb);
            const std::filesystem::path name = content::from_utf8(capture_path).stem();
            std::ofstream(content::from_utf8(dump) / (name.string() + "-remake.png"), std::ios::binary)
                .write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
        }
        INFO("best frame " << best_frame << ", differing pixels " << best << ", first at " << first.x << ","
                           << first.y);
        CHECK(best == 0);
        ++checked;
    }
    CHECK(checked > 0);
}
