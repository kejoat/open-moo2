// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Boxes with larger dots than the picture below them (#454, docs/design/tall-screens.md "Step 10").
#include "openmoo2/ui/box_scale.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/turn_note.hpp"

using namespace openmoo2;
using render::Point;
using render::Rect;
using render::Size;
using ui::BoxScale;

TEST_CASE("box scale: without a chosen size both pictures are the same one", "[ui][picture-size]") {
    const BoxScale same = BoxScale::over({960, 540}, 1);
    CHECK(same.factor == 1);
    CHECK(same.picture == Size{960, 540});
    for (const Point p : {Point{0, 0}, Point{959, 539}, Point{-3, 700}}) {
        CHECK(same.to_box(p) == p);
        CHECK(same.to_whole(p) == p);
    }
    CHECK(same.to_box(Rect{3, 4, 50, 60}) == Rect{3, 4, 50, 60});
    CHECK(same.to_whole(Rect{3, 4, 50, 60}) == Rect{3, 4, 50, 60});
    ui::Surface surface;
    int calls = 0;
    ui::draw_over(surface, same, [&](ui::Surface& on) {
        ++calls;
        CHECK(&on == &surface);
    });
    CHECK(calls == 1);
}

TEST_CASE("box scale: a place and back, also beside the picture", "[ui][picture-size]") {
    const BoxScale twice = BoxScale::over({1920, 1080}, 2);
    CHECK(twice.picture == Size{960, 540});
    CHECK(twice.corner == Point{0, 0});
    CHECK(twice.to_box(Point{0, 0}) == Point{0, 0});
    CHECK(twice.to_box(Point{1919, 1079}) == Point{959, 539});
    CHECK(twice.to_box(Point{-1, -2}) == Point{-1, -1});
    CHECK(twice.to_whole(Rect{10, 20, 30, 40}) == Rect{20, 40, 60, 80});
    CHECK(twice.to_box(Rect{21, 41, 2, 1}) == Rect{10, 20, 2, 1});  // every dot it touches
    CHECK(twice.to_box(Rect{5, 5, 0, 0}).empty());
    // A picture that is no multiple: the rest stays free at both sides.
    const BoxScale odd = BoxScale::over({1344, 1002}, 2);
    CHECK(odd.picture == Size{672, 501});
    const BoxScale three = BoxScale::over({2002, 1442}, 3);
    CHECK(three.picture == Size{666, 480});
    CHECK(three.corner == Point{2, 1});
    for (const BoxScale& s : {twice, odd, three}) {
        for (std::int32_t x = -5; x < 700; x += 7) {
            const Point p{x, x / 2};
            REQUIRE(s.to_box(s.to_whole(p)) == p);
        }
    }
}

namespace {

// A box over another screen; nothing is drawn.
class Popup final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "popup"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}
};

}  // namespace

TEST_CASE("box scale: a place of a box in the dots it is drawn with, and in the picture (#454, #532)",
          "[ui][picture-size]") {
    const BoxScale twice = BoxScale::over({1920, 1080}, 2);
    Popup popup;
    popup.set_canvas({1920, 1080}, twice, true);
    CHECK(popup.on_boxes());
    const Rect own{10, 20, 30, 40};
    // 640x480 in the middle of the boxes' 960x540.
    CHECK(popup.in_boxes(own) == Rect{170, 50, 30, 40});
    CHECK(popup.in_picture(own) == Rect{340, 100, 60, 80});
    CHECK(popup.in_frame(popup.in_picture(Point{10, 20})) == Point{10, 20});
    // Without a chosen size it is one picture.
    popup.set_canvas({960, 540});
    CHECK_FALSE(popup.on_boxes());
    CHECK(popup.in_boxes(own) == Rect{170, 50, 30, 40});
    CHECK(popup.in_picture(own) == popup.in_boxes(own));
}

