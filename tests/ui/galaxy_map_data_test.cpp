// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the galaxy map with DOSBox captures of the original (needs the player's own data and saves,
// owner's PC only; docs/re/galaxy-map.md "Verification"). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_GALAXY_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> [view=scale,x,y] [parallax=x0,y0,x1,y1,x2,y2] [phase=n] [pulse=any]
//                           [ignore=x,y,w,h]... [textonly=1] [relocation=0]
//                           [note=1] [grow=from x,from y,box x,box y,w,h,step]
//
// phase: the animation counter 0..7 of the movement lines (a capture shows one phase; `phase=any` takes the best of the
// eight, for captures whose phase was not recorded). pulse=any: the same for the glow of the red values. view/parallax:
// the map state the capture shows (default: what the original shows after loading the save). ignore: rectangles with
// things the remake does not draw yet that depend on the save (star names, fleets, the mouse pointer). textonly=1: only
// the pixels the star names change (ours drawn with and without names) are compared, for captures with things not drawn
// yet all over the map (the older captures with wormhole lines; the lines are drawn since #222). Otherwise every other
// pixel of the 640x480 screen must be equal. relocation=0: the settings' switch for the relocation lines is off (#259).
// note=1: the box between two turns that follow each other by themselves lies over the map (#259).
// grow=...: step 0..10 of the frame that grows to a box over the map (#259).
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <functional>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/map_values.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/growing_box.hpp"
#include "openmoo2/ui/turn_note.hpp"

using namespace openmoo2;

