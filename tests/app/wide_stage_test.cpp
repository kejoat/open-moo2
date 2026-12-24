// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which runs use the width of the window and what the window's picture is made of (docs/design/widescreen.md).
#include "../../src/app/src/wide_stage.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "openmoo2/ui/invader_room_screen.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/news_screen.hpp"
#include "openmoo2/ui/screen_chain.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// Parses a command line.
app::ParseResult parse(std::vector<std::string_view> args) {
    return app::parse_options(args);
}

// The presentation for these options, setting and window size.
render::Presentation layout(const app::Options& o, Widescreen setting, render::Size window) {
    return render::compute_presentation(window, app::run_scaling(o, setting));
}

}  // namespace

TEST_CASE("widescreen: the command line option", "[app][options][wide]") {
    CHECK(parse({"--canvas-width", "854"}).options.canvas_width == 854);
    CHECK(parse({"--canvas-width", "window"}).options.canvas_from_window);
    for (const std::string_view bad : {"853", "638", "16386", "x", "-640"}) {
        CHECK(parse({"--canvas-width", bad}).error.find(bad) != std::string::npos);
    }
    CHECK(parse({"--canvas-width", "854", "--classic"}).error.find("--classic") != std::string::npos);
    CHECK(parse({"--canvas-width", "1706"}).options.canvas_width == 1706);  // screens end at 1280, stars around
}

TEST_CASE("height of the canvas: the command line option", "[app][options][tall]") {
    const app::ParseResult both = parse({"--canvas-width", "854", "--canvas-height", "525"});
    CHECK(both.error.empty());
    CHECK(both.options.canvas_height == 525);
    for (const std::string_view bad : {"479", "16385", "x", "-540"}) {
        CHECK(parse({"--canvas-width", "854", "--canvas-height", bad}).error.find(bad) != std::string::npos);
    }
    CHECK(parse({"--canvas-height", "540"}).error.find("--canvas-width") != std::string::npos);
    CHECK(parse({"--canvas-width", "window", "--canvas-height", "540"}).error.find("--canvas-width") !=
          std::string::npos);
    CHECK(parse({"--classic", "--canvas-height", "540"}).error.find("--classic") != std::string::npos);
}

TEST_CASE("height of the canvas: only with the test option, never in Classic", "[app][scaling][tall]") {
    const auto canvas = [](const app::Options& o, Widescreen setting, render::Size window) {
        return app::wide_canvas(o, setting, layout(o, setting, window));
    };
    app::Options fixed;
    fixed.headless = true;
    fixed.canvas_width = 1706;
    fixed.canvas_height = 720;
    CHECK(layout(fixed, Widescreen::off, {640, 480}).logical == render::Size{1706, 720});
    CHECK(canvas(fixed, Widescreen::off, {640, 480}) == render::Size{1706, 720});
    app::Options window_run;
    window_run.headless = true;
    window_run.canvas_from_window = true;
    CHECK(canvas(window_run, Widescreen::crisp, {1920, 1080}) == render::Size{960, 540});
    CHECK(canvas(window_run, Widescreen::fill, {1920, 1080}) == render::Size{854, 480});

    // A screen that fills the height by its scale has 480 rows, also where the others would get more.
    for (const render::Size window : {render::Size{1920, 1080}, render::Size{1920, 1200}, render::Size{1680, 1050}}) {
        CAPTURE(window.w, window.h);
        const render::Presentation menu =
            render::compute_presentation(window, app::run_scaling(window_run, Widescreen::crisp, true));
        CHECK(menu.logical.h == 480);
        CHECK(app::wide_canvas(window_run, Widescreen::crisp, menu).h == 480);
    }

    app::Options classic;
    classic.presentation = app::Presentation::classic;
    for (const render::Size window : {render::Size{1920, 1080}, render::Size{1920, 1200}, render::Size{3840, 2160},
                                      render::Size{640, 480}, render::Size{800, 1200}}) {
        for (const Widescreen setting : {Widescreen::off, Widescreen::crisp, Widescreen::fill}) {
            CAPTURE(window.w, window.h, static_cast<int>(setting));
            CHECK(canvas({}, setting, window).h == 480);    // a player's window: until every screen has its cuts
            for (const bool from_window : {false, true}) {  // the command line refuses it; it would change nothing
                classic.canvas_from_window = from_window;
                classic.canvas_width = from_window ? 0 : 960;
                classic.canvas_height = from_window ? 0 : 540;
                CHECK(canvas(classic, setting, window) == render::Size{640, 480});
                CHECK(layout(classic, setting, window) ==
                      render::compute_presentation(window, app::scaling_for(app::Presentation::classic)));
            }
        }
    }
}

