// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The painted screens and the screens on the pipe frame on a canvas wider than 640 columns (#164).
#include "openmoo2/ui/wide_paintings.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <memory>
#include <vector>

#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/screen_chain.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// Canvas widths above the original's 640.
constexpr std::int32_t kWidths[]{642, 704, 854, 960, 1066, 1280};

// Every pixel of the grid's field tells its column in the grid's period.
render::Framebuffer8 columns(std::int32_t period) {
    render::Framebuffer8 out(ui::kScreenSize, 0);
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            out.put({x, y}, static_cast<std::uint8_t>(1 + x % period));
        }
    }
    return out;
}

// A screen of 640x480 on a background of colour 3 with a block of colour 9 at (100, 50).
class Framed final : public ui::Screen {
public:
    explicit Framed(std::vector<render::Point>& clicks)
        : clicks_(&clicks),
          sides_([](ui::Surface& s) { s.fill(3); },
                 [](const render::Framebuffer8&, std::int32_t width) { return render::Framebuffer8({width, 480}, 5); },
                 {{300, 200, 10, 10}}) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "framed"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        clicks_->push_back(e.pos);
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override {
        s.fill(3);
        s.pixels().fill_rect({100, 50, 20, 20}, 9);
    }
    [[nodiscard]] const ui::FrameSides* sides() const noexcept override { return &sides_; }

private:
    std::vector<render::Point>* clicks_;
    ui::FrameSides sides_;
};

}  // namespace

TEST_CASE("frame sides: the background goes on, what the screen draws and its clicks stay", "[ui][wide]") {
    std::vector<render::Point> clicks;
    ui::ScreenStack stack;
    stack.set_canvas_width(854);
    std::vector<ui::ScreenChain::Stage> stages;
    const bool chained = GENERATE(false, true);
    if (chained) {
        stages.emplace_back([&clicks]() -> std::unique_ptr<ui::Screen> { return std::make_unique<Framed>(clicks); });
        stack.push(std::make_unique<ui::ScreenChain>(std::move(stages)));
    } else {
        stack.push(std::make_unique<Framed>(clicks));
    }
    ui::Surface surface;
    stack.draw(surface);
    REQUIRE(surface.width() == 854);
    CHECK(surface.pixels().at({0, 0}) == 5);
    CHECK(surface.pixels().at({853, 479}) == 5);
    CHECK(surface.pixels().at({400, 300}) == 5);        // the bare background inside the frame
    CHECK(surface.pixels().at({107 + 100, 50}) == 9);   // drawn over it
    CHECK(surface.pixels().at({107 + 305, 205}) == 3);  // a place of the screen's own
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {107 + 110, 60};
    stack.handle(e);
    REQUIRE(clicks.size() == 1);
    CHECK(clicks[0] == render::Point{110, 60});
    // At 640 columns only the screen itself draws.
    stack.set_canvas_width(640);
    stack.draw(surface);
    REQUIRE(surface.width() == 640);
    CHECK(surface.pixels().at({0, 0}) == 3);
    CHECK(surface.pixels().at({100, 50}) == 9);
}

TEST_CASE("pipe frame: the grid goes on without a step, the corners stand at the edges", "[ui][wide]") {
    const render::Framebuffer8 bare = columns(42);
    for (const std::int32_t w : kWidths) {
        for (const ui::PipeDevice device : {ui::PipeDevice::plain, ui::PipeDevice::buttons}) {
            CAPTURE(w);
            const render::Framebuffer8 wide = ui::make_wide_pipe_frame(bare, w, device);
            REQUIRE(wide.width() == w);
            const std::int32_t half = (w - 640) / 2;
            bool grid = true;
            for (std::int32_t x = 92; x < w - 94; ++x) {
                grid = grid && wide.at({x, 200}) == 1 + ((x - half) % 42 + 42) % 42;
            }
            CHECK(grid);
            for (const std::int32_t y : {0, 37, 38, 440, 443, 479}) {
                CHECK(wide.at({0, y}) == bare.at({0, y}));
                CHECK(wide.at({60, y}) == bare.at({60, y}));
                CHECK(wide.at({w - 1, y}) == bare.at({639, y}));
                CHECK(wide.at({w - 60, y}) == bare.at({580, y}));
                CHECK(wide.at({320 + half, y}) == bare.at({320, y}));  // the device and the name bar
            }
        }
    }
}