namespace {

// A comma separated list of numbers.
std::vector<int> numbers(const std::string& text) {
    std::vector<int> out;
    std::stringstream ss(text);
    std::string part;
    while (std::getline(ss, part, ',')) {
        out.push_back(std::stoi(part));
    }
    return out;
}

// True when the pixel lies in one of the ignored rectangles.
bool inside(const std::vector<render::Rect>& rects, render::Point p) {
    for (const render::Rect& r : rects) {
        if (r.contains(p)) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("galaxy map: the static layers equal DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][galaxy][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_GALAXY_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_GALAXY_CASES is not set");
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
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto state = save::to_game_state(*save, save_path);
        REQUIRE(state);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        ui::MapViewport viewport = ui::MapViewport::whole_galaxy(block->whole_galaxy_scale, block->zoom_cap);
        ui::Parallax parallax{};
        std::vector<render::Rect> ignore;
        std::string word;
        bool text_only = false;
        bool turn_note = false;
        std::array<std::int32_t, 7> grow{-1};
        // The capture shows an unknown phase of these animations: each is turned to where it matches best.
        struct Dial {
            std::string name{};
            int steps = 0;
            std::function<void(ui::MapViewport&, int)> set{};
        };
        std::vector<Dial> dials;
        std::optional<std::size_t> panel_fleet;
        std::optional<ui::TripLine> trip;
        while (words >> word) {
            const auto eq = word.find('=');
            REQUIRE(eq != std::string::npos);
            const std::vector<int> v = word.ends_with("=any") ? std::vector<int>{} : numbers(word.substr(eq + 1));
            const std::string key = word.substr(0, eq);
            if (key == "view" && v.size() == 3) {
                viewport.scale = static_cast<std::uint16_t>(v[0]);
                viewport.x = static_cast<std::int16_t>(v[1]);
                viewport.y = static_cast<std::int16_t>(v[2]);
            } else if (key == "parallax" && v.size() == 6) {
                for (std::size_t k = 0; k < 3; ++k) {
                    parallax[k] = {v[2 * k], v[2 * k + 1]};
                }
            } else if (word == "phase=any") {
                dials.push_back(
                    {key, 8, [](ui::MapViewport& m, int k) { m.animation = static_cast<std::uint8_t>(k); }});
            } else if (key == "phase" && v.size() == 1) {
                viewport.animation = static_cast<std::uint8_t>(v[0] & 7);
            } else if (word == "pulse=any") {
                dials.push_back({key, ui::kValuePulseTop + 1,
                                 [](ui::MapViewport& m, int k) { m.value_pulse = static_cast<std::uint8_t>(k); }});
            } else if (key == "pulse" && v.size() == 1) {  // the counter's value at the picture
                viewport.value_pulse = static_cast<std::uint8_t>(v[0]);
            } else if (key == "hole" && v.size() == 1) {
                viewport.black_hole_frame = static_cast<std::uint8_t>(v[0]);
            } else if (word == "hole=any") {
                dials.push_back({key, static_cast<int>(ui::kBlackHoleFrames),
                                 [](ui::MapViewport& m, int k) { m.black_hole_frame = static_cast<std::uint8_t>(k); }});
            } else if (word == "name=any") {
                dials.push_back({key, 8, [](ui::MapViewport& m, int k) {
                                     ui::MapMarks run;
                                     for (int n = 0; n < k; ++n) {
                                         run.take_name(false);
                                     }
                                     m.marks.name = run.name;
                                     m.marks.name_step = run.name_step;
                                 }});
                dials.push_back({"glow", 6, [](ui::MapViewport& m, int k) {
                                     ui::MapMarks run;
                                     for (int n = 0; n < k; ++n) {
                                         run.take_name(true);
                                     }
                                     m.marks.glow = run.glow;
                                     m.marks.glow_step = run.glow_step;
                                 }});
            } else if (word == "icon=any") {
                dials.push_back({key, static_cast<int>(ui::kIconFrames), [](ui::MapViewport& m, int k) {
                                     m.marks.icon_frame.fill(static_cast<std::uint8_t>(k));
                                 }});
            } else if (key == "hover" && v.size() == 1) {
                viewport.marks.hover_star = static_cast<std::size_t>(v[0]);
            } else if (key == "box" && v.size() == 1) {
                viewport.marks.box_star = static_cast<std::size_t>(v[0]);
            } else if (key == "hoverfleet" && v.size() == 1) {  // a number in the icon list
                viewport.marks.hover_fleet = static_cast<std::size_t>(v[0]);
            } else if (key == "panel" && v.size() == 1) {
                panel_fleet = static_cast<std::size_t>(v[0]);
            } else if (key == "trip" && v.size() == 3) {  // from an icon of the list to a star, 1 = green
                trip = ui::TripLine{
                    .icon = static_cast<std::size_t>(v[0]), .star = static_cast<std::size_t>(v[1]), .green = v[2] != 0};
            } else if (word.starts_with("grow=")) {
                viewport.turn_button = false;
                std::stringstream fields(word.substr(5));
                for (std::int32_t& number : grow) {
                    std::string field;
                    std::getline(fields, field, ',');
                    number = std::stoi(field);
                }
            } else if (word == "note=1") {
                turn_note = true;
            } else if (word == "relocation=0") {
                viewport.relocation_lines = false;
            } else if (key == "textonly" && v.size() == 1) {
                text_only = v[0] != 0;
            } else if (key == "ignore" && v.size() == 4) {
                ignore.push_back({v[0], v[1], v[2], v[3]});
            } else {
                FAIL("bad option '" << word << "' in " << cases_file);
            }
        }
        sim::GalaxyView view = sim::galaxy_view(*state, state->current_player, {});
        const auto values = save::to_map_values(*save, view.viewer, rules->research, save_path);
        REQUIRE(values);
        view.values = *values;
        if (panel_fleet) {
            REQUIRE(*panel_fleet < view.fleets.size());
            view.fleets[*panel_fleet].selected = true;
        }
        auto art = ui::load_galaxy_map_art(assets, view);
        REQUIRE(art);
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        const auto differing = [&] {
            ui::Surface probe;
            ui::draw_galaxy_map(probe, **art, view, viewport, parallax, nullptr, trip ? &*trip : nullptr);
            const formats::Palette probe_pal = probe.rgb_palette();
            std::size_t diff = 0;
            for (std::int32_t y = 0; y < 480; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    const formats::Rgb c = probe_pal.colors[probe.pixels().at({x, y})];
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if ((png->rgb[at] != c.r || png->rgb[at + 1] != c.g || png->rgb[at + 2] != c.b) &&
                        !inside(ignore, {x, y})) {
                        ++diff;
                    }
                }
            }
            return diff;
        };
        for (const Dial& dial : dials) {
            std::size_t best_diff = ~std::size_t{0};
            int best = 0;
            for (int k = 0; k < dial.steps; ++k) {
                dial.set(viewport, k);
                if (const std::size_t diff = differing(); diff < best_diff) {
                    best_diff = diff;
                    best = k;
                }
            }
            dial.set(viewport, best);
            WARN(capture_path << ": best " << dial.name << " " << best);
        }
        ui::Surface surface;
        ui::draw_galaxy_map(surface, **art, view, viewport, parallax, nullptr, trip ? &*trip : nullptr);
        if (grow[0] >= 0) {
            ui::draw_growing_frame(surface, {grow[0], grow[1]}, {grow[2], grow[3], grow[4], grow[5]}, grow[6],
                                   save->header.rng_seed);
        }
        if (turn_note) {
            const save::Player& me = save->players[view.viewer];
            auto note = ui::load_turn_note_art(assets, me.race, me.raw[save::kPlayerColourOffset], view.stardate_x10);
            REQUIRE(note);
            ui::draw_turn_note(surface, **note);
        }
        ui::Surface unnamed;
        if (text_only) {
            sim::GalaxyView hidden = view;
            for (sim::StarSight& star : hidden.stars) {
                star.name_tone = sim::NameTone::hidden;
            }
            ui::draw_galaxy_map(unnamed, **art, hidden, viewport, parallax);
        }
        const formats::Palette pal = surface.rgb_palette();
        if (const std::string dump = content::environment_variable("OPENMOO2_GALAXY_DUMP"); !dump.empty()) {
            // Debug aid: our screen as PNG next to the comparison (dump folder + the capture's file name).
            std::vector<std::uint8_t> rgb;
            for (const std::uint8_t index : surface.pixels().pixels()) {
                rgb.insert(rgb.end(), {pal.colors[index].r, pal.colors[index].g, pal.colors[index].b});
            }
            const auto file = content::from_utf8(capture_path).filename().string();
            std::ofstream out(content::from_utf8(dump) / file, std::ios::binary);
            const auto png_bytes = formats::encode_png_rgb(640, 480, rgb);
            out.write(
                reinterpret_cast<const char*>(png_bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
                static_cast<std::streamsize>(png_bytes.size()));
        }
        int equal = 0;
        int ignored = 0;
        int differ = 0;
        render::Point first{-1, -1};
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                    ++equal;
                } else if (inside(ignore, {x, y}) ||
                           (text_only && unnamed.pixels().at({x, y}) == surface.pixels().at({x, y}))) {
                    ++ignored;
                } else {
                    if (differ == 0) {
                        first = {x, y};
                    }
                    ++differ;
                }
            }
        }
        INFO(save_path << " vs " << capture_path << ": " << equal << " equal, " << ignored << " ignored, " << differ
                       << " differ (first at " << first.x << "," << first.y << ")");
        CHECK(differ == 0);
        WARN(capture_path << ": " << equal << " of 307200 pixels equal, " << ignored << " in ignored rectangles");
        ++checked;
    }
    CHECK(checked > 0);
}
