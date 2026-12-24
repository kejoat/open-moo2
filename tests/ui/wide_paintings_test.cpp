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
#include "openmoo2/ui/hotseat_screens.hpp"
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
    explicit Framed(std::vector<render::Point>& clicks, ui::FrameRows rows = {})
        : clicks_(&clicks),
          sides_([](ui::Surface& s) { s.fill(3); },
                 // Colour 5; the new rows of a taller picture 6.
                 [](const render::Framebuffer8&, render::Size size) {
                     render::Framebuffer8 out(size, 5);
                     out.fill_rect({0, 480, size.w, size.h - 480}, 6);
                     return out;
                 }),
          rows_(rows) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "framed"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        clicks_->push_back(e.pos);
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override {
        sides_.paint(s);
        s.pixels().fill_rect({100, 50, 20, 20}, 9);
        s.pixels().fill_rect({0, 0, 640, 2}, 10);
        s.pixels().fill_rect({0, s.height() - 2, 640, 2}, 11);
    }
    [[nodiscard]] const ui::FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return ui::kPipeFrameCanvas; }
    [[nodiscard]] ui::FrameRows frame_rows() const noexcept override { return rows_; }

private:
    std::vector<render::Point>* clicks_;
    ui::FrameSides sides_;
    ui::FrameRows rows_;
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
    CHECK(surface.pixels().at({400, 300}) == 5);       // the bare background inside the frame
    CHECK(surface.pixels().at({107 + 100, 50}) == 9);  // drawn over it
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
    CHECK(surface.pixels().at({0, 10}) == 3);
    CHECK(surface.pixels().at({100, 50}) == 9);
}

TEST_CASE("frame rows: 480 rows change nothing, more rows go to the edges or beside the middle", "[ui][tall]") {
    const ui::FrameRows whole{};
    const ui::FrameRows parted{.top = 46, .bottom = 440};
    const ui::FrameRows all{.all = true};
    for (const std::int32_t picture : {480, 525, 533, 540, 600, 720, 1080}) {
        CAPTURE(picture);
        const std::int32_t more = picture - 480;
        for (const ui::FrameRows& rows : {whole, parted, all}) {
            bool same = true;
            bool back = true;
            for (std::int32_t y = 0; y < rows.height(picture); ++y) {
                same = same && (picture != 480 || rows.in_picture(y, picture) == y);
                back = back && rows.in_screen(rows.in_picture(y, picture), picture) == y;
            }
            CHECK(same);
            CHECK(back);  // a click hits what is drawn there
        }
        CHECK(whole.in_picture(0, picture) == more / 2);
        CHECK(parted.in_picture(45, picture) == 45);
        CHECK(parted.in_picture(46, picture) == 46 + more / 2);
        CHECK(parted.in_picture(440, picture) == 440 + more);
        CHECK(all.height(picture) == picture);
        if (more > 1) {  // the empty space beside the middle belongs to no button at the edges
            CHECK(parted.in_screen(46, picture) == 46);
            CHECK(parted.in_screen(439 + more, picture) == 439);
        }
    }
}

TEST_CASE("frame sides: more rows, the pointer follows the parts of the screen", "[ui][tall]") {
    std::vector<render::Point> clicks;
    ui::Surface surface;
    const auto click = [&](ui::ScreenStack& stack, render::Point at) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        e.pos = at;
        stack.handle(e);
        return clicks.back();
    };
    const bool chained = GENERATE(false, true);
    const auto open = [&](ui::ScreenStack& stack, ui::FrameRows rows) {
        stack.set_canvas({854, 540});
        if (chained) {
            std::vector<ui::ScreenChain::Stage> stages;
            stages.emplace_back(
                [&clicks, rows]() -> std::unique_ptr<ui::Screen> { return std::make_unique<Framed>(clicks, rows); });
            stack.push(std::make_unique<ui::ScreenChain>(std::move(stages)));
        } else {
            stack.push(std::make_unique<Framed>(clicks, rows));
        }
        stack.draw(surface);
        REQUIRE(surface.pixels().size() == render::Size{854, 540});
        CHECK(surface.pixels().at({0, 100}) == 5);
        CHECK(surface.pixels().at({853, 539}) == 6);
    };
    SECTION("the whole screen in the middle") {
        ui::ScreenStack stack;
        open(stack, {});
        CHECK(surface.pixels().at({400, 29}) == 5);
        CHECK(surface.pixels().at({400, 30}) == 10);
        CHECK(surface.pixels().at({207, 80}) == 9);
        CHECK(surface.pixels().at({400, 509}) == 11);
        CHECK(surface.pixels().at({400, 510}) == 6);
        CHECK(click(stack, {217, 90}) == render::Point{110, 60});
    }
    SECTION("name plate and buttons at the edges") {
        ui::ScreenStack stack;
        open(stack, ui::kNamePlateRows);
        CHECK(surface.pixels().at({400, 0}) == 10);
        CHECK(surface.pixels().at({207, 79}) == 5);
        CHECK(surface.pixels().at({207, 80}) == 9);
        CHECK(surface.pixels().at({400, 539}) == 11);
        CHECK(click(stack, {217, 1}) == render::Point{110, 1});
        CHECK(click(stack, {217, 90}) == render::Point{110, 60});
        CHECK(click(stack, {217, 539}) == render::Point{110, 479});
    }
    SECTION("a screen that draws all rows") {
        ui::ScreenStack stack;
        open(stack, {.all = true});
        CHECK(surface.pixels().at({207, 50}) == 9);
        CHECK(surface.pixels().at({400, 539}) == 11);
        CHECK(click(stack, {217, 539}) == render::Point{110, 539});
    }
}

