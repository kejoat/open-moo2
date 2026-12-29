// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which runs use the width of the window and what the window's picture is made of (docs/design/widescreen.md).
#include "../../src/app/src/wide_stage.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <numeric>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "openmoo2/ui/human_answer_screen.hpp"
#include "openmoo2/ui/invader_room_screen.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/news_screen.hpp"
#include "openmoo2/ui/pointer.hpp"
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

TEST_CASE("height of the canvas: a player's window as a test run, never in Classic", "[app][scaling][tall]") {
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
    for (const app::Options& o : {app::Options{}, window_run}) {
        CHECK(canvas(o, Widescreen::crisp, {1920, 1080}) == render::Size{960, 540});
        CHECK(canvas(o, Widescreen::crisp, {1920, 1200}) == render::Size{960, 600});
        CHECK(canvas(o, Widescreen::crisp, {1680, 1050}) == render::Size{840, 526});
        CHECK(canvas(o, Widescreen::crisp, {1600, 900}) == render::Size{854, 480});
        CHECK(canvas(o, Widescreen::crisp, {5120, 2160}) == render::Size{1280, 540});
        CHECK(canvas(o, Widescreen::crisp, {5120, 1440}) == render::Size{1280, 480});
        CHECK(canvas(o, Widescreen::fill, {1920, 1080}) == render::Size{854, 480});
        CHECK(canvas(o, Widescreen::fill, {1920, 1200}) == render::Size{768, 480});
    }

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
            if (setting == Widescreen::off) {
                CHECK(canvas({}, setting, window) == render::Size{640, 480});
            }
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

TEST_CASE("widescreen: the rail of a painted scene has its ornament once and no step (#618)", "[ui][wide]") {
    std::array<int, 480> shown{};
    std::int32_t before = ui::rail_row(0, 480);
    for (std::int32_t y = 0; y < 480; ++y) {
        const std::int32_t row = ui::rail_row(y, 480);
        REQUIRE(row >= 66);  // never a corner of the map's frame
        REQUIRE(row <= 405);
        REQUIRE(std::abs(row - before) <= 1);
        before = row;
        ++shown[static_cast<std::size_t>(row)];
    }
    CHECK(ui::rail_row(240, 480) == 210);
    CHECK(std::all_of(shown.begin() + 118, shown.begin() + 303, [](int n) { return n == 1; }));
}

TEST_CASE("widescreen: a painted scene stands in a frame before the star field (#618)", "[app][wide][tall]") {
    // The map's frame with a rail whose columns have the colours 20 .. 41.
    const std::filesystem::path dir = test::make_galaxy_data("openmoo2-wide-stage-rails");
    test::RleFrame rail(0);
    test::Bytes columns(22);
    std::iota(columns.begin(), columns.end(), std::uint8_t{20});
    for (int row = 0; row < 480; ++row) {
        rail.run(0, columns);
        if (row < 479) {
            rail.down(1);
        }
    }
    test::write_galaxy_file(dir / "BUFFER0.LBX", test::make_lbx({test::make_picture(640, 480, {rail.done()})}));
    content::DataFiles files(dir);
    ui::Assets assets(files);
    ui::Backdrop backdrop;
    backdrop.load(assets);
    ui::Surface surface;
    formats::Vga6Palette white{};
    white.fill({63, 63, 63});
    surface.set_palette(white);
    app::WideStage stage;
    const auto red = [](const render::Rgba32Image& p, std::int32_t x, std::int32_t y) {
        return int{p.bytes[static_cast<std::size_t>(y) * p.pitch() + static_cast<std::size_t>(x) * 4]};
    };
    const auto light = [](int colour) { return colour * 255 / 63; };
    {
        const render::Rgba32Image& p = stage.compose(surface, {854, 480}, &backdrop, 10, std::nullopt, true);
        for (const std::int32_t y : {0, 77, 240, 479}) {
            CAPTURE(y);
            CHECK(red(p, 107, y) == 255);  // the scene
            CHECK(red(p, 746, y) == 255);
            for (std::int32_t k = 0; k < ui::kRailWidth; ++k) {  // both rails in full light, mirrored
                CAPTURE(k);
                CHECK(std::abs(red(p, 106 - k, y) - light(41 - k)) <= 1);
                CHECK(red(p, 747 + k, y) == red(p, 106 - k, y));
            }
            CHECK(red(p, 84, y) == 0);
            CHECK(red(p, 769, y) == 0);
        }
        CHECK(red(p, 30, 30) > 0);  // a star of the field
        CHECK(red(p, 30, 30) < 40);
    }
    // The frame fades with the scene.
    CHECK(std::abs(red(stage.compose(surface, {854, 480}, &backdrop, 5, std::nullopt, true), 106, 9) - light(41) / 2) <=
          1);
    CHECK(red(stage.compose(surface, {854, 480}, &backdrop, 0, std::nullopt, true), 106, 9) == 0);
    // Every other screen stands before the star field alone, at 4:3 nothing is around the scene, and without the
    // game's pictures it is black.
    CHECK(red(stage.compose(surface, {854, 480}, &backdrop, 10, std::nullopt), 106, 9) == 0);
    CHECK(stage.compose(surface, {640, 480}, &backdrop, 10, std::nullopt, true).size == render::Size{640, 480});
    CHECK(red(stage.compose(surface, {854, 480}, nullptr, 10, std::nullopt, true), 106, 9) == 0);
    // Less room than a rail: its inner columns.
    CHECK(std::abs(red(stage.compose(surface, {660, 480}, &backdrop, 10, std::nullopt, true), 0, 9) - light(32)) <= 1);
    // A window higher than 4:3 (#617): nothing of the scene or its frame above and below.
    const render::Rgba32Image& tall = stage.compose(surface, {960, 600}, &backdrop, 10, std::nullopt, true);
    CHECK(red(tall, 159, 60) > 0);
    CHECK(red(tall, 159, 539) > 0);
    for (const std::int32_t x : {159, 400, 800}) {
        CAPTURE(x);
        CHECK(red(tall, x, 59) < 40);
        CHECK(red(tall, x, 540) < 40);
    }
}

namespace {

// The scenes of "The painted scenes" in docs/design/widescreen.md, without pictures.
std::vector<std::unique_ptr<ui::Screen>> painted_scenes() {
    std::vector<std::unique_ptr<ui::Screen>> out;
    out.push_back(std::make_unique<ui::CouncilScreen>(sim::CouncilView{}, std::make_shared<ui::CouncilArt>(),
                                                      ui::CouncilScreen::Outcome{}, ui::CouncilScreen::Done{}));
    out.push_back(std::make_unique<ui::AudienceScreen>(sim::AudienceView{}, std::make_shared<ui::AudienceArt>()));
    out.push_back(std::make_unique<ui::HumanAnswerScreen>(sim::AudienceView{}, std::make_shared<ui::AudienceArt>(),
                                                          std::string{}, render::Point{}, ui::HumanAnswer{}));
    out.push_back(std::make_unique<ui::NewsScreen>(std::make_shared<ui::NewsArt>(), true));
    out.push_back(std::make_unique<ui::InvaderRoomScreen>(std::make_shared<ui::InvaderRoomArt>()));
    return out;
}

}  // namespace

TEST_CASE("widescreen: the painted scenes fill the height of every window (#617)", "[app][scaling][wide][tall]") {
    app::Options player;
    app::Options test_run;
    test_run.headless = true;
    test_run.canvas_from_window = true;
    app::Options classic;
    classic.presentation = app::Presentation::classic;
    for (auto& scene : painted_scenes()) {
        CAPTURE(std::string{scene->name()});
        ui::ScreenStack stack;
        stack.push(std::move(scene));
        REQUIRE(stack.fills_height());
        REQUIRE(stack.framed());
        for (const render::Size window :
             {render::Size{854, 480}, render::Size{1280, 720}, render::Size{1366, 768}, render::Size{1920, 1080},
              render::Size{1920, 1200}, render::Size{1680, 1050}, render::Size{2560, 1440}, render::Size{3440, 1440},
              render::Size{2560, 1080}, render::Size{3840, 2160}}) {
            CAPTURE(window.w, window.h);
            for (const app::Options& o : {player, test_run}) {
                const render::Presentation p =
                    render::compute_presentation(window, app::run_scaling(o, Widescreen::crisp, stack.fills_height()));
                CHECK(p.logical.h == 480);
                CHECK(p.dest.y == 0);
                CHECK(p.dest.h == window.h);
                CHECK(p.dest.w >= window.w);
                stack.set_canvas(app::wide_canvas(o, Widescreen::crisp, p));
                CHECK(stack.picture_size() == render::Size{640, 480});
                // The mouse finds every pixel of the painting where it is drawn: corners and a menu row.
                const render::Point at = app::picture_origin(p.logical, stack.picture_size());
                CHECK(at.y == 0);
                for (const render::Point q : {render::Point{0, 0}, render::Point{639, 0}, render::Point{0, 479},
                                              render::Point{639, 479}, render::Point{320, 440}}) {
                    const render::Point shown = render::logical_to_window(p, {q.x + at.x, q.y + at.y});
                    const render::Point back = render::window_to_logical(p, shown);
                    CHECK(render::Point{back.x - at.x, back.y - at.y} == q);
                }
            }
            // Classic and the setting "off" keep their scale.
            CHECK(render::compute_presentation(window, app::run_scaling(classic, Widescreen::fill, true)) ==
                  layout(classic, Widescreen::fill, window));
            CHECK(render::compute_presentation(window, app::run_scaling(player, Widescreen::off, true)) ==
                  layout(player, Widescreen::off, window));
        }
    }
    // As one of several screens in a row.
    std::vector<ui::ScreenChain::Stage> stages;
    stages.emplace_back([] { return std::make_unique<ui::NewsScreen>(std::make_shared<ui::NewsArt>(), true); });
    ui::ScreenStack chain;
    chain.push(std::make_unique<ui::ScreenChain>(std::move(stages)));
    CHECK(chain.fills_height());
    CHECK(chain.framed());
}

TEST_CASE("widescreen: where the scale changes, the way in and out of a scene is black (#617)", "[app][wide][tall]") {
    // A full screen that is no scene; a key opens nothing.
    struct Plain final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "plain"; }
        ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
        void draw(ui::Surface&) override {}
    };
    struct Box final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "box"; }
        [[nodiscard]] bool opaque() const noexcept override { return false; }
        ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::pop(); }
        void draw(ui::Surface&) override {}
    };
    // Ticks through a fade; the scale (fills_height) may change only right after a black picture.
    const auto fade = [](ui::ScreenStack& stack) {
        int ticks = 0;
        for (; stack.fading() && ticks < 100; ++ticks) {
            const bool before = stack.fills_height();
            const std::int32_t level = stack.fade_level();
            stack.tick();
            if (stack.fills_height() != before) {
                CHECK(level == 0);
            }
        }
        return ticks;
    };
    const auto room = [] { return std::make_unique<ui::InvaderRoomScreen>(std::make_shared<ui::InvaderRoomArt>()); };
    ui::InputEvent key;
    key.key = ui::Key::escape;

    ui::ScreenStack stack;
    stack.set_scene_fades(true);
    stack.push(std::make_unique<Plain>());
    stack.request(ui::Transition::push(room()));
    CHECK(stack.fading());
    CHECK_FALSE(stack.fills_height());
    CHECK(fade(stack) > 10);
    CHECK(stack.fills_height());
    CHECK(stack.fade_level() == 10);  // the scene stands there at once, as the audience does
    // A box over the scene and a second scene change no scale.
    stack.request(ui::Transition::push(std::make_unique<Box>()));
    CHECK_FALSE(stack.fading());
    CHECK(stack.fills_height());
    stack.handle(key);
    CHECK_FALSE(stack.fading());
    stack.request(ui::Transition::replace(room()));
    CHECK_FALSE(stack.fading());
    // The way out.
    stack.handle(key);
    CHECK(stack.fading());
    CHECK(stack.fills_height());
    CHECK(fade(stack) > 10);
    CHECK(stack.top()->name() == "plain");
    CHECK_FALSE(stack.fills_height());
    // Other full screens keep their hard cut.
    stack.request(ui::Transition::push(std::make_unique<Plain>()));
    CHECK_FALSE(stack.fading());

    // Fades switched off, or a window with one scale for all (also Classic): at once.
    for (const bool switched_off : {true, false}) {
        CAPTURE(switched_off);
        ui::ScreenStack at_once;
        at_once.set_scene_fades(switched_off);
        at_once.set_fade_speed(switched_off ? 0 : 100);
        at_once.push(std::make_unique<Plain>());
        at_once.request(ui::Transition::push(room()));
        CHECK_FALSE(at_once.fading());
        CHECK(at_once.fills_height());
        at_once.handle(key);
        CHECK_FALSE(at_once.fading());
        CHECK_FALSE(at_once.fills_height());
    }
}