TEST_CASE("widescreen: who gets more than 640 columns", "[app][scaling][wide]") {
    const render::Size window{1920, 1080};
    app::Options o;  // a player's run
    CHECK(layout(o, Widescreen::crisp, window).logical == render::Size{960, 540});
    CHECK(app::wide_canvas(o, Widescreen::crisp, layout(o, Widescreen::crisp, window)).w == 960);
    CHECK(app::wide_canvas(o, Widescreen::fill, layout(o, Widescreen::fill, window)).w == 854);
    // Off: 640x480 with bars, as large as whole pixels allow, as in Classic.
    for (const auto& [size, zoom] : {std::pair{window, 2}, std::pair{render::Size{1280, 960}, 2},
                                     std::pair{render::Size{2560, 1440}, 3}, std::pair{render::Size{3840, 2160}, 4}}) {
        CAPTURE(size.w, size.h);
        const render::Presentation off = layout(o, Widescreen::off, size);
        CHECK(off.logical == render::Size{640, 480});
        CHECK(off.scale == zoom);
        CHECK(off == render::compute_presentation(size, app::scaling_for(app::Presentation::classic)));
    }
    CHECK(app::wide_canvas(o, Widescreen::off, layout(o, Widescreen::off, window)).w == 640);

    app::Options classic;
    classic.presentation = app::Presentation::classic;
    CHECK(layout(classic, Widescreen::fill, window).logical == render::Size{640, 480});
    CHECK_FALSE(app::uses_wide_stage(classic, Widescreen::fill));

    // Scripted runs: 640x480 whatever the setting says, unless asked.
    app::Options scripted;
    scripted.headless = true;
    CHECK_FALSE(app::uses_wide_stage(scripted, Widescreen::crisp));
    scripted = {};
    scripted.snap = "a.png";
    CHECK_FALSE(app::uses_wide_stage(scripted, Widescreen::crisp));
    scripted = {};
    scripted.input_script = "s.txt";
    CHECK_FALSE(app::uses_wide_stage(scripted, Widescreen::crisp));
    scripted.canvas_from_window = true;
    CHECK(app::uses_wide_stage(scripted, Widescreen::crisp));
    CHECK_FALSE(app::uses_wide_stage(scripted, Widescreen::off));
    scripted.canvas_from_window = false;
    scripted.canvas_width = 1120;
    CHECK(layout(scripted, Widescreen::off, window).logical == render::Size{1120, 480});
    CHECK(app::wide_canvas(scripted, Widescreen::off, layout(scripted, Widescreen::off, window)).w == 1120);
}

TEST_CASE("widescreen: the main menu fills the height, buttons and pointer follow", "[app][scaling][wide][menu]") {
    app::Options player;
    app::Options classic;
    classic.presentation = app::Presentation::classic;
    // The canvas of the menu in some windows; the other screens keep their whole numbers.
    for (const auto& [window, columns] :
         {std::pair{render::Size{1920, 1200}, 768}, std::pair{render::Size{1920, 1080}, 854},
          std::pair{render::Size{2560, 1440}, 854}, std::pair{render::Size{5120, 2160}, 1138},
          std::pair{render::Size{3440, 1440}, 1148}, std::pair{render::Size{2560, 1080}, 1138}}) {
        CAPTURE(window.w, window.h);
        const render::Presentation menu =
            render::compute_presentation(window, app::run_scaling(player, Widescreen::crisp, true));
        CHECK(menu.logical == render::Size{columns, 480});
        CHECK(menu.dest.h == window.h);
        CHECK(menu.dest.w >= window.w);
        CHECK(render::compute_presentation(window, app::run_scaling(player, Widescreen::crisp)) ==
              layout(player, Widescreen::crisp, window));
        // Classic and the setting "off" never change their scale.
        CHECK(render::compute_presentation(window, app::run_scaling(classic, Widescreen::fill, true)) ==
              layout(classic, Widescreen::fill, window));
        CHECK(render::compute_presentation(window, app::run_scaling(player, Widescreen::off, true)) ==
              layout(player, Widescreen::off, window));
        // Every button is hit in its middle and corners.
        const std::int32_t left = ui::kMenuButtonX + ui::MainMenuPlaces::for_width(columns).menu_x();
        for (const std::int32_t top : ui::kMenuButtonY) {
            for (const render::Point p :
                 {render::Point{left, top}, render::Point{left + 152, top}, render::Point{left, top + 21},
                  render::Point{left + 152, top + 21}, render::Point{left + 76, top + 11}}) {
                CHECK(render::window_to_logical(menu, render::logical_to_window(menu, p)) == p);
            }
        }
    }
}

