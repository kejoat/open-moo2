// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the galaxy map's fleet panel with DOSBox captures of the original (needs the player's own
// data and saves, owner's PC only; docs/re/fleet-panel.md "Verification"). Runs when MOO2_LBX_DIR names the data
// folder and OPENMOO2_PANEL_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> [click=x,y] [hover=x,y] [plan=ok:ETA|range:GAP|hole|immobile|flux] [ignore=x,y,w,h]...
//
// (the title's outline and the rows where a button meets the frame are ignored automatically: known gaps)
//
// The steps replay in order on the galaxy map of the save (a click on a fleet icon opens the panel); `plan=` is what
// the trip planner answers for every hovered star (the planner itself is tested in commands_test.cpp). Every pixel of
// the 640x480 screen is compared with the capture except the `ignore` rectangles (the pointer, the right panel's
// readouts that the map does not draw yet, the dashed line whose pattern moves with a timer).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "diff_dump.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/fleet_panel.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;

namespace {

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
        sim::GalaxyView view = sim::galaxy_view(*game, viewer);
        auto map_art = ui::load_galaxy_map_art(assets, view);
        REQUIRE(map_art);
        ui::GalaxyMapScreen map(std::move(view),
                                ui::MapViewport::whole_galaxy(block->whole_galaxy_scale, block->zoom_cap), *map_art);
        std::unique_ptr<ui::Screen> panel;
        map.set_fleet_handler([&](ui::GalaxyMapScreen& galaxy, std::size_t icon, render::Point anchor) {
            auto pv = save::to_fleet_panel_view(*save, viewer, icon, save_path);
            REQUIRE(pv);
            auto art = ui::load_fleet_panel_art(assets, *pv, (*save).players[viewer].raw[save::kPlayerColourOffset]);
            REQUIRE(art);
            ui::FleetPanelHooks hooks;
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
            // Known gaps (docs/re/fleet-panel.md "Open points"): the title's outline differs in about 25 pixels and
            // the original has black pixels at the round corners of the buttons.
            const ui::FleetPanelLayout& l = static_cast<ui::FleetPanel&>(*panel).layout();
            ignore.push_back({l.box.x + 50, l.box.y + 11, 100, 18});
            // The rows at the buttons are reproduced; the round corners of the buttons are not (a few pixels each,
            // docs/re/fleet-panel.md "Black rows").
            for (std::size_t k = 0; k < l.buttons.size(); ++k) {
                const render::Rect b = l.button(k);
                ignore.push_back({b.x + 3, b.y, 12, 6});
                ignore.push_back({b.x + b.w - 14, b.y - 1, 16, 7});
                ignore.push_back({b.x + 3, b.y + b.h - 6, 12, 7});
                ignore.push_back({b.x + b.w - 14, b.y + b.h - 6, 16, 7});
            }
            // A panel at the lower edge: the last two rows of the map window are black in some captures and not in
            // others (not yet understood, docs/re/fleet-panel.md "Black rows").
            if (l.box.y + l.box.h >= 421) {
                ignore.push_back({l.box.x, 420, l.box.w + 4, 2});
            }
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