TEST_CASE("box scale: a box covers what it paints, everything else keeps the smaller dots", "[ui][picture-size]") {
    ui::Surface surface;
    surface.set_size({1280, 960});
    for (std::int32_t y = 0; y < 960; ++y) {
        for (std::int32_t x = 0; x < 1280; ++x) {
            surface.pixels().put({x, y}, static_cast<std::uint8_t>(1 + (x * 3 + y * 5) % 200));
        }
    }
    const ui::Surface before = surface;
    formats::Vga6Palette other{};
    other.fill({1, 2, 3});
    ui::draw_over(surface, BoxScale::over({1280, 960}, 2), [&](ui::Surface& on) {
        REQUIRE(on.pixels().size() == Size{640, 480});
        on.pixels().fill_rect({100, 100, 50, 40}, 250);
        on.set_palette(other);
    });
    int wrong = 0;
    for (std::int32_t y = 0; y < 960; ++y) {
        for (std::int32_t x = 0; x < 1280; ++x) {
            const bool in = x >= 200 && x < 300 && y >= 200 && y < 280;
            const std::uint8_t want = in ? std::uint8_t{250} : before.pixels().at({x, y});
            wrong += surface.pixels().at({x, y}) == want ? 0 : 1;
        }
    }
    CHECK(wrong == 0);
    CHECK(surface.palette()[7] == other[7]);  // the colours a box brings stay
}

namespace {

// A full screen with one button on its boxes' picture, as the options panel of a battle.
class PanelProbe final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "panel-probe"; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] Size largest_canvas() const noexcept override { return {1920, 1080}; }
    [[nodiscard]] bool shows_more(Size /*canvas*/, Size /*than*/) const override { return true; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& surface) override { surface.fill(1); }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override {
        ui::HeldButton b = ui::held_button(pressed, {300, 200});
        b.field = box_scale().to_whole(b.field);
        b.on_boxes = true;
        return {b};
    }
    std::shared_ptr<const render::Sprite> pressed;
};

}  // namespace

TEST_CASE("box scale: a held button of a panel is drawn as large as the panel (#454)", "[ui][picture-size]") {
    auto sprite = std::make_shared<render::Sprite>();
    sprite->size = {40, 20};
    sprite->coding = render::Sprite::Coding::raw;
    sprite->bytes.assign(800, 9);
    for (const std::int32_t factor : {1, 2}) {
        CAPTURE(factor);
        ui::ScreenStack stack;
        auto probe = std::make_unique<PanelProbe>();
        probe->pressed = sprite;
        stack.push(std::move(probe));
        stack.set_canvas({1920, 1080}, {.now = factor > 1, .box_factor = factor, .other_canvases = factor > 1});
        const Rect seen = stack.box_scale().to_whole(Rect{300, 200, 40, 20});
        CHECK(seen == Rect{300 * factor, 200 * factor, 40 * factor, 20 * factor});
        ui::InputEvent press;
        press.type = ui::InputEvent::Type::mouse_down;
        press.pos = {seen.x + seen.w - 1, seen.y + seen.h - 1};
        stack.handle(press);
        ui::Surface surface;
        stack.draw(surface);
        int wrong = 0;
        for (std::int32_t y = 0; y < 1080; ++y) {
            for (std::int32_t x = 0; x < 1920; ++x) {
                wrong += surface.pixels().at({x, y}) == (seen.contains({x, y}) ? 9 : 1) ? 0 : 1;
            }
        }
        CHECK(wrong == 0);
    }
}

TEST_CASE("box scale: the note between two turns is the one of the automatic size (#454)", "[ui][picture-size]") {
    ui::TurnNoteArt art;
    art.fonts = std::make_shared<render::FontSet>();  // no letters: the frame shows where the note stands
    formats::Vga6Palette colours{};
    for (std::size_t i = 0; i < colours.size(); ++i) {
        colours[i] = {static_cast<std::uint8_t>(i % 64), static_cast<std::uint8_t>(i / 4), 20};
    }
    const auto shown = [&](Size size, std::int32_t factor) {
        ui::Surface surface;
        surface.set_size(size);
        surface.set_palette(colours);
        surface.fill(255);
        ui::draw_turn_note(surface, art, BoxScale::over(size, factor));
        return surface;
    };
    const ui::Surface before = shown({960, 540}, 1);
    const ui::Surface now = shown({1920, 1080}, 2);
    int note = 0;
    int wrong = 0;
    for (std::int32_t y = 0; y < 1080; ++y) {
        for (std::int32_t x = 0; x < 1920; ++x) {
            const std::uint8_t want = before.pixels().at({x / 2, y / 2});
            note += want == 255 ? 0 : 1;
            wrong += now.pixels().at({x, y}) == want ? 0 : 1;
        }
    }
    CHECK(note > 100);
    CHECK(wrong == 0);
}