TEST_CASE("main menu: which runs begin with its opening", "[app][options][menu]") {
    app::Options o;
    CHECK(app::plays_menu_opening(o));
    o.skip_intro = true;  // the videos only, as in the original
    CHECK(app::plays_menu_opening(o));
    o.headless = true;
    CHECK_FALSE(app::plays_menu_opening(o));
    o.skip_intro = false;
    CHECK(app::plays_menu_opening(o));
}

TEST_CASE("widescreen: the screen in the middle, darkened stars around it, the pointer on top", "[app][scene][wide]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-wide-stage"));
    ui::Assets assets(files);
    ui::Backdrop backdrop;
    backdrop.load(assets);
    ui::Surface surface;
    formats::Vga6Palette white{};
    white.fill({63, 63, 63});
    surface.set_palette(white);
    app::WideStage stage;
    const auto red = [](const render::Rgba32Image& p, render::Point at) {
        return p.bytes[static_cast<std::size_t>(at.y) * p.pitch() + static_cast<std::size_t>(at.x) * 4];
    };
    CHECK(app::picture_origin({960, 540}, {640, 480}) == render::Point{160, 30});
    CHECK(app::picture_origin({960, 540}, {960, 480}) == render::Point{0, 30});
    CHECK(app::picture_origin({961, 541}, {960, 540}) == render::Point{0, 0});
    {
        const render::Rgba32Image& p = stage.compose(surface, {960, 540}, &backdrop, 10, std::nullopt);
        CHECK(p.size == render::Size{960, 540});
        CHECK(red(p, {160, 30}) == 255);
        CHECK(red(p, {799, 509}) == 255);
        CHECK(red(p, {159, 30}) == 0);
        CHECK(red(p, {800, 509}) == 0);
        CHECK(red(p, {30, 30}) > 0);  // a star of the field, darker than its colour (10 * 255 / 63)
        CHECK(red(p, {30, 30}) < 40);
        CHECK(p.bytes[3] == 255);
    }
    // Half faded: the screen and the stars around it.
    CHECK(red(stage.compose(surface, {960, 540}, &backdrop, 5, std::nullopt), {160, 30}) < 130);
    CHECK(red(stage.compose(surface, {960, 540}, &backdrop, 0, std::nullopt), {30, 30}) == 0);
    // Without a star field: black.
    CHECK(red(stage.compose(surface, {960, 540}, nullptr, 10, std::nullopt), {30, 30}) == 0);

    formats::PaletteEntry images{};
    images.cursors[0].fill(1);
    const app::WideStage::Pointer pointer{&images, 1, {4, 5}};
    const render::Rgba32Image& p = stage.compose(surface, {960, 540}, &backdrop, 10, pointer);
    CHECK(red(p, {4, 5}) == 255);  // the pointer is visible outside the screen too
    CHECK(red(p, {3, 5}) == 0);
}

TEST_CASE("height of the canvas: a tall picture fills the stage", "[app][tall]") {
    ui::Surface surface;
    surface.set_size({960, 525});
    formats::Vga6Palette white{};
    white.fill({63, 63, 63});
    surface.set_palette(white);
    app::WideStage stage;
    const auto red = [](const render::Rgba32Image& p, render::Point at) {
        return p.bytes[static_cast<std::size_t>(at.y) * p.pitch() + static_cast<std::size_t>(at.x) * 4];
    };
    const render::Rgba32Image& full = stage.compose(surface, {960, 525}, nullptr, 10, std::nullopt);
    CHECK(red(full, {0, 0}) == 255);
    CHECK(red(full, {959, 524}) == 255);
    // On a larger stage it stands in the middle, black around it without a star field.
    const render::Rgba32Image& middle = stage.compose(surface, {1000, 545}, nullptr, 10, std::nullopt);
    CHECK(red(middle, {20, 10}) == 255);
    CHECK(red(middle, {979, 534}) == 255);
    CHECK(red(middle, {20, 9}) == 0);
    CHECK(red(middle, {20, 535}) == 0);
}

TEST_CASE("backdrop: darkest beside the screen", "[ui][wide]") {
    CHECK(ui::backdrop_brightness(1) < ui::backdrop_brightness(12));
    CHECK(ui::backdrop_brightness(12) < ui::backdrop_brightness(24));
    CHECK(ui::backdrop_brightness(24) == ui::backdrop_brightness(500));
    CHECK(ui::backdrop_brightness(500) < 100);
}

