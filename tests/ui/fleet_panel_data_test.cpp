// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the galaxy map's fleet panel with DOSBox captures of the original (needs the player's own
// data and saves, owner's PC only; docs/re/fleet-panel.md "Verification"). Runs when MOO2_LBX_DIR names the data
// folder and OPENMOO2_PANEL_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> [click=x,y] [hover=x,y] [plan=ok:ETA|range:GAP|hole|immobile|flux] [pulse=N]
//                          [width=N] [ignore=x,y,w,h]...
//
// The steps replay in order on the galaxy map of the save (a click on a fleet icon opens the panel); `plan=` is what
// the trip planner answers for every hovered star (the planner itself is tested in commands_test.cpp). Every pixel of
// the 640x480 screen is compared with the capture except the `ignore` rectangles (the pointer, the dashed line whose
// pattern moves with a timer). width: that of the panel opened before, which decides the place. pulse: the counter of
// the glow of the right panel's negative values in the capture.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "diff_dump.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/save/fleet_panel.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/map_values.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;

namespace {

// Parses a point and a move plan of the case file.
render::Point parse_point(const std::string& text) {
    const auto comma = text.find(',');
    return {std::stoi(text.substr(0, comma)), std::stoi(text.substr(comma + 1))};
}

sim::MovePlan parse_plan(const std::string& text) {
    sim::MovePlan p;
    const auto colon = text.find(':');
    const std::string kind = text.substr(0, colon);
    const int value = colon == std::string::npos ? 0 : std::stoi(text.substr(colon + 1));
    if (kind == "ok") {
        p.ok = true;
        p.eta = static_cast<std::uint8_t>(value);
    } else if (kind == "range") {
        p.out_of_range = true;
        p.range_gap = static_cast<std::uint8_t>(value);
    } else if (kind == "hole") {
        p.blocked = true;
    } else if (kind == "immobile") {
        p.no_drive = true;
    } else if (kind == "flux") {
        p.refused = true;
    }
    return p;
}

}  // namespace

// Every status line in the five languages of the player's data, with long numbers and a long name of a star, is whole
// in the Remake's two lines.
TEST_CASE("fleet panel: the status line has room in every language (needs MOO2_LBX_DIR)", "[ui][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto fonts = assets.fonts();
    REQUIRE(fonts);
    int read = 0;
    for (const char* archive : {"HESTRNGS.LBX", "HGSTRNGS.LBX", "HFSTRNGS.LBX", "HSSTRNGS.LBX", "HISTRNGS.LBX"}) {
        const auto bytes = files.entry(archive, 0);
        if (!bytes) {
            continue;  // an edition has only some of them
        }
        auto table = formats::parse_string_table(*bytes, archive);
        REQUIRE(table);
        ++read;
        ui::FleetPanelArt art;
        art.h_strings = std::make_shared<const formats::StringTable>(std::move(*table));
        sim::FleetPanelView view;
        const std::vector<ui::PanelStar> stars{{.name = "Wolkenmeer XII", .explored = true},
                                               {.name = "", .explored = false}};
        std::vector<sim::MovePlan> plans{{.ok = true, .eta = 0},
                                         {.ok = true, .eta = 1},
                                         {.ok = true, .eta = 88},
                                         {.blocked = true},
                                         {.no_drive = true},
                                         {.refused = true},
                                         {.out_of_range = true, .range_gap = 0},
                                         {.out_of_range = true, .range_gap = 1},
                                         {.out_of_range = true, .range_gap = 88}};
        for (const sim::MovePlan& plan : plans) {
            for (const std::size_t star : {std::size_t{0}, std::size_t{1}}) {
                const std::string text = ui::fleet_panel_status(art, view, stars, true, star, plan).text;
                for (const bool large : {false, true}) {
                    const auto fit = ui::fit_panel_status(**fonts, text, ui::panel_status_room(large), true);
                    INFO(archive << ": " << text);
                    std::string together;
                    for (const std::string& line : fit.lines) {
                        CHECK(render::text_width(**fonts, {.font = fit.font, .hspace = fit.spacing}, line) <
                              ui::panel_status_room(large));
                        together += (together.empty() ? "" : " ") + line;
                    }
                    CHECK(together == text);  // nothing is cut
                }
            }
        }
    }
    CHECK(read > 0);
}