TEST_CASE("next player: every line of a long list can be clicked where it stands", "[ui][tall][hotseat]") {
    const auto picture = [](std::int32_t w, std::int32_t h) {
        auto s = std::make_shared<render::Sprite>();
        s->size = {w, h};
        return s;
    };
    for (const std::int32_t humans : {2, 8, 13}) {
        for (const std::int32_t rows : {480, 525, 600, 1080}) {
            constexpr std::int32_t kTop = 100, kBottom = 20, kPitch = 36;
            const std::int32_t box = kTop + humans * kPitch + kBottom;
            if (box > rows) {
                continue;  // no place for so many
            }
            CAPTURE(humans, rows);
            auto art = std::make_shared<ui::NextPlayerArt>();
            art->top = picture(480, kTop);
            art->bottom = picture(480, kBottom);
            std::vector<ui::SeatRow> seats;
            for (std::int32_t n = 0; n < humans; ++n) {
                art->banners.push_back(picture(30, 28));
                seats.push_back({.empire = static_cast<std::uint16_t>(n)});
            }
            std::int32_t chosen = -1;
            ui::ScreenStack stack;
            stack.set_canvas({960, rows});
            stack.push(std::make_unique<ui::NextPlayerScreen>(art, seats, [&chosen](std::uint16_t empire) {
                chosen = empire;
                return ui::Transition::stay();
            }));
            for (std::int32_t n = 0; n < humans; ++n) {
                ui::InputEvent e;
                e.type = ui::InputEvent::Type::mouse_down;
                // The line begins 64 rows below the top of the box, which stands in the middle of all rows.
                e.pos = {160 + 300, (rows - box) / 2 + 64 + 14 + n * kPitch};
                stack.handle(e);
                e.type = ui::InputEvent::Type::mouse_up;
                stack.handle(e);
                CHECK(chosen == n);
            }
        }
    }
}

TEST_CASE("pipe frame: more rows, every new row has its source, the corners stand at the edges", "[ui][tall]") {
    // A grid with its period of 42 rows, the pipes with a colour per row, braces and cables on the grid below.
    render::Framebuffer8 bare = columns(42);
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const bool pipe = x < 39 || x >= 603;
            bare.put({x, y}, static_cast<std::uint8_t>(pipe ? y % 200 : 1 + (x % 42 + (y % 42) * 5) % 200));
        }
    }
    bare.fill_rect({160, 432, 320, 48}, 250);
    for (const ui::PipeDevice device : {ui::PipeDevice::plain, ui::PipeDevice::buttons}) {
        const std::int32_t rail = device == ui::PipeDevice::buttons ? 441 : 443;
        for (const std::int32_t w : {640, 854, 960, 1280}) {
            const render::Framebuffer8 wide = ui::make_wide_pipe_frame(bare, w, device);
            for (const std::int32_t more : {0, 45, 53, 60, 120, 240, 600}) {
                CAPTURE(w, more, rail);
                const render::Framebuffer8 tall = ui::make_large_pipe_frame(bare, {w, 480 + more}, device);
                REQUIRE(tall.size() == render::Size{w, 480 + more});
                if (more == 0) {
                    CHECK(std::ranges::equal(tall.pixels(), wide.pixels()));
                    continue;
                }
                std::int32_t wrong = 0;
                for (std::int32_t y = 0; y < 480 + more; ++y) {
                    // Pipes: the new rows repeat 227..249 at the left and 198..235 at the right, counted from the cut.
                    const auto source = [&](std::int32_t cut, std::int32_t length) {
                        return y < cut ? y : (y >= cut + more ? y - more : cut - 1 - (cut + more - 1 - y) % length);
                    };
                    wrong += tall.at({20, y}) == wide.at({20, source(250, 23)}) ? 0 : 1;
                    wrong += tall.at({w - 1, y}) == wide.at({w - 1, source(236, 38)}) ? 0 : 1;
                    for (std::int32_t x = 39; x < w - 37; ++x) {
                        const bool cable = y >= 432 + more && x >= w / 2 - 160 && x < w / 2 + 160;
                        const std::uint8_t want = y < 100            ? wide.at({x, y})
                                                  : y >= rail + more ? wide.at({x, y - more})
                                                  : cable            ? std::uint8_t{250}
                                                                     : wide.at({x, 100 + (y - 100) % 42});
                        wrong += tall.at({x, y}) == want ? 0 : 1;
                    }
                }
                CHECK(wrong == 0);
            }
        }
    }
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