TEST_CASE("widescreen: a painting is surrounded by its mirror image, which gets dark", "[app][wide]") {
    ui::Surface surface;
    formats::Vga6Palette grey{};
    for (std::size_t i = 0; i < 64; ++i) {
        grey[i] = {static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i)};
    }
    surface.set_palette(grey);
    render::Framebuffer8 painting({640, 480}, 63);
    painting.fill_rect({10, 0, 1, 480}, 0);  // a dark line in column 10, and one ten columns from the right edge
    painting.fill_rect({629, 0, 1, 480}, 0);
    app::WideStage stage;
    const render::Rgba32Image& p = stage.compose(surface, {1280, 480}, nullptr, 10, std::nullopt, &painting);
    const auto red = [&p](std::int32_t x) { return int{p.bytes[static_cast<std::size_t>(x) * 4]}; };
    CHECK(red(400) == 0);    // the surface itself, not the painting
    CHECK(red(319) == 255);  // full light beside the painting
    CHECK(red(960) == 255);
    CHECK(red(309) == 0);  // the mirrored lines
    CHECK(red(970) == 0);
    CHECK(red(200) == red(1079));
    CHECK(red(200) < red(300));
    CHECK(red(200) > 0);
    CHECK(red(79) == 0);  // dark after 240 pixels
    CHECK(app::mirror_brightness(1) == 100);
    CHECK(app::mirror_brightness(241) == 0);
    CHECK(app::mirror_brightness(5000) == 0);
}

TEST_CASE("height of the canvas: a painting goes on above and below, or only below", "[app][tall]") {
    ui::Surface surface;
    formats::Vga6Palette grey{};
    for (std::size_t i = 0; i < 64; ++i) {
        grey[i] = {static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i)};
    }
    surface.set_palette(grey);
    render::Framebuffer8 painting({640, 480}, 63);
    painting.fill_rect({0, 10, 640, 1}, 0);  // a dark line in row 10, and one twenty rows from the lower edge
    painting.fill_rect({0, 459, 640, 1}, 0);
    app::WideStage stage;
    const auto red = [&](std::int32_t y) {
        const render::Rgba32Image& p = stage.compose(surface, {640, 600}, nullptr, 10, std::nullopt);
        return int{p.bytes[static_cast<std::size_t>(y) * p.pitch()]};
    };
    CHECK(red(0) == 0);  // no painting: black
    const auto column = [&](bool at_top) {
        const render::Rgba32Image& p = stage.compose(surface, {640, 600}, nullptr, 10, std::nullopt, &painting, at_top);
        std::vector<int> out;
        for (std::int32_t y = 0; y < 600; ++y) {
            out.push_back(int{p.bytes[static_cast<std::size_t>(y) * p.pitch()]});
        }
        return out;
    };
    // The surface is dark, so all light comes from the mirror image.
    const std::vector<int> middle = column(false);
    CHECK(middle[59] == 255);
    CHECK(middle[49] == 0);  // the mirrored line
    CHECK(middle[60] == 0);
    CHECK(middle[539] == 0);
    CHECK(middle[540] == 255);
    CHECK(middle[560] == 0);
    CHECK(middle[0] < middle[48]);
    const std::vector<int> top = column(true);
    CHECK(top[0] == 0);  // the painting itself begins here
    CHECK(top[479] == 0);
    CHECK(top[480] == 255);
    CHECK(top[500] == 0);
    CHECK(top[599] < top[501]);
    CHECK(top[599] > 0);
    // The pointer finds the painting where it is drawn; other pictures stay in the middle.
    CHECK(app::picture_origin({960, 600}, {640, 480}, true) == render::Point{160, 0});
    CHECK(app::picture_origin({960, 600}, {640, 480}) == render::Point{160, 60});
}

TEST_CASE("height of the canvas: the council and the news stand at the top, the audience in the middle",
          "[app][tall]") {
    const auto at_top = [](std::unique_ptr<ui::Screen> screen) {
        ui::ScreenStack stack;
        stack.set_canvas({960, 600});
        stack.push(std::move(screen));
        return stack.side_picture_at_top();
    };
    CHECK_FALSE(ui::ScreenStack{}.side_picture_at_top());
    CHECK(at_top(std::make_unique<ui::NewsScreen>(std::make_shared<ui::NewsArt>(), true)));
    CHECK(at_top(std::make_unique<ui::CouncilScreen>(sim::CouncilView{}, std::make_shared<ui::CouncilArt>(),
                                                     ui::CouncilScreen::Outcome{}, ui::CouncilScreen::Done{})));
    CHECK_FALSE(at_top(std::make_unique<ui::InvaderRoomScreen>(std::make_shared<ui::InvaderRoomArt>())));
    // As one of several screens in a row (the end of a turn).
    std::vector<ui::ScreenChain::Stage> stages;
    stages.emplace_back([] { return std::make_unique<ui::NewsScreen>(std::make_shared<ui::NewsArt>(), true); });
    CHECK(at_top(std::make_unique<ui::ScreenChain>(std::move(stages))));
}
