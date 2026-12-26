// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the window with all data of a ship with DOSBox captures of the original (needs the player's
// own data, saves and battle states, owner's PC only; docs/re/ship-window.md). Runs when MOO2_LBX_DIR names the data
// folder and OPENMOO2_SHIP_WINDOW_CASES a local text file with one case per line:
//
//   <save.GAM | battle state.txt> <capture.png> ship=N [on=fleets] [captured=1] [ignore=x,y,w,h]...
//
// Ship N of the save over the galaxy map or the fleets screen (their palettes differ), or record N of the battle state
// (docs/tools/tactical-state.md; 0 = the planet). captured=1: a captured ship was looked at in a battle before, so the
// original's window on the map calls every ship captured. Every pixel the window draws is compared.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/fleet_panel.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/ship_window.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// The whole file.
std::string read_all(const std::string& path) {
    std::ifstream in(content::from_utf8(path), std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// One line of the case file, and its parser.
struct Case {
    std::string source;
    std::string capture;
    int ship = 0;
    bool on_fleets = false;
    bool captured = false;
    std::vector<render::Rect> ignore;
};

Case parse_case(const std::string& line) {
    Case c;
    std::stringstream words(line);
    words >> c.source >> c.capture;
    for (std::string word; words >> word;) {
        if (word.rfind("ship=", 0) == 0) {
            c.ship = std::stoi(word.substr(5));
        } else if (word == "on=fleets") {
            c.on_fleets = true;
        } else if (word == "captured=1") {
            c.captured = true;
        } else {
            REQUIRE(word.rfind("ignore=", 0) == 0);
            std::stringstream numbers(word.substr(7));
            std::vector<int> v;
            for (std::string part; std::getline(numbers, part, ',');) {
                v.push_back(std::stoi(part));
            }
            REQUIRE(v.size() == 4);
            c.ignore.push_back({v[0], v[1], v[2], v[3]});
        }
    }
    return c;
}

// The window as it opens, and the palette of the screen below it.
struct Opened {
    std::unique_ptr<ui::Screen> window;
    formats::Vga6Palette palette{};
};

// Opens the ship window of a case from a battle state or from a save.
Opened open_battle(const Case& c, ui::Assets& assets, const sim::TurnRules& rules) {
    const auto file = sim::parse_tactical_state(read_all(c.source));
    REQUIRE(file.has_value());
    const auto setup = ui::tactical_setup_from_state(file->state, ui::tactical_human_side(file->state));
    const auto scene = ui::load_tactical_art(assets, setup);
    REQUIRE(scene.has_value());
    auto window = ui::battle_ship_window(assets, file->state, rules.combat, rules.design, c.ship);
    REQUIRE(window.has_value());
    return {std::move(*window), (*scene)->palette};
}

Opened open_campaign(const Case& c, ui::Assets& assets, const sim::TurnRules& rules) {
    auto save = save::read_save_file(content::from_utf8(c.source));
    REQUIRE(save);
    auto block = save::read_galaxy_block(*save, c.source);
    REQUIRE(block);
    ui::Surface below;
    if (c.on_fleets) {
        auto fleets = save::to_fleets_view(*save, block->current_player, c.source, {});
        REQUIRE(fleets);
        auto fleets_art = ui::load_fleets_art(assets, *fleets);
        REQUIRE(fleets_art);
        ui::FleetsScreen(*fleets, *fleets_art).draw(below);
    } else {
        auto game = save::to_game_state(*save, c.source);
        REQUIRE(game);
        sim::GalaxyView stars = sim::galaxy_view(*game, block->current_player, {});
        auto map_art = ui::load_galaxy_map_art(assets, stars);
        REQUIRE(map_art.has_value());
        ui::GalaxyMapScreen(std::move(stars), ui::MapViewport::whole_galaxy(block->whole_galaxy_scale, block->zoom_cap),
                            *map_art)
            .draw(below);
        // The window opens over the fleet panel, which brings the colours of the ships.
        auto fleets = save::to_fleets_view(*save, block->current_player, c.source, {});
        REQUIRE(fleets);
        auto panel = save::to_fleet_panel_view(*save, block->current_player,
                                               static_cast<std::size_t>(fleets->first_own_icon()), c.source, {});
        REQUIRE(panel);
        auto panel_art = ui::load_fleet_panel_art(assets, *panel,
                                                  save->players[block->current_player].raw[save::kPlayerColourOffset]);
        REQUIRE(panel_art);
        ui::FleetPanel(std::move(*panel), std::move(*panel_art), {100, 100}, {}).draw(below);
    }
    auto state = save::to_turn_state(*save, c.source);
    REQUIRE(state);
    auto view = sim::campaign_ship_window(*state, rules, c.ship);
    if (c.captured) {
        view.record.w8(0, sim::sf::departed, 1);
    }
    auto art = ui::load_ship_window_art(assets, view);
    REQUIRE(art.has_value());
    auto window = std::make_unique<ui::ShipWindowScreen>(std::move(view), *art, [](const std::string&) {});
    return {std::move(window), below.palette()};
}

}  // namespace

TEST_CASE("ship window: every pixel equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][ship-window][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_SHIP_WINDOW_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SHIP_WINDOW_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto folder = std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules";
    const auto file = content::load_rule_set(folder, content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto turn_rules = sim::TurnRules::from_rule_file(*file);
    REQUIRE(turn_rules.has_value());
    int checked = 0;
    for (std::string line; std::getline(cases, line);) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const Case c = parse_case(line);
        const bool battle = c.source.ends_with(".txt");
        Opened opened = battle ? open_battle(c, assets, *turn_rules) : open_campaign(c, assets, *turn_rules);
        // What the window leaves alone keeps the colour of the empty surface: two of them show it.
        ui::Surface surface;
        ui::Surface other;
        surface.set_palette(opened.palette);
        other.set_palette(opened.palette);
        surface.pixels().fill(0);
        other.pixels().fill(1);
        opened.window->draw(surface);
        speed_test::expect_draw_is_still(*opened.window, surface);
        opened.window->draw(other);
        const formats::Palette pal = surface.rgb_palette();
        const std::string bytes = read_all(c.capture);
        const auto png = formats::decode_png(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        int equal = 0;
        int differ = 0;
        render::Point first{-1, -1};
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const render::Point p{x, y};
                const bool ignored =
                    std::ranges::any_of(c.ignore, [p](const render::Rect& r) { return r.contains(p); });
                if (ignored || surface.pixels().at(p) != other.pixels().at(p)) {
                    continue;
                }
                const formats::Rgb rgb = pal.colors[surface.pixels().at(p)];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (png->rgb[at] == rgb.r && png->rgb[at + 1] == rgb.g && png->rgb[at + 2] == rgb.b) {
                    ++equal;
                } else {
                    first = differ == 0 ? p : first;
                    ++differ;
                }
            }
        }
        INFO(c.source << " ship " << c.ship << " vs " << c.capture << ": " << equal << " equal, " << differ
                      << " differ (first at " << first.x << "," << first.y << ")");
        CHECK(differ == 0);
        CHECK(equal > 120000);
        ++checked;
    }
    CHECK(checked > 0);
}