TEST_CASE("score screens: more rows, the statues at the top, the corners at the bottom", "[ui][tall]") {
    // Every pixel tells its row or its column; the table's lines are 29 rows apart as in the game's picture.
    render::Framebuffer8 rows(ui::kScreenSize, 0);
    render::Framebuffer8 across = columns(640 / 3);
    for (std::int32_t y = 0; y < 480; ++y) {
        rows.fill_rect({0, y, 640, 1}, static_cast<std::uint8_t>(y / 2));
    }
    for (const std::int32_t w : {640, 854, 960, 1280}) {
        for (const std::int32_t more : {0, 1, 45, 53, 60, 119, 120}) {
            const ui::ScorePlaces places = ui::ScorePlaces::for_canvas({w, 480 + more});
            for (const bool table : {false, true}) {
                CAPTURE(w, more, table);
                const render::Framebuffer8 wide = ui::make_wide_score_background(rows, places, table);
                const render::Framebuffer8 tall = ui::make_large_score_background(rows, places, table);
                REQUIRE(tall.size() == render::Size{w, 480 + more});
                if (more == 0) {
                    CHECK(std::ranges::equal(tall.pixels(), wide.pixels()));
                    continue;
                }
                std::int32_t wrong = 0;
                for (std::int32_t x = 0; x < w; ++x) {
                    for (std::int32_t y = 0; y < 134; ++y) {  // the title, the arms and the hands
                        wrong += tall.at({x, y}) == wide.at({x, y}) ? 0 : 1;
                    }
                    for (std::int32_t y = 420; y < 480; ++y) {  // the lower frame
                        wrong += tall.at({x, y + more}) == wide.at({x, y}) ? 0 : 1;
                    }
                }
                for (std::int32_t y = 134; y < 401; ++y) {  // the statues to their feet
                    for (std::int32_t x = 45; x < 113; ++x) {
                        wrong += tall.at({x, y}) == wide.at({x, y}) ? 0 : 1;
                        wrong += tall.at({w - 1 - x, y}) == wide.at({w - 1 - x, y}) ? 0 : 1;
                    }
                }
                CHECK(wrong == 0);
                // New rows keep their columns, but for the wall below the feet, which is laid from another place.
                const render::Framebuffer8 a = ui::make_wide_score_background(across, places, table);
                const render::Framebuffer8 b = ui::make_large_score_background(across, places, table);
                std::int32_t moved = 0;
                for (std::int32_t y = 134; y < 416 + more; ++y) {
                    for (std::int32_t x = 0; x < w; ++x) {
                        const bool wall = (x >= 40 && x < 114) || (x >= w - 113 && x < w - 45);
                        moved += wall || b.at({x, y}) == a.at({x, 300}) ? 0 : 1;
                    }
                }
                CHECK(moved == 0);
            }
        }
    }
}

TEST_CASE("score screens: the text of every line stands in the middle of its line", "[ui][tall]") {
    for (std::int32_t more = 0; more <= 120; ++more) {
        CAPTURE(more);
        const ui::ScorePlaces places = ui::ScorePlaces::for_canvas({960, 480 + more});
        std::int32_t top = 131;  // the first row inside of line 0
        for (std::int32_t n = 0; n < ui::ScorePlaces::kLines; ++n) {
            // The original has 4 rows above the text's place and 19 from there to the end of the line.
            const std::int32_t above = places.line_y(n) - top - 4;
            const std::int32_t below = places.line_growth(n) - above;
            CHECK(above >= 0);
            CHECK((below == above || below == above + 1));
            top += 29 + places.line_growth(n);
        }
        CHECK(top == 131 + 290 + more);  // all rows are used
    }
}