TEST_CASE("fleet panel: the panel equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][fleet-panel][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_PANEL_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_PANEL_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules);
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
        std::optional<sim::MovePlan> plan;
        std::shared_ptr<std::int32_t> last_width;
        ui::GalaxyMapScreen::HeldCounters held;
        std::string word;
        while (words >> word) {
            ui::InputEvent e;
            if (word.rfind("click=", 0) == 0) {
                e.type = ui::InputEvent::Type::mouse_move;
                e.pos = parse_point(word.substr(6));
                steps.push_back(e);
                e.type = ui::InputEvent::Type::mouse_down;
                steps.push_back(e);
            } else if (word.rfind("hover=", 0) == 0) {
                e.type = ui::InputEvent::Type::mouse_move;
                e.pos = parse_point(word.substr(6));
                steps.push_back(e);
            } else if (word.rfind("plan=", 0) == 0) {
                plan = parse_plan(word.substr(5));
            } else if (word.rfind("width=", 0) == 0) {
                last_width = std::make_shared<std::int32_t>(std::stoi(word.substr(6)));
            } else if (word.rfind("pulse=", 0) == 0) {
                held.pulse = static_cast<std::uint8_t>(std::stoi(word.substr(6)));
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
        auto game = save::to_game_state(*save, save_path);
        REQUIRE(game);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        const sim::PlayerId viewer = block->current_player;
        sim::GalaxyView view = sim::galaxy_view(*game, viewer, {});
        const auto values = save::to_map_values(*save, viewer, rules->research, save_path);
        REQUIRE(values);
        view.values = *values;
        auto map_art = ui::load_galaxy_map_art(assets, view);
        REQUIRE(map_art);
        ui::GalaxyMapScreen map(std::move(view),
                                ui::MapViewport::whole_galaxy(block->whole_galaxy_scale, block->zoom_cap), *map_art);
        map.hold_counters(held);
        std::unique_ptr<ui::Screen> panel;
        map.set_fleet_handler([&](ui::GalaxyMapScreen& galaxy, std::size_t icon, render::Point anchor) {
            auto pv = save::to_fleet_panel_view(*save, viewer, icon, save_path, {});
            REQUIRE(pv);
            pv->light_as_original();
            auto art = ui::load_fleet_panel_art(assets, *pv, (*save).players[viewer].raw[save::kPlayerColourOffset]);
            REQUIRE(art);
            ui::FleetPanelHooks hooks;
            hooks.last_width = last_width;
            for (const sim::StarSight& s : galaxy.view().stars) {
                hooks.stars.push_back({s.name, s.explored});
            }
            hooks.star_at = [&galaxy](render::Point at) { return galaxy.star_at(at); };
            galaxy.set_selected_fleet(icon);
            hooks.closed = [&galaxy]() { galaxy.set_selected_fleet(std::nullopt); };
            hooks.plan = [&plan](const std::vector<std::uint16_t>&, std::size_t) { return plan; };
            hooks.set_line = [&galaxy, icon](ui::TripLineKind kind, std::size_t star) {
                galaxy.set_trip_line(
                    kind == ui::TripLineKind::none
                        ? std::nullopt
                        : std::optional<ui::TripLine>{ui::TripLine{icon, star, kind == ui::TripLineKind::green}});
            };
            panel = std::make_unique<ui::FleetPanel>(std::move(*pv), std::move(*art), anchor, std::move(hooks));
            return ui::Transition::stay();
        });
        for (const ui::InputEvent& e : steps) {
            if (panel) {
                if (panel->handle(e).kind == ui::Transition::Kind::pop) {
                    panel.reset();  // CLOSE: the map is shown again
                }
            } else {
                map.handle(e);
            }
        }
        ui::Surface surface;
        map.draw(surface);
        if (panel) {
            panel->draw(surface);
        }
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
                if (std::ranges::any_of(ignore, [&](const render::Rect& r) { return r.contains({x, y}); })) {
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
        test::dump_screen_case(capture_path, surface, pal, *png);
        INFO(save_path << " vs " << capture_path << ": " << equal << " equal, " << differ << " differ (first at "
                       << first.x << "," << first.y << ")");
        CHECK(differ == 0);
        CHECK(equal > 150000);
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ");
        ++checked;
    }
    CHECK(checked > 0);
}
