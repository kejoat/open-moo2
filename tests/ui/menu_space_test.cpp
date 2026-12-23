// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The main menu on a wide canvas: the painting whole in the middle, own space beside it, the monitor at the right edge
// (#438).
#include "openmoo2/ui/menu_space.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/screen.hpp"

using namespace openmoo2;

namespace {

constexpr std::int32_t kWidths[]{768, 854, 960, 1138, 1148, 1280};

// Every index another colour, dark ones first.
formats::Palette colours() {
    formats::Palette out;
    for (std::size_t i = 0; i < out.colors.size(); ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        out.colors.at(i) = {v, static_cast<std::uint8_t>(i / 2), static_cast<std::uint8_t>(255 - i)};
    }
    out.colors[0] = {};
    return out;
}

// A made-up painting: dark space with a pattern, brighter in the middle.
render::Framebuffer8 made_up_painting() {
    render::Framebuffer8 out(ui::kScreenSize, 0);
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const bool middle = x >= 90 && x < 550;
            out.put({x, y}, static_cast<std::uint8_t>(middle ? 20 + (x * 7 + y * 3) % 200 : (x * 5 + y * 11) % 17));
        }
    }
    return out;
}

bool equal(const render::Framebuffer8& a, const render::Framebuffer8& b) {
    return a.size() == b.size() && std::ranges::equal(a.pixels(), b.pixels());
}

}  // namespace

TEST_CASE("menu space: painting in the middle, frame at the edges, the same every time", "[ui][wide][menu]") {
    const render::Framebuffer8 painting = made_up_painting();
    const formats::Palette palette = colours();
    CHECK_FALSE(ui::is_known_menu_painting(painting, palette));
    CHECK(equal(ui::make_middle_menu_painting(painting, palette, 640), painting));
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const render::Framebuffer8 wide = ui::make_middle_menu_painting(painting, palette, w);
        REQUIRE(wide.size() == render::Size{w, 480});
        const std::int32_t half = (w - 640) / 2;
        std::int32_t wrong = 0;
        for (std::int32_t y = 88; y < 392; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const std::uint8_t own = painting.at({x, y});
                wrong += x >= 42 && x < 599 && wide.at({half + x, y}) != own ? 1 : 0;
                wrong += x < 38 && wide.at({x, y}) != own ? 1 : 0;
                wrong += x >= 603 && wide.at({w - 640 + x, y}) != own ? 1 : 0;
            }
        }
        CHECK(wrong == 0);
        for (const std::int32_t y : {0, 20, 460, 479}) {  // the corners of the frame
            CHECK(wide.at({30, y}) == painting.at({30, y}));
            CHECK(wide.at({w - 30, y}) == painting.at({610, y}));
        }
        CHECK(equal(wide, ui::make_middle_menu_painting(painting, palette, w)));
    }
}

TEST_CASE("menu space: a wider canvas shows more of the same sky", "[ui][wide][menu]") {
    const render::Framebuffer8 painting = made_up_painting();
    const formats::Palette palette = colours();
    const render::Framebuffer8 narrow = ui::make_middle_menu_painting(painting, palette, 854);
    const render::Framebuffer8 wide = ui::make_middle_menu_painting(painting, palette, 1280);
    std::int32_t other = 0;
    for (std::int32_t y = 88; y < 280; ++y) {  // beside the painting at the right, above the station's arm
        for (std::int32_t d = 0; d < 100; ++d) {
            other += narrow.at({107 + 599 + d, y}) == wide.at({320 + 599 + d, y}) ? 0 : 1;
        }
    }
    CHECK(other == 0);
}

TEST_CASE("menu space: planet and moon stay between frame and painting at every width", "[ui][wide][menu]") {
    for (std::int32_t w = 640; w <= 1280; w += 2) {
        CAPTURE(w);
        const ui::MenuWorlds worlds = ui::menu_worlds(w);
        const std::int32_t half = (w - 640) / 2;
        CHECK(worlds.planet.empty() == (half < 48));
        CHECK(worlds.moon.empty() == (half < 48));
        for (const render::Rect& r : {worlds.planet, worlds.moon}) {
            if (!r.empty()) {
                CHECK(r.x >= 36);  // the square is rounded up by a pixel or two, the ball itself begins at 38
                CHECK(r.x + r.w <= half + 42);
                CHECK(r.y >= 42);
                CHECK(r.y + r.h < 438);
            }
        }
        CHECK(intersect(worlds.planet, worlds.moon).empty());
    }
}

TEST_CASE("menu monitor: what differs goes to the right edge, with the equal pixels it encloses", "[ui][wide][menu]") {
    const render::Framebuffer8 painting(ui::kScreenSize, 3);
    render::Framebuffer8 picture = painting;
    picture.fill_rect({500, 200, 140, 60}, 9);
    picture.fill_rect({520, 220, 10, 10}, 3);  // the same colour as the painting by chance
    picture.fill_rect({560, 200, 5, 30}, 3);   // open at the top: background
    render::Framebuffer8 wide({854, 480}, 1);
    ui::put_menu_monitor(wide, painting, picture);
    CHECK(wide.at({714 - 1, 210}) == 1);
    CHECK(wide.at({714, 210}) == 9);
    CHECK(wide.at({853, 259}) == 9);
    CHECK(wide.at({214 + 525, 225}) == 3);
    CHECK(wide.at({214 + 562, 210}) == 1);
    CHECK(wide.at({500, 210}) == 1);  // nothing at its old place
}

TEST_CASE("menu space: the player's painting is the known one, for menu and load list (needs MOO2_LBX_DIR)",
          "[ui][wide][menu][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto menu = ui::load_main_menu_art(assets);
    REQUIRE(menu);
    const auto list = ui::load_game_menu_art(assets, true);
    REQUIRE(list);
    ui::Surface bare;
    bare.set_palette((*menu)->base_palette);
    REQUIRE((*menu)->palette_part);
    bare.apply(*(*menu)->palette_part);
    bare.draw(*(*menu)->backdrop, {0, 0});
    CHECK(ui::is_known_menu_painting(bare.pixels(), bare.rgb_palette()));
    ui::Surface behind_list;
    behind_list.set_palette((*list)->palette);
    REQUIRE((*list)->backdrop_palette);
    behind_list.apply(*(*list)->backdrop_palette);
    REQUIRE((*list)->bare_backdrop);
    behind_list.draw(*(*list)->bare_backdrop, {0, 0});
    CHECK(ui::is_known_menu_painting(behind_list.pixels(), behind_list.rgb_palette()));
    // The wide menu: title and ships whole in the middle, the monitor with its buttons at the right edge.
    ui::MainMenuScreen screen(*menu, nullptr);
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        ui::Surface original;
        ui::draw_main_menu(original, **menu, screen.state());
        ui::Surface wide;
        wide.set_width(w);
        screen.set_canvas_width(w);
        screen.draw(wide);
        const std::int32_t half = (w - 640) / 2;
        std::int32_t wrong = 0;
        for (std::int32_t y = 45; y < 430; ++y) {
            for (std::int32_t x = 42; x < 380; ++x) {
                wrong += wide.pixels().at({half + x, y}) == original.pixels().at({x, y}) ? 0 : 1;
            }
        }
        CHECK(wrong == 0);
        wrong = 0;
        for (std::int32_t y = 155; y < 325; ++y) {
            for (std::int32_t x = 400; x < 640; ++x) {
                wrong += wide.pixels().at({w - 640 + x, y}) == original.pixels().at({x, y}) ? 0 : 1;
            }
        }
        CHECK(wrong == 0);
    }
}
