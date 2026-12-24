// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The original's mouse pointer overlay (docs/re/mouse-pointer.md), with synthetic cursor images.
#include "openmoo2/ui/pointer.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>

#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;

namespace {

// Cursor n (1-based number) gets index 10 + n on its diagonal and on the last column, everything else transparent.
formats::PaletteEntry synthetic_images() {
    formats::PaletteEntry e;
    constexpr std::size_t kSide = formats::kCursorSize;
    for (std::size_t n = 0; n < formats::kCursorCount; ++n) {
        for (std::size_t i = 0; i < kSide; ++i) {
            e.cursors[n][i * kSide + i] = static_cast<std::uint8_t>(11 + n);
            e.cursors[n][i * kSide + (kSide - 1)] = static_cast<std::uint8_t>(11 + n);
        }
    }
    return e;
}

// A screen without pointer targets, and one with a target.
class PlainScreen final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "plain"; }
    ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
    void draw(ui::Surface&) override {}
};

class TargetScreen final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "target"; }
    ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override {
        return at.x >= 100 ? 17 : ui::kPointerNone;
    }
    void draw(ui::Surface&) override {}
};

}  // namespace

TEST_CASE("pointer: top-left corner at the position, index 0 transparent", "[ui][pointer]") {
    const formats::PaletteEntry images = synthetic_images();
    render::Framebuffer8 fb({64, 64}, 3);
    REQUIRE(ui::draw_pointer(fb, images, 1, {10, 20}));
    CHECK(fb.at({10, 20}) == 11);  // image pixel (0, 0): the tip sits exactly at the mouse position
    CHECK(fb.at({10 + 23, 20 + 23}) == 11);
    CHECK(fb.at({10 + 23, 20}) == 11);  // last column
    CHECK(fb.at({10 + 1, 20}) == 3);    // transparent: the frame shows through
    CHECK(fb.at({9, 19}) == 3);
    CHECK(fb.at({10 + 24, 20 + 24}) == 3);
}

TEST_CASE("pointer: cursor numbers are 1-based, others draw nothing", "[ui][pointer]") {
    const formats::PaletteEntry images = synthetic_images();
    render::Framebuffer8 fb({64, 64}, 0);
    REQUIRE(ui::draw_pointer(fb, images, 20, {0, 0}));
    CHECK(fb.at({0, 0}) == 30);  // number 20 = image 19
    CHECK_FALSE(ui::draw_pointer(fb, images, 0, {0, 0}));
    CHECK_FALSE(ui::draw_pointer(fb, images, 21, {0, 0}));
    CHECK_FALSE(ui::draw_pointer(fb, images, -1, {0, 0}));
    render::Framebuffer8 fb2({64, 64}, 0);
    REQUIRE(ui::draw_pointer(fb2, images, 2, {0, 0}));
    CHECK(fb2.at({5, 5}) == 12);
}

TEST_CASE("pointer: cut at every edge of the target like the original's at the screen edge", "[ui][pointer]") {
    const formats::PaletteEntry images = synthetic_images();
    render::Framebuffer8 fb(ui::kScreenSize, 0);
    // Bottom-right corner: 14 columns x 17 rows of the image stay inside (as the verified capture of the original).
    REQUIRE(ui::draw_pointer(fb, images, 1, {626, 463}));
    CHECK(fb.at({626, 463}) == 11);
    CHECK(fb.at({639, 476}) == 11);  // image pixel (13, 13), the last visible column
    CHECK(fb.at({639, 479}) == 0);
    int drawn = 0;
    for (const std::uint8_t v : fb.pixels()) {
        drawn += v != 0 ? 1 : 0;
    }
    // the last image column is cut away: only the diagonal pixels (i, i) with i = 0..13 are visible
    CHECK(drawn == 14);
    // Partly off the left / top edge (not reachable in the original, handled for the Modern bars).
    render::Framebuffer8 fb2(ui::kScreenSize, 0);
    REQUIRE(ui::draw_pointer(fb2, images, 1, {-20, -20}));
    CHECK(fb2.at({0, 0}) == 11);  // image pixel (20, 20)
    CHECK(fb2.at({3, 3}) == 11);  // image pixel (23, 23)
    CHECK(fb2.at({4, 4}) == 0);
}

TEST_CASE("pointer: screens choose the cursor, the stack asks the top screen", "[ui][pointer]") {
    ui::ScreenStack stack;
    CHECK(stack.pointer_cursor({5, 5}) == ui::kPointerNone);
    stack.push(std::make_unique<PlainScreen>());
    CHECK(stack.pointer_cursor({5, 5}) == ui::kPointerNormal);  // default of every screen
    stack.push(std::make_unique<TargetScreen>());
    CHECK(stack.pointer_cursor({5, 5}) == ui::kPointerNone);
    CHECK(stack.pointer_cursor({100, 5}) == 17);
}

TEST_CASE("pointer: the surface carries the images of the screen's palette", "[ui][pointer]") {
    ui::Surface s;
    CHECK(s.pointer_images() == nullptr);
    auto images = std::make_shared<const formats::PaletteEntry>(synthetic_images());
    s.set_pointer_images(images);
    CHECK(s.pointer_images() == images);
}

TEST_CASE("pointer: the original draws it at even columns, rows as they are (#1018)", "[ui][pointer]") {
    CHECK(ui::original_pointer_place({177, 41}) == render::Point{176, 41});
    CHECK(ui::original_pointer_place({176, 40}) == render::Point{176, 40});
    CHECK(ui::original_pointer_place({1, 0}) == render::Point{0, 0});
    CHECK(ui::original_pointer_place({639, 479}) == render::Point{638, 479});
}
