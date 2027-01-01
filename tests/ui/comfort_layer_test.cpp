// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The layer with messages and tooltips (#234). No game data.
#include "openmoo2/ui/comfort_layer.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/text.hpp"

using namespace openmoo2;

TEST_CASE("comfort layer: a hint box stays inside the picture and away from the pointer", "[ui][comforts]") {
    for (const render::Size screen : {render::Size{640, 480}, render::Size{960, 480}}) {
        for (std::int32_t y = 0; y < screen.h; y += 37) {
            for (std::int32_t x = 0; x < screen.w; x += 41) {
                const render::Rect r = ui::hint_rect({200, 45}, {x, y}, screen);
                CHECK(r.x >= 0);
                CHECK(r.y >= 0);
                CHECK(r.x + r.w <= screen.w);
                CHECK(r.y + r.h <= screen.h);
                CHECK_FALSE(r.contains({x, y}));
            }
        }
    }
}

// #893: with "Larger boxes" messages and tooltips grow like the questions, and leave free what they speak of.
TEST_CASE("comfort layer: larger messages and tooltips never cover what they are about", "[ui][comforts][access]") {
    CHECK(ui::larger_hint({640, 480}) == 2);
    CHECK(ui::larger_hint({854, 480}) == 2);
    CHECK(ui::larger_hint({1280, 720}) == 3);
    const auto inside = [](const render::Rect& r, render::Size screen) {
        return r.x >= 0 && r.y >= 0 && r.x + r.w <= screen.w && r.y + r.h <= screen.h;
    };
    int larger = 0, all = 0;
    for (const render::Size screen : {render::Size{640, 480}, render::Size{854, 480}, render::Size{1280, 720}}) {
        const std::int32_t factor = ui::larger_hint(screen);
        for (const render::Size thing : {render::Size{1, 1}, render::Size{24, 16}, render::Size{90, 60}}) {
            for (std::int32_t y = 0; y + thing.h <= screen.h; y += 29) {
                for (std::int32_t x = 0; x + thing.w <= screen.w; x += 31) {
                    const render::Rect about{x, y, thing.w, thing.h};
                    const render::Point at{x + thing.w / 2, y + thing.h / 2};
                    for (const render::Size text : {render::Size{90, 11}, render::Size{230, 44}}) {
                        const ui::HintPlace p = ui::tooltip_place(text, at, about, screen, factor);
                        CHECK(inside(p.box, screen));
                        CHECK_FALSE(p.box.contains(at));
                        ++all;
                        if (p.factor > 1) {
                            ++larger;
                            CHECK(render::intersect(p.box, about).empty());
                        } else {
                            CHECK(p.box == ui::hint_rect(text, at, screen));
                        }
                    }
                    const std::vector<render::Rect> places{about};
                    const ui::HintPlace m = ui::message_place({140, 11}, screen, places, factor);
                    CHECK(inside(m.box, screen));
                    CHECK((m.factor == 1 || render::intersect(m.box, about).empty()));
                }
            }
        }
    }
    CHECK(larger > all * 9 / 10);
    // Without the switch both are where they always were.
    CHECK(ui::tooltip_place({90, 11}, {300, 200}, {}, {640, 480}, 1) ==
          ui::HintPlace{ui::hint_rect({90, 11}, {300, 200}, {640, 480}), 1});
    CHECK(ui::message_place({140, 11}, {640, 480}, {}, 1) == ui::HintPlace{{243, 6, 154, 21}, 1});
    CHECK(ui::message_place({140, 11}, {640, 480}, {}, 2) == ui::HintPlace{{166, 6, 308, 42}, 2});
}

namespace {

// What a message of these words covers on a picture of this size: everything that is no longer empty. Every sign is
// five dots wide.
render::Rect message_covers(const std::string& text, render::Size size) {
    render::FontSet fonts;
    for (render::FontFace& face : fonts.faces) {
        face.height = 8;
        for (std::size_t c = '!'; c <= '~'; ++c) {
            face.advance[c] = 5;
            face.glyphs[c] = {{0, 0, 1}, {4, 7, 1}};
        }
        face.advance[' '] = 5;
    }
    ui::Surface surface;
    surface.set_size(size);
    formats::Vga6Palette palette{};
    for (std::size_t i = 1; i < palette.size(); ++i) {
        palette[i] = {static_cast<std::uint8_t>(i % 64), static_cast<std::uint8_t>(i % 64),
                      static_cast<std::uint8_t>(i % 64)};
    }
    surface.set_palette(palette);
    surface.fill(200);
    ui::draw_message(surface, fonts, text, {}, 1, {});
    std::int32_t left = size.w, top = size.h, right = -1, bottom = -1;
    for (std::int32_t y = 0; y < size.h; ++y) {
        for (std::int32_t x = 0; x < size.w; ++x) {
            if (surface.pixels().at({x, y}) != 200) {
                left = std::min(left, x);
                top = std::min(top, y);
                right = std::max(right, x);
                bottom = std::max(bottom, y);
            }
        }
    }
    return {left, top, right - left + 1, bottom - top + 1};
}

}  // namespace

