// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the star system popup with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/star-system-popup.md "Verification"). Runs when MOO2_LBX_DIR names the data folder
// and OPENMOO2_POPUP_CASES a local text file with one case per line:
//
//   <save.GAM> <star number> <star screen x> <star screen y> <capture.png> [ignore=x,y,w,h]... [maxdiff=n]
//                                                                          [hover=planet index] [ship=strip index]
//                                                                          [gate=gate index] [only=x,y,w,h]
//                                                                          [counter=n] [phases] [arrival]
//
// `arrival` is the arrival report (title = E string 456 with the star's name, box centred; the star position is
// unused). `hover` draws the hover state of that planet (index in the drawing order), `ship` / `gate` the tooltip of
// that strip or gate icon; `only` limits the comparison to a rectangle (the info box of a hover capture: the pointer
// and the turning planets are elsewhere). The pulse of the brackets and the frame of a hovered fleet icon are arbitrary
// at the time of a capture: every phase is tried (unless `only` limits the comparison to the tooltip); `counter` fixes
// the planets' frame counter (from an earlier run) so that the phases can be searched alone; `phases` searches the
// bracket and icon phases although `only` limits the comparison (a rectangle round the planet and its brackets).
//
// The box is drawn on a sentinel surface (main-screen palette) and every pixel it writes is compared with the capture.
// The rotation phase of the planets is an arbitrary value of the original's global frame counter, so the test tries
// every counter that gives a different set of planet frames and keeps the best; `ignore` rectangles hold what the
// remake does not draw yet (fleet icons, texts of the hover state, the description paragraph), `maxdiff` allows a
// number of differing pixels (the planet colours of a system with more than 64 distinct colours come from the
// original's quantiser, which is not reproduced).
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/star_system_popup.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint8_t kSentinel = 0xFF;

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