TEST_CASE("pipe frame: the cables of the bottom device stay with it at every width", "[ui][wide]") {
    constexpr std::uint8_t kCable = 200;
    render::Framebuffer8 bare = columns(42);
    bare.fill_rect({160, 432, 320, 48}, kCable);  // the device with its cables
    for (std::int32_t w = 640; w <= 1280; w += 2) {
        for (const ui::PipeDevice device : {ui::PipeDevice::plain, ui::PipeDevice::buttons}) {
            const render::Framebuffer8 wide = ui::make_wide_pipe_frame(bare, w, device);
            const std::int32_t half = (w - 640) / 2;
            const std::int32_t rail = device == ui::PipeDevice::buttons ? 441 : 443;
            std::int32_t wrong = 0;
            for (std::int32_t y = 38; y < rail; ++y) {
                for (std::int32_t x = 92; x < w - 94; ++x) {
                    const bool own = y >= 432 && x >= 160 + half && x < 480 + half;
                    const std::int32_t grid = 1 + ((x - half) % 42 + 42) % 42;
                    wrong += wide.at({x, y}) == (own ? kCable : grid) ? 0 : 1;
                }
            }
            CAPTURE(w, rail);
            CHECK(wrong == 0);
        }
    }
}

TEST_CASE("main menu painting: ships at the left, station at the right, stars between", "[ui][wide]") {
    render::Framebuffer8 painting(ui::kScreenSize, 7);  // space
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < ui::menu_painting_cut(y); ++x) {
            painting.put({x, y}, 2);
        }
    }
    painting.fill_rect({630, 0, 10, 480}, 4);
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const render::Framebuffer8 wide = ui::make_wide_menu_painting(painting, painting, w);
        REQUIRE(wide.width() == w);
        CHECK(wide.at({w - 1, 200}) == 4);
        for (const std::int32_t y : {60, 178, 239, 300, 400}) {
            const std::int32_t cut = ui::menu_painting_cut(y);
            CHECK(wide.at({cut - 1, y}) == 2);
            CHECK(wide.at({cut, y}) == 7);
            CHECK(wide.at({w - 640 + cut, y}) == 7);
        }
        // The piece behind the station's arm shows what is above and below it.
        CHECK(wide.at({300, 245}) == (w - 640 > 6 ? 2 : 7));
        // The stars stand at the same places every time.
        CHECK(std::ranges::equal(wide.pixels(), ui::make_wide_menu_painting(painting, painting, w).pixels()));
    }
}

TEST_CASE("painted screens: the original's places at 640 columns, the edges on a wide canvas", "[ui][wide]") {
    const ui::ScorePlaces narrow = ui::ScorePlaces::for_width(640);
    CHECK(narrow.left() == 144);
    CHECK(narrow.right() == 500);
    CHECK(narrow.race_x() == 292);
    CHECK(narrow.level_x() == 364);
    CHECK(narrow.points_right() == 501);
    CHECK(ui::MainMenuPlaces::for_width(640).help().areas == ui::help::main_menu().areas);
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const ui::ScorePlaces places = ui::ScorePlaces::for_width(w);
        const std::int32_t extra = w - 640;
        CHECK(places.left() + places.right() == 644 + extra);  // in the middle
        CHECK(places.leader_growth() + places.race_growth() + places.level_growth() + places.points_growth() == extra);
        CHECK(ui::MainMenuPlaces::for_width(w).help().areas[0].x1 == ui::help::main_menu().areas[0].x1 + extra);
        const render::Framebuffer8 picture = columns(640 / 3);
        for (const bool table : {false, true}) {
            const render::Framebuffer8 wide = ui::make_wide_score_background(picture, places, table);
            REQUIRE(wide.width() == w);
            for (const std::int32_t y : {0, 60, 90, 120, 300, 425, 470}) {  // the statues
                CHECK(wide.at({40, y}) == picture.at({40, y}));
                CHECK(wide.at({w - 40, y}) == picture.at({600, y}));
            }
        }
    }
}
