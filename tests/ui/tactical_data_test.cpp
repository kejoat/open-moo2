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
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../sim/tactical_cases.inc"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/tactical_anim.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;
namespace sf = sim::sf;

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

// OPENMOO2_PICTURES_DIR: the picture as a file there, for looking at it; nothing without it.
void write_picture(const ui::Surface& surface, const std::string& name) {
    const std::string folder = content::environment_variable("OPENMOO2_PICTURES_DIR");
    if (folder.empty()) {
        return;
    }
    const formats::Palette palette = surface.rgb_palette();
    std::vector<std::uint8_t> rgb;
    for (const std::uint8_t i : surface.pixels().pixels()) {
        rgb.insert(rgb.end(), {palette.colors[i].r, palette.colors[i].g, palette.colors[i].b});
    }
    const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(surface.pixels().width()),
                                             static_cast<std::uint32_t>(surface.pixels().height()), rgb);
    std::ofstream(content::from_utf8(folder) / name, std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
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

// The panel of an invented battle through the way the screen draws it, the current ship with eight times the sixth
// weapon of the list, several pieces, heavy mount, forward arc (#1840). `name` = another name for every technology.
TEST_CASE("tactical screen: a long weapon name stays in the list of the panel (needs MOO2_LBX_DIR)",
          "[ui][tactical][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::CombatRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    const auto parsed = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(parsed.has_value());
    sim::TacticalState state = parsed->state;
    state.side_auto = 0;
    state.combat.players.w8(state.combat.ships.u8(1, sf::owner), sim::pf::control, 0x64);
    for (int k = 0; k < 8; ++k) {
        state.combat.ships.w16(1, sf::weapon(k, sf::w_id), 6);
        state.combat.ships.w16(1, sf::weapon(k, sf::w_mods), 2);
        state.combat.ships.w8(1, sf::weapon(k, sf::w_arc), 1);
        state.combat.ships.w8(1, sf::weapon(k, sf::w_count), 12);
        state.combat.ships.w8(1, sf::weapon(k, sf::w_shots), 12);
        state.combat.ships.w8(1, sf::weapon(k, sf::w_state), 1);
    }
    const ui::TacticalSetup setup = ui::tactical_setup_at(state, 0, {});
    const auto map = ui::load_tactical_art(assets, setup);
    REQUIRE(map);
    const auto panel = ui::load_tactical_panel_art(assets);
    REQUIRE(panel);
    const auto drawn = [&](const ui::TacticalPanelArt& art, bool shorten) {
        const ui::TacticalFrameArt frame{.map = &**map, .panel = &art, .combat = &*rules, .shorten_names = shorten};
        ui::Surface surface;
        ui::draw_tactical_state(surface, frame, setup, state, 1, nullptr, {});
        return surface;
    };
    // Whether the two differ right of the list, in its rows.
    const auto spills = [](const ui::Surface& a, const ui::Surface& b) {
        for (std::int32_t y = ui::kTacticalList.y1; y <= ui::kTacticalList.y2; ++y) {
            for (std::int32_t x = ui::kTacticalList.x2 + 1; x < ui::kTacticalList.x2 + 60; ++x) {
                if (a.pixels().at({x, y}) != b.pixels().at({x, y})) {
                    return true;
                }
            }
        }
        return false;
    };
    const auto named = [&](const std::string& name) {
        ui::TacticalPanelArt art = **panel;
        art.texts.names = std::make_shared<const std::vector<std::string>>(512, name);
        return art;
    };
    const ui::Surface empty = drawn(named("W"), true);
    const ui::TacticalPanelArt longest = named("Wwwwwwwwww Wwwwwwwwwww");
    CHECK(spills(drawn(longest, false), empty));  // the original's way runs out: the test can see it
    CHECK_FALSE(spills(drawn(longest, true), empty));
    CHECK_FALSE(spills(drawn(**panel, true), empty));  // the names of these data
    write_picture(drawn(**panel, true), "weapons.png");
    write_picture(drawn(**panel, false), "weapons-original.png");
}

// The same through the screen as the program makes it, with the art as the game loads it (#1840): without the screen
// handing its flag on, the names run out.
TEST_CASE("tactical screen: the screen of a battle shortens a long weapon name (needs MOO2_LBX_DIR)",
          "[ui][tactical][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::CombatRules::from_rule_file(*file);
    const auto moves = sim::TacticalRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    REQUIRE(moves.has_value());
    const auto parsed = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(parsed.has_value());
    const auto panel = ui::load_tactical_panel_art(assets);
    REQUIRE(panel);
    ui::TacticalPanelArt long_names = **panel;
    long_names.texts.names = std::make_shared<const std::vector<std::string>>(512, "Wwwwwwwwww Wwwwwwwwwww");
    const auto drawn = [&](bool shorten) {
        auto run = std::make_unique<ui::TacticalRun>();
        run->state = parsed->state;
        run->pictures = parsed->pictures;
        run->combat = &*rules;
        run->rules = &*moves;
        sim::CombatState& c = run->state.combat;
        run->state.side_auto = 0;
        run->state.auto_attacker = 0;
        run->state.auto_defender = 0;
        c.players.w8(c.ships.u8(1, sf::owner), sim::pf::control, 0x64);
        c.ships.w16(1, sf::weapon(0, sf::w_id), 6);
        c.ships.w16(1, sf::weapon(0, sf::w_mods), 2);
        c.ships.w8(1, sf::weapon(0, sf::w_count), 12);
        c.ships.w8(1, sf::weapon(0, sf::w_shots), 12);
        c.ships.w8(1, sf::weapon(0, sf::w_state), 1);
        run->panel = std::make_shared<const ui::TacticalPanelArt>(long_names);
        run->shorten_names = shorten;
        const ui::TacticalSetup setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
        const auto map = ui::load_tactical_art(assets, setup);
        REQUIRE(map);
        ui::TacticalScreen screen(setup, *map, std::move(run));
        screen.set_canvas({640, 480});
        ui::Surface surface;
        screen.draw(surface);
        return surface;
    };
    const ui::Surface whole = drawn(false);
    const ui::Surface cut = drawn(true);
    int differ = 0;
    for (std::int32_t y = ui::kTacticalList.y1; y <= ui::kTacticalList.y2; ++y) {
        for (std::int32_t x = ui::kTacticalList.x2 + 1; x < ui::kTacticalList.x2 + 60; ++x) {
            differ += whole.pixels().at({x, y}) != cut.pixels().at({x, y}) ? 1 : 0;
        }
    }
    CHECK(differ > 0);
    write_picture(cut, "battle-screen.png");
}