TEST_CASE("star system popup: the box equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][popup][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_POPUP_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_POPUP_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    auto base = assets.font_palette(0);
    REQUIRE(base);
    auto frame_pic = assets.picture("BUFFER0.LBX", 0);
    REQUIRE(frame_pic);
    formats::Vga6Palette main_palette = (*base)->colours;
    if ((*frame_pic)->palette) {
        const auto& part = *(*frame_pic)->palette;
        for (std::size_t i = 0; i < part.colours.size(); ++i) {
            main_palette[part.start + i] = part.colours[i];
        }
    }
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string save_path;
        std::string capture_path;
        unsigned star = 0;
        int sx = 0;
        int sy = 0;
        words >> save_path >> star >> sx >> sy >> capture_path;
        std::vector<render::Rect> ignore;
        int max_diff = 0;
        ui::PopupHover hover;
        std::optional<render::Rect> only;
        std::optional<std::uint32_t> fixed_counter;
        bool try_phases = false;
        bool arrival = false;
        std::string word;
        while (words >> word) {
            if (word == "arrival") {
                arrival = true;
                continue;
            }
            if (word.rfind("hover=", 0) == 0) {
                hover.planet = static_cast<std::size_t>(std::stoi(word.substr(6)));
                continue;
            }
            if (word == "phases") {
                try_phases = true;
                continue;
            }
            if (word.rfind("counter=", 0) == 0) {
                fixed_counter = static_cast<std::uint32_t>(std::stoi(word.substr(8)));
                continue;
            }
            if (word.rfind("ship=", 0) == 0) {
                hover.ship = static_cast<std::size_t>(std::stoi(word.substr(5)));
                continue;
            }
            if (word.rfind("gate=", 0) == 0) {
                hover.gate = static_cast<std::size_t>(std::stoi(word.substr(5)));
                continue;
            }
            if (word.rfind("only=", 0) == 0) {
                std::stringstream numbers(word.substr(5));
                std::string part;
                std::vector<int> v;
                while (std::getline(numbers, part, ',')) {
                    v.push_back(std::stoi(part));
                }
                REQUIRE(v.size() == 4);
                only = render::Rect{v[0], v[1], v[2], v[3]};
                continue;
            }
            if (word.rfind("maxdiff=", 0) == 0) {
                max_diff = std::stoi(word.substr(8));
                continue;
            }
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
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto view = save::to_star_system_view(*save, static_cast<std::uint16_t>(star), block->current_player, save_path,
                                              sim::ViewOptions{});
        REQUIRE(view);
        {
            auto state = save::to_game_state(*save, save_path);
            REQUIRE(state);
            sim::fill_system_fleets(*view, sim::galaxy_view(*state, block->current_player, {}));
        }
        ui::PopupOptions options;
        if (arrival) {
            auto estrings = assets.e_strings();
            REQUIRE(estrings);
            auto format = (*estrings)->at(456);
            REQUIRE(format);
            const std::string text{*format};
            INFO("E 455 = " << text);
            const auto at = text.find("%s");
            REQUIRE(at != std::string::npos);
            options.title_override = text.substr(0, at) + view->name + text.substr(at + 2);
        }
        auto art = ui::load_star_system_popup_art(assets, *view, ui::PopupLayout::popup, options);
        REQUIRE(art);
        const render::Point origin = arrival ? ui::kArrivalReportOrigin : ui::popup_origin({sx, sy});
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        std::uint32_t best_counter = 0;
        int best_differ = -1;
        int best_equal = 0;
        render::Point first{-1, -1};
        const std::uint32_t tries = (*art)->explored && !fixed_counter ? 1600 : 1;
        const std::uint32_t phases =
            (hover.planet || hover.ship) && (!only || try_phases) ? 56 : 1;  // lcm of 7 and 8 frames
        std::uint32_t best_phase = 0;
        for (std::uint32_t counter = 0; counter < tries * phases; ++counter) {
            ui::Surface surface;
            surface.set_palette(main_palette);
            surface.pixels().fill(kSentinel);
            ui::PopupHover h = hover;
            h.bracket_frame = (counter / tries) % 7;
            h.icon_frame = (counter / tries) % 8;
            ui::draw_star_system_popup(surface, **art, origin, fixed_counter.value_or(counter % tries), h);
            const formats::Palette pal = surface.rgb_palette();
            int equal = 0;
            int differ = 0;
            render::Point first_here{-1, -1};
            for (std::int32_t y = origin.y; y < origin.y + ui::kPopupSize.h; ++y) {
                for (std::int32_t x = origin.x; x < origin.x + ui::kPopupSize.w; ++x) {
                    const std::uint8_t index = surface.pixels().at({x, y});
                    if (index == kSentinel || inside(ignore, {x, y}) || (only && !only->contains({x, y}))) {
                        continue;
                    }
                    const formats::Rgb c = pal.colors[index];
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                        ++equal;
                    } else {
                        if (differ == 0) {
                            first_here = {x, y};
                        }
                        ++differ;
                    }
                }
            }
            if (best_differ < 0 || differ < best_differ) {
                best_differ = differ;
                best_equal = equal;
                best_counter = fixed_counter.value_or(counter % tries);
                best_phase = counter / tries;
                first = first_here;
            }
        }
        INFO(save_path << " star " << star << " vs " << capture_path << ": counter " << best_counter << ", "
                       << best_equal << " equal, " << best_differ << " differ (first at " << first.x << "," << first.y
                       << ")");
        if (!content::environment_variable("OPENMOO2_POPUP_DUMP").empty()) {
            ui::Surface surface;
            surface.set_palette(main_palette);
            surface.pixels().fill(kSentinel);
            ui::PopupHover h = hover;
            h.bracket_frame = best_phase % 7;
            h.icon_frame = best_phase % 8;
            ui::draw_star_system_popup(surface, **art, origin, best_counter, h);
            const formats::Palette pal = surface.rgb_palette();
            int shown = 0;
            for (std::int32_t y = origin.y; y < origin.y + ui::kPopupSize.h && shown < 80; ++y) {
                for (std::int32_t x = origin.x; x < origin.x + ui::kPopupSize.w && shown < 80; ++x) {
                    const std::uint8_t index = surface.pixels().at({x, y});
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if (index != kSentinel && !inside(ignore, {x, y}) && (!only || only->contains({x, y})) &&
                        (png->rgb[at] != pal.colors[index].r || png->rgb[at + 1] != pal.colors[index].g ||
                         png->rgb[at + 2] != pal.colors[index].b)) {
                        ++shown;
                        WARN("diff " << x << "," << y << " idx " << int(index) << " ours " << int(pal.colors[index].r)
                                     << "," << int(pal.colors[index].g) << "," << int(pal.colors[index].b)
                                     << " capture " << int(png->rgb[at]) << "," << int(png->rgb[at + 1]) << ","
                                     << int(png->rgb[at + 2]));
                    }
                }
            }
        }
        CHECK(best_differ <= max_diff);
        CHECK(best_equal > (only ? 500 : 10000));
        WARN(capture_path << ": counter " << best_counter << " phase " << best_phase << ", " << best_equal
                          << " pixels equal, " << best_differ << " differ, first at " << first.x << "," << first.y);
        ++checked;
    }
    CHECK(checked > 0);
}