TEST_CASE("a window below 640x480 shows the whole picture in Classic and with widescreen off (#2270)", "[app][wide]") {
    for (const app::Options& o : {parse({"--classic"}).options, parse({}).options}) {
        const render::Presentation small = layout(o, Widescreen::off, {320, 240});
        CHECK(small.logical == render::Size{640, 480});
        CHECK(small.dest == render::Rect{0, 0, 320, 240});
        // From 640x480 on nothing has changed: whole factors, centred.
        for (const auto& [window, dest, scale] :
             {std::tuple{render::Size{640, 480}, render::Rect{0, 0, 640, 480}, 1},
              std::tuple{render::Size{1000, 700}, render::Rect{180, 110, 640, 480}, 1},
              std::tuple{render::Size{1920, 1080}, render::Rect{320, 60, 1280, 960}, 2}}) {
            const render::Presentation p = layout(o, Widescreen::off, window);
            CHECK(p.dest == dest);
            CHECK(p.scale == scale);
            CHECK_FALSE(p.sharp);
        }
    }
}

TEST_CASE("pointer size: over the stage the point that clicks stays (#2425)", "[app][wide][pointer]") {
    ui::Surface surface;
    surface.set_size({960, 540});
    formats::Vga6Palette colours{};
    colours[1] = {63, 63, 63};
    surface.set_palette(colours);
    app::WideStage stage;
    const auto red = [](const render::Rgba32Image& p, std::int32_t x, std::int32_t y) {
        return p.bytes[static_cast<std::size_t>(y) * p.pitch() + static_cast<std::size_t>(x) * 4];
    };
    formats::PaletteEntry full{}, middle{};
    full.cursors[0].fill(1);
    middle.cursors[0][12 * formats::kCursorSize + 12] = 1;
    for (const int percent : {75, 100, 125, 150, 200, 400}) {
        INFO(percent);
        const std::int32_t side = 24 * percent / 100;
        app::WideStage::Pointer pointer{&full, 1, {200, 100}, 1, percent, 0};
        const render::Rgba32Image& a = stage.compose(surface, {960, 540}, nullptr, 10, pointer);
        CHECK(red(a, 200, 100) == 255);
        CHECK(red(a, 199, 100) == 0);
        CHECK(red(a, 200 + side - 1, 100 + side - 1) == 255);
        CHECK(red(a, 200 + side, 100) == 0);
        pointer = {&middle, 1, {200, 100}, 1, percent, ui::kBattlePointerHot};
        CHECK(red(stage.compose(surface, {960, 540}, nullptr, 10, pointer), 212, 112) > 120);
    }
    // Cut at the edges of the stage.
    CHECK_NOTHROW(
        stage.compose(surface, {960, 540}, nullptr, 10, app::WideStage::Pointer{&full, 1, {950, 530}, 2, 400, 0}));
    CHECK_NOTHROW(
        stage.compose(surface, {960, 540}, nullptr, 10, app::WideStage::Pointer{&full, 1, {0, 0}, 1, 400, 12}));
}