TEST_CASE("comfort layer: a folder with a long name without blanks stays in the message's box (#2923)",
          "[ui][comforts]") {
    for (const render::Size size : {render::Size{640, 480}, {1280, 540}}) {
        for (const std::size_t letters : {20U, 90U, 104U, 190U, 299U, 5000U}) {
            for (const std::string& folder :
                 {std::string(letters, 'x'), "C:\\games\\" + std::string(letters, 'x'),
                  "/home/" + std::string(letters / 2, 'x') + "/" + std::string(letters / 2, 'y')}) {
                CAPTURE(size.w, letters, folder.substr(0, 12));
                const render::Rect box = message_covers("Picture saved:\nOpenMOO2.png\nin the folder " + folder, size);
                CHECK(box.x > 0);
                CHECK(box.x + box.w < size.w);
                CHECK(box.w <= ui::kHintTextWidth + 2 * 20);
                CHECK(box.y + box.h < size.h / 2);
            }
        }
    }
    // What fits is not broken: the box of two lines is as high as ever.
    const std::int32_t two = message_covers("one\ntwo", {640, 480}).h;
    CHECK(message_covers("one\nC:\\games\\pictures", {640, 480}).h == two);
}

TEST_CASE("comfort layer: a tooltip waits for the pointer to rest and leaves with it", "[ui][comforts]") {
    ui::ComfortLayer layer;
    layer.set_source([](render::Point p) { return p.x < 100 ? std::string{"left"} : std::string{}; });
    const auto rest = [&] {
        for (int i = 0; i < ui::kTooltipDelayTicks; ++i) {
            layer.tick();
        }
    };
    layer.pointer({10, 10});
    layer.tick();
    CHECK(layer.shown_tooltip().empty());
    rest();
    CHECK(layer.shown_tooltip() == "left");
    layer.pointer({20, 10});  // still the same thing
    CHECK(layer.shown_tooltip() == "left");
    layer.pointer({200, 10});
    CHECK(layer.shown_tooltip().empty());
    rest();
    CHECK(layer.shown_tooltip().empty());
    layer.pointer({10, 10});
    rest();
    layer.hide_tooltip();
    rest();
    CHECK(layer.shown_tooltip().empty());  // after a click it waits for the next move
    layer.message("saved");
    for (int i = 0; i < ui::kMessageTicks; ++i) {
        CHECK(layer.shown_message() == "saved");
        layer.tick();
    }
    CHECK(layer.shown_message().empty());
    // A whole sentence stays until it can be read (#1084).
    const std::string sentence(180, 'x');
    layer.message(sentence);
    for (int i = 0; i < 180 * ui::kMessageLetterTicks; ++i) {
        REQUIRE(layer.shown_message() == sentence);
        layer.tick();
    }
    CHECK(layer.shown_message().empty());
}

// F11, a dragged edge or a setting: the pointer rests, but the picture under it is another one (#1554).
TEST_CASE("comfort layer: a tooltip goes when the picture lies in the window in another way", "[ui][comforts]") {
    ui::ComfortLayer layer;
    layer.set_source([](render::Point at) { return at.x < 300 ? std::string{"left"} : std::string{}; });
    const auto rest = [&layer] {
        for (int i = 0; i < 2 * ui::kTooltipDelayTicks; ++i) {
            layer.tick();
        }
    };
    layer.pointer({100, 50});
    rest();
    REQUIRE(layer.shown_tooltip() == "left");
    // A setting: it stays away until the pointer moves.
    layer.picture_moved(std::nullopt);
    CHECK(layer.shown_tooltip().empty());
    rest();
    CHECK(layer.shown_tooltip().empty());
    layer.pointer({101, 50});
    rest();
    CHECK(layer.shown_tooltip() == "left");
    // Another window: it comes again after the usual rest, also where the pointer points to the same dot as before.
    for (const render::Point at : {render::Point{150, 80}, render::Point{150, 80}}) {
        layer.picture_moved(at);
        CHECK(layer.shown_tooltip().empty());
        rest();
        CHECK(layer.shown_tooltip() == "left");
    }
    // Or not, where the pointer points to something else now.
    layer.picture_moved(render::Point{400, 80});
    rest();
    CHECK(layer.shown_tooltip().empty());
}

TEST_CASE("pointer size: a tooltip begins under a larger pointer (#2425)", "[ui][comforts]") {
    const render::Size text{90, 11}, screen{640, 480};
    const render::Point at{300, 200};
    const render::Rect usual = ui::hint_rect(text, at, screen);
    CHECK(ui::pointer_gap(100, 0) == ui::kPointerGap);
    CHECK(ui::pointer_gap(75, 0) == ui::kPointerGap);
    CHECK(ui::pointer_gap(300, 0) == 62);
    CHECK(ui::pointer_gap(200, 63) == 63);  // our own arrow, for a system pointer that is large already
    CHECK(ui::pointer_gap(200, 32) == 32);  // a small one: right below it (#2620)
    CHECK(ui::pointer_gap(100, 5) == ui::kPointerGap);
    CHECK(ui::hint_rect(text, at, screen, ui::pointer_gap(100, 0)) == usual);
    CHECK(ui::hint_rect(text, at, screen, ui::pointer_gap(300, 0)).y == at.y + 62);
    for (const int pointer : {100, 200, 400}) {
        const ui::HintPlace p = ui::tooltip_place(text, at, {}, screen, 2, ui::pointer_gap(pointer, 0));
        CHECK(p.factor == 2);
        CHECK_FALSE(p.box.contains(at));
        CHECK((p.box.y >= at.y + 14 + 24 * (pointer - 100) / 100 || p.box.y + p.box.h <= at.y));
    }
}
