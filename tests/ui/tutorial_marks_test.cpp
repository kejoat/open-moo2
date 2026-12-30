// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The marks of the tutorial (#527): the game's own means for every kind of place, never a closed frame, still with calm
// pictures, found without colour. No game data, but for the last test.
#include "openmoo2/ui/tutorial_marks.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"

using namespace openmoo2;
using Kind = ui::TutorialMarkKind;

namespace {

constexpr render::Rect kPlace{100, 100, 60, 24};

// The accessibility switches for one test.
struct Access {
    explicit Access(bool calm, bool signs) {
        AccessSettings switches;
        switches.calm = calm;
        switches.signs = signs;
        ui::set_access_look(switches, Language::english);
    }
    ~Access() { ui::set_access_look({}, Language::english); }
    Access(const Access&) = delete;
    Access& operator=(const Access&) = delete;
    Access(Access&&) = delete;
    Access& operator=(Access&&) = delete;
};

// A grey ramp as the palette and a picture that is dark ground (colour 5) with something of colour 30 in the place.
ui::Surface screen() {
    ui::Surface s;
    formats::Vga6Palette grey{};
    for (std::size_t i = 0; i < grey.size(); ++i) {
        const auto v = static_cast<std::uint8_t>(std::min<std::size_t>(i, 63));
        grey[i] = {v, v, v};
    }
    s.set_palette(grey);
    s.pixels().fill_rect({0, 0, 640, 480}, 5);
    s.pixels().fill_rect({110, 105, 20, 10}, 30);
    return s;
}

// Brackets as the game's: arms of two pixels at the four corners of 35 x 35, four pictures from bright to dark.
ui::TutorialMarkArt brackets() {
    ui::TutorialMarkArt art;
    for (std::int16_t step = 8; step >= 2; step = static_cast<std::int16_t>(step - 2)) {
        ui::PixelImage image({35, 35});
        for (std::int32_t y = 0; y < 35; ++y) {
            for (std::int32_t x = 0; x < 35; ++x) {
                const std::int32_t dx = std::min(x, 34 - x);
                const std::int32_t dy = std::min(y, 34 - y);
                if (dx < 9 && dy < 9 && (dx < 2 || dy < 2)) {
                    image.set(x, y, step);
                }
            }
        }
        art.brackets.push_back(std::move(image));
    }
    return art;
}

ui::Surface drawn(const ui::TutorialMark& mark, std::uint32_t tick, const ui::TutorialMarkArt* art) {
    ui::Surface s = screen();
    const formats::Vga6Palette palette = s.palette();
    ui::NativePainter painter(s, palette, nullptr);
    ui::draw_tutorial_mark(painter, art, mark, tick);
    return s;
}

// How many pixels differ from the picture without a mark.
std::ptrdiff_t changed(const ui::Surface& s) {
    const ui::Surface plain = screen();
    std::ptrdiff_t n = 0;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            n += s.pixels().at({x, y}) != plain.pixels().at({x, y}) ? 1 : 0;
        }
    }
    return n;
}

// The picture of a button that is lit: colour 60.
render::Sprite lit_picture() {
    render::Sprite s;
    s.size = {60, 24};
    s.coding = render::Sprite::Coding::raw;
    s.bytes.assign(60 * 24, 60);
    return s;
}

}  // namespace

TEST_CASE("tutorial marks: a mark begins lit, goes slowly and comes back; calm pictures keep it lit",
          "[ui][tutorial]") {
    CHECK(ui::mark_level(0) == ui::kMarkLevels);
    CHECK(ui::mark_level(ui::kMarkPeriod / 2) == 0);
    CHECK(ui::mark_level(ui::kMarkPeriod) == ui::kMarkLevels);
    for (std::uint32_t t = 0; t < 2 * ui::kMarkPeriod; ++t) {
        const std::int32_t step = ui::mark_level(t + 1) - ui::mark_level(t);
        CHECK((step >= -1 && step <= 1));  // no jump
    }
    const Access calm(true, false);
    for (std::uint32_t t = 0; t < ui::kMarkPeriod; ++t) {
        CHECK(ui::mark_level(t) == ui::kMarkLevels);
    }
}

TEST_CASE("tutorial marks: a button shows its own lit picture, only in its place", "[ui][tutorial]") {
    const render::Sprite lit = lit_picture();
    const ui::TutorialMark mark{.kind = Kind::button, .place = kPlace, .lit = &lit, .lit_at = {kPlace.x, kPlace.y}};
    const ui::TutorialMarkArt art = brackets();
    const ui::Surface bright = drawn(mark, 0, &art);
    CHECK(bright.pixels().at({101, 101}) == 60);
    CHECK(changed(bright) == 60 * 24);  // nothing around it: no frame, no brackets
    CHECK(changed(drawn(mark, ui::kMarkPeriod / 2, &art)) == 0);
    const std::uint8_t half = drawn(mark, ui::kMarkPeriod / 4, &art).pixels().at({101, 101});
    CHECK((half > 20 && half < 50));
}

TEST_CASE("tutorial marks: the glow lies on the button's own letters, wherever the held picture has them (#1810)",
          "[ui][tutorial]") {
    constexpr std::uint8_t kOrange = 200;
    // A word of three letters, 4 x 7 with a gap of 2, at a place of a picture.
    const auto word = [](render::Point at, const auto& put) {
        for (std::int32_t letter = 0; letter < 3; ++letter) {
            for (std::int32_t y = 0; y < 7; ++y) {
                for (std::int32_t x = 0; x < 4 - letter; ++x) {
                    put(at.x + letter * 6 + x, at.y + y);
                }
            }
        }
    };
    for (const std::uint8_t ink : {std::uint8_t{2}, std::uint8_t{60}}) {  // dark letters, and light ones as on TURN
        for (const render::Point moved : {render::Point{0, 0}, {1, 1}, {2, 2}, {2, 1}, {-1, 3}}) {
            CAPTURE(static_cast<int>(ink), moved.x, moved.y);
            render::Sprite lit = lit_picture();
            lit.bytes.assign(lit.bytes.size(), 25);  // the metal of the held button is darker
            word({20 + moved.x, 8 + moved.y}, [&](std::int32_t x, std::int32_t y) {
                lit.bytes[static_cast<std::size_t>(y) * 60 + static_cast<std::size_t>(x)] = kOrange;
            });
            for (const std::uint32_t tick : {0U, ui::kMarkPeriod / 4, ui::kMarkPeriod / 2}) {
                ui::Surface s = screen();
                formats::Vga6Palette palette = s.palette();
                palette[kOrange] = {63, 36, 0};
                s.set_palette(palette);
                s.pixels().fill_rect(kPlace, 35);
                word({kPlace.x + 20, kPlace.y + 8},
                     [&](std::int32_t x, std::int32_t y) { s.pixels().put({x, y}, ink); });
                const ui::Surface before = s;
                ui::NativePainter painter(s, palette, nullptr);
                ui::draw_tutorial_mark(
                    painter, nullptr,
                    {.kind = Kind::button, .place = kPlace, .lit = &lit, .lit_at = {kPlace.x, kPlace.y}}, tick);
                int glowing = 0;
                for (std::int32_t y = 0; y < 480; ++y) {
                    for (std::int32_t x = 0; x < 640; ++x) {
                        if (s.pixels().at({x, y}) != before.pixels().at({x, y})) {
                            REQUIRE(before.pixels().at({x, y}) == ink);  // nothing but its letters
                            ++glowing;
                        }
                    }
                }
                CHECK(glowing == (tick == ui::kMarkPeriod / 2 ? 0 : (4 + 3 + 2) * 7));
            }
        }
    }
}

TEST_CASE("tutorial marks: a button the player holds down gets no second word (#1810)", "[ui][tutorial]") {
    constexpr std::uint8_t kOrange = 200;
    render::Sprite lit = lit_picture();
    lit.bytes.assign(lit.bytes.size(), 35);
    for (std::size_t y = 8; y < 15; ++y) {
        for (std::size_t x = 20; x < 24; ++x) {
            lit.bytes[y * 60 + x] = kOrange;
        }
    }
    ui::Surface s = screen();
    formats::Vga6Palette palette = s.palette();
    palette[kOrange] = {63, 36, 0};  // about as light as the metal
    s.set_palette(palette);
    s.draw(lit, {kPlace.x, kPlace.y});
    s.pixels().fill_rect({kPlace.x + 30, kPlace.y + 6, 4, 9}, 2);  // something dark beside the word
    const ui::Surface before = s;
    ui::NativePainter painter(s, palette, nullptr);
    ui::draw_tutorial_mark(painter, nullptr,
                           {.kind = Kind::button, .place = kPlace, .lit = &lit, .lit_at = {kPlace.x, kPlace.y}}, 0);
    int changed_dots = 0;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            changed_dots += s.pixels().at({x, y}) != before.pixels().at({x, y}) ? 1 : 0;
        }
    }
    CHECK(changed_dots == 0);
}

TEST_CASE("tutorial marks: a button that sinks is shown whole or not at all", "[ui][tutorial]") {
    const render::Sprite lit = lit_picture();
    const ui::TutorialMark mark{
        .kind = Kind::button, .place = kPlace, .lit = &lit, .lit_at = {kPlace.x, kPlace.y}, .sinks = true};
    for (std::uint32_t t = 0; t < ui::kMarkPeriod; ++t) {
        const std::uint8_t c = drawn(mark, t, nullptr).pixels().at({101, 101});
        CHECK((c == 60 || c == 5));
    }
}

TEST_CASE("tutorial marks: figures, words and people get brighter, the ground stays", "[ui][tutorial]") {
    for (const Kind kind : {Kind::figure, Kind::line, Kind::colonists}) {
        const ui::Surface s = drawn({.kind = kind, .place = kPlace}, 0, nullptr);
        CHECK(s.pixels().at({111, 106}) > 30);
        CHECK(s.pixels().at({101, 101}) == 5);
        CHECK(changed(s) == 20 * 10);
    }
    // Only the named parts.
    const ui::Surface s = drawn({.kind = Kind::colonists, .place = kPlace, .parts = {{110, 105, 5, 10}}}, 0, nullptr);
    CHECK(changed(s) == 5 * 10);
}

TEST_CASE("tutorial marks: star, planet and fleet get the game's brackets, open between the corners",
          "[ui][tutorial]") {
    const ui::TutorialMarkArt art = brackets();
    for (const Kind kind : {Kind::star, Kind::planet, Kind::fleet}) {
        for (const render::Rect place : {render::Rect{200, 200, 35, 35}, {200, 200, 16, 14}, {630, 470, 35, 35}}) {
            for (const std::uint32_t tick : {0U, ui::kMarkPeriod / 2}) {
                const ui::Surface s = drawn({.kind = kind, .place = place}, tick, &art);
                CHECK(s.pixels().at({place.x, place.y}) != 5);
                if (place.x + place.w < 640) {
                    CHECK(s.pixels().at({place.x + place.w - 1, place.y + place.h - 1}) != 5);
                    CHECK(s.pixels().at({place.x + place.w / 2, place.y}) == 5);  // no closed frame
                    CHECK(s.pixels().at({place.x, place.y + place.h / 2}) == 5);
                }
            }
        }
    }
}

TEST_CASE("tutorial marks: calm or with signs every place has brackets, so its shape tells it",
          "[ui][tutorial][access]") {
    const ui::TutorialMarkArt art = brackets();
    const render::Sprite lit = lit_picture();
    for (const bool calm : {false, true}) {
        const Access access(calm, !calm);
        for (const Kind kind : {Kind::button, Kind::figure, Kind::line, Kind::colonists}) {
            const ui::TutorialMark mark{.kind = kind, .place = kPlace, .lit = &lit, .lit_at = {kPlace.x, kPlace.y}};
            CHECK(drawn(mark, ui::kMarkPeriod / 2, &art).pixels().at({kPlace.x - 3, kPlace.y - 3}) != 5);
        }
    }
}

TEST_CASE("tutorial marks: a star has a steady ring of light with calm pictures only (#2463)",
          "[ui][tutorial][access]") {
    constexpr render::Rect kStar{300, 200, 35, 35}, kWhole{0, 0, 640, 480};
    const auto ringed = [&] {
        ui::Surface s = screen();
        s.pixels().fill_rect({317, 250, 1, 10}, 30);  // a stroke of a letter on the ring
        const formats::Vga6Palette palette = s.palette();
        ui::NativePainter painter(s, palette, nullptr);
        ui::draw_star_ring(painter, {.kind = Kind::star, .place = kStar, .ring_in = kWhole});
        return s;
    };
    const ui::Surface without = ringed();
    CHECK(without.pixels().at({317, 178}) == 5);
    const Access calm(true, false);
    const ui::Surface s = ringed();
    const auto light = [&s](std::int32_t x, std::int32_t y) { return int{s.pixels().at({x, y})}; };
    // Bright all round at the same distance, dark inside with the star and outside.
    int lit = 0;
    for (std::int32_t y = 150; y < 285; ++y) {
        for (std::int32_t x = 250; x < 385; ++x) {
            const double far = std::hypot(x - 317.0, y - 217.0);
            const bool letter = x == 317 && y >= 250 && y < 260;
            if (letter) {
                CHECK(light(x, y) == 30);  // it lies before the ring
            } else if (std::abs(x - 317) <= 1 && y > 250 && y < 259) {
                CHECK(light(x, y) == 5);  // and has a dark gap round it
            } else if (far < 31 || far > 46) {
                CHECK(light(x, y) == 5);
            } else {
                CHECK(light(x, y) >= 5);
                lit += light(x, y) > 40 ? 1 : 0;
            }
        }
    }
    CHECK(lit > 300);
    // Nothing of it hangs on the time: the ring has no tick at all, and the mark in it stands still.
    const ui::TutorialMarkArt art = brackets();
    const ui::TutorialMark mark{.kind = Kind::star, .place = kStar};
    CHECK(changed(drawn(mark, 0, &art)) == changed(drawn(mark, ui::kMarkPeriod / 2, &art)));
    // At the edge of the picture only what lies in it.
    ui::Surface edge = screen();
    const formats::Vga6Palette palette = edge.palette();
    ui::NativePainter painter(edge, palette, nullptr);
    ui::draw_star_ring(painter, {.kind = Kind::star, .place = {-10, 460, 35, 35}, .ring_in = kWhole});
    CHECK(changed(edge) > 0);
}

TEST_CASE("tutorial marks: the ring of a star stays on the map and leaves out the boxes over it (#2463)",
          "[ui][tutorial][access]") {
    const Access calm(true, false);
    constexpr render::Rect kStar{300, 200, 35, 35}, kMap{290, 0, 200, 240}, kBox{330, 150, 60, 60};
    const auto drawn_with = [&](const ui::TutorialMark& mark) {
        ui::Surface s = screen();
        const formats::Vga6Palette palette = s.palette();
        ui::NativePainter painter(s, palette, nullptr);
        ui::draw_star_ring(painter, mark);
        return s;
    };
    const ui::Surface all = drawn_with({.kind = Kind::star, .place = kStar, .ring_in = render::Rect{0, 0, 640, 480}});
    const ui::Surface cut = drawn_with({.kind = Kind::star, .place = kStar, .ring_in = kMap, .ring_out = {kBox}});
    const ui::Surface plain = screen();
    int left_out = 0, kept = 0;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const render::Point at{x, y};
            const bool lit = all.pixels().at(at) != plain.pixels().at(at);
            if (lit) {
                CHECK(ui::star_ring_area(kStar).contains(at));
            }
            if (!kMap.contains(at) || kBox.contains(at)) {
                CHECK(cut.pixels().at(at) == plain.pixels().at(at));
                left_out += lit ? 1 : 0;
            } else {
                CHECK(cut.pixels().at(at) == all.pixels().at(at));
                kept += lit ? 1 : 0;
            }
        }
    }
    CHECK(left_out > 100);
    CHECK(kept > 100);
    // A star of the editor's small map has no such place, so it has no ring.
    CHECK(changed(drawn_with({.kind = Kind::star, .place = kStar})) == 0);
}

namespace {

// How many pixels of a picture are clearly brighter than without the mark, in `area`.
int lit_dots(const ui::Surface& s, const render::Rect& area) {
    const ui::Surface plain = screen();
    int n = 0;
    for (std::int32_t y = area.y; y < area.y + area.h; ++y) {
        for (std::int32_t x = area.x; x < area.x + area.w; ++x) {
            n += s.pixels().at({x, y}) > plain.pixels().at({x, y}) + 10 ? 1 : 0;
        }
    }
    return n;
}

}  // namespace

TEST_CASE("tutorial marks: light instead of brackets is a closed frame with round corners round every kind (#2501)",
          "[ui][tutorial]") {
    const ui::TutorialMarkArt art = brackets();
    const render::Sprite lit = lit_picture();
    for (const Kind kind : {Kind::button, Kind::planet, Kind::fleet, Kind::figure, Kind::line, Kind::colonists}) {
        CAPTURE(static_cast<int>(kind));
        ui::TutorialMark mark{.kind = kind, .place = kPlace, .lit = &lit, .lit_at = {kPlace.x, kPlace.y}};
        const ui::Surface without = drawn(mark, 0, &art);
        CHECK(ui::mark_light_area(mark).empty());
        mark.light = true;
        const ui::Surface s = drawn(mark, 0, &art);
        constexpr std::int32_t away = 4;
        const std::int32_t left = kPlace.x - away, top = kPlace.y - away;
        const std::int32_t right = kPlace.x + kPlace.w - 1 + away, low = kPlace.y + kPlace.h - 1 + away;
        for (std::int32_t x = left + 9; x <= right - 9; ++x) {
            CHECK(s.pixels().at({x, top}) > 45);
            CHECK(s.pixels().at({x, low}) > 45);
        }
        for (std::int32_t y = top + 9; y <= low - 9; ++y) {
            CHECK(s.pixels().at({left, y}) > 45);
            CHECK(s.pixels().at({right, y}) > 45);
        }
        for (const render::Point corner : {render::Point{left - 2, top - 2}, {right + 2, low + 2}}) {
            CHECK(s.pixels().at(corner) == 5);  // round, and none of the brackets
        }
        // What the place itself shows inside of the light is as without it, and nothing changes farther away.
        CHECK(s.pixels().at({kPlace.x + 30, kPlace.y + 12}) == without.pixels().at({kPlace.x + 30, kPlace.y + 12}));
        const render::Rect area = ui::mark_light_area(mark);
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                if (!area.contains({x, y})) {
                    REQUIRE(s.pixels().at({x, y}) == 5);
                }
            }
        }
    }
}

TEST_CASE("tutorial marks: the light comes and goes with the mark and never goes out; calm pictures keep it (#2501)",
          "[ui][tutorial][access]") {
    constexpr render::Point kOnFrame{130, 96}, kOnRing{317, 178};
    const ui::TutorialMark star{
        .kind = Kind::star, .place = {300, 200, 35, 35}, .ring_in = render::Rect{0, 0, 640, 480}, .light = true};
    const auto at = [&](std::uint32_t tick) {
        ui::Surface s = screen();
        const formats::Vga6Palette palette = s.palette();
        ui::NativePainter painter(s, palette, nullptr);
        ui::draw_tutorial_mark(painter, nullptr, {.kind = Kind::planet, .place = kPlace, .light = true}, tick);
        ui::draw_star_ring(painter, star, tick);
        return std::pair{int{s.pixels().at(kOnFrame)}, int{s.pixels().at(kOnRing)}};
    };
    const auto bright = at(0), dark = at(ui::kMarkPeriod / 2);
    CHECK(bright.first > 45);
    CHECK(bright.second > 45);
    CHECK((dark.first > 10 && dark.first < 30));
    CHECK((dark.second > 10 && dark.second < 30));
    const Access calm(true, false);
    CHECK(at(0) == bright);
    CHECK(at(ui::kMarkPeriod / 2) == bright);
}

TEST_CASE("tutorial marks: with light a star has its ring and neither brackets nor a frame (#2501)", "[ui][tutorial]") {
    constexpr render::Rect kStar{300, 200, 35, 35}, kWhole{0, 0, 640, 480};
    const ui::TutorialMarkArt art = brackets();
    const ui::TutorialMark mark{.kind = Kind::star, .place = kStar, .ring_in = kWhole, .light = true};
    CHECK(changed(drawn(mark, 0, &art)) == 0);  // the ring lies behind it, drawn before
    CHECK(ui::mark_light_area(mark) == ui::star_ring_area(kStar));
    ui::Surface s = screen();
    const formats::Vga6Palette palette = s.palette();
    ui::NativePainter painter(s, palette, nullptr);
    ui::draw_star_ring(painter, mark);
    CHECK(lit_dots(s, ui::star_ring_area(kStar)) > 300);
}

TEST_CASE("tutorial marks: a nebula and the dots of an empire's area do not break the ring of light (#2501, #2516)",
          "[ui][tutorial][access]") {
    // The ring of the player's light, and that of the calm pictures alone.
    const bool light = GENERATE(true, false);
    CAPTURE(light);
    const Access access(!light, false);
    constexpr render::Rect kStar{300, 200, 35, 35}, kWhole{0, 0, 640, 480};
    // How many dots of the ring's middle line are lit, of 100.
    const auto ringed = [&](const auto& ground) {
        ui::Surface s = screen();
        ground(s.pixels());
        const formats::Vga6Palette palette = s.palette();
        ui::NativePainter painter(s, palette, nullptr);
        ui::draw_star_ring(painter, {.kind = Kind::star, .place = kStar, .ring_in = kWhole, .light = light});
        int lit = 0;
        for (int i = 0; i < 100; ++i) {
            const double turn = i * 0.0628318;
            const double radius = std::hypot(35, 35) / 2.0 + 14.0;
            const render::Point at{static_cast<std::int32_t>(std::lround(317 + radius * std::cos(turn))),
                                   static_cast<std::int32_t>(std::lround(217 + radius * std::sin(turn)))};
            lit += s.pixels().at(at) > 45 ? 1 : 0;
        }
        return lit;
    };
    CHECK(ringed([](render::Framebuffer8&) {}) == 100);
    CHECK(ringed([](render::Framebuffer8& on) { on.fill_rect({200, 100, 117, 300}, 40); }) >= 95);  // a nebula
    for (const std::int32_t shift : {0, 1}) {  // one dot in four, in rows or as the glow has them
        CHECK(ringed([shift](render::Framebuffer8& on) {
                  for (std::int32_t y = 100; y < 340; y += 2) {
                      for (std::int32_t x = 200; x < 440; x += 4) {
                          on.put({x + (y / 2 % 2) * 2 * shift, y}, 26);
                          on.put({x + 2 - shift, y + shift}, 26);
                      }
                  }
              }) >= 95);
    }
    // A star on the ring stays in front of it, and so do the letters of a dim name.
    CHECK(ringed([](render::Framebuffer8& on) { on.fill_rect({345, 210, 14, 14}, 60); }) >= 95);
    ui::Surface s = screen();
    for (std::int32_t letter = 0; letter < 4; ++letter) {
        s.pixels().fill_rect({308 + letter * 6, 250, 2, 9}, 26);
    }
    const formats::Vga6Palette palette = s.palette();
    ui::NativePainter painter(s, palette, nullptr);
    ui::draw_star_ring(painter, {.kind = Kind::star, .place = kStar, .ring_in = kWhole, .light = light});
    for (std::int32_t letter = 0; letter < 4; ++letter) {
        CHECK(s.pixels().at({308 + letter * 6, 255}) == 26);
        CHECK(s.pixels().at({307 + letter * 6, 255}) == 5);
    }
}

TEST_CASE("tutorial marks: words stay readable under the light, thin lines of the metal do not break it (#2501)",
          "[ui][tutorial]") {
    ui::Surface s = screen();
    s.pixels().fill_rect({60, 92, 200, 3}, 35);  // a line between two cells, just over the frame's upper side
    for (std::int32_t letter = 0; letter < 5; ++letter) {
        s.pixels().fill_rect({110 + letter * 7, 124, 2, 8}, 45);  // letters the lower side goes over
    }
    const formats::Vga6Palette palette = s.palette();
    ui::NativePainter painter(s, palette, nullptr);
    ui::draw_tutorial_mark(painter, nullptr, {.kind = Kind::planet, .place = kPlace, .light = true}, 0);
    for (std::int32_t letter = 0; letter < 5; ++letter) {
        for (std::int32_t y = 124; y < 132; ++y) {
            const std::int32_t x = 110 + letter * 7;
            CHECK(s.pixels().at({x, y}) == 45);
            CHECK(s.pixels().at({x - 1, y}) == 5);  // the dark gap beside it
            CHECK(s.pixels().at({x + 2, y}) == 5);
        }
    }
    CHECK(s.pixels().at({150, 127}) > 45);
    for (std::int32_t x = 110; x < 150; ++x) {
        CHECK(s.pixels().at({x, 94}) > 40);
    }
}

TEST_CASE("tutorial marks: round a line the light stands close to its words, not round all that can be clicked (#2501)",
          "[ui][tutorial]") {
    constexpr render::Rect kField{100, 100, 200, 40}, kWords{112, 98, 60, 10};  // the words reach out of the field
    ui::TutorialMark mark{.kind = Kind::line, .place = kField, .light = true, .words = kWords};
    const ui::Surface s = drawn(mark, 0, nullptr);
    CHECK(s.pixels().at({140, 95}) > 45);   // over the words
    CHECK(s.pixels().at({150, 110}) > 45);  // and right below them
    CHECK(s.pixels().at({105, 103}) > 45);
    CHECK(s.pixels().at({178, 103}) > 45);
    CHECK(s.pixels().at({140, 143}) == 5);  // nothing at the end of the field
    CHECK(s.pixels().at({303, 120}) == 5);
    const render::Rect area = ui::mark_light_area(mark);
    CHECK(render::intersect(area, kWords) == kWords);
    CHECK(area.y + area.h < kField.y + kField.h);
    // Without light the words change nothing.
    mark.light = false;
    const ui::Surface with = drawn(mark, 0, nullptr);
    mark.words.reset();
    const ui::Surface without = drawn(mark, 0, nullptr);
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            REQUIRE(with.pixels().at({x, y}) == without.pixels().at({x, y}));
        }
    }
}

TEST_CASE("tutorial marks: a mark with a frame of its own has it in every look, and only one (#2613, #2617)",
          "[ui][tutorial]") {
    constexpr render::Rect kFrame{90, 90, 150, 70};
    const ui::TutorialMarkArt art = brackets();
    ui::TutorialMark mark{.kind = Kind::line, .place = kPlace, .words = kPlace};
    const auto on_corner = [&] { return drawn(mark, 0, &art).pixels().at({kFrame.x, kFrame.y}); };
    CHECK(on_corner() == 5);
    mark.frame = kFrame;
    CHECK(on_corner() != 5);
    const ui::Surface corners = drawn(mark, 0, &art);
    CHECK(corners.pixels().at({kFrame.x + kFrame.w - 1, kFrame.y + kFrame.h - 1}) != 5);
    CHECK(corners.pixels().at({kFrame.x + 70, kFrame.y}) == 5);  // corners, no closed frame
    mark.light = true;
    const ui::Surface light = drawn(mark, 0, &art);
    CHECK(light.pixels().at({kFrame.x + 70, kFrame.y}) > 45);
    CHECK(light.pixels().at({kFrame.x + 70, kFrame.y + kFrame.h - 1}) > 45);
    CHECK(light.pixels().at({130, 96}) == 5);  // none round the place itself
    CHECK(render::intersect(ui::mark_light_area(mark), kFrame) == kFrame);
    // What looks like letters on the line itself, as the corners of a table do, does not break it.
    ui::Surface table = screen();
    for (std::int32_t k = 0; k < 4; ++k) {
        table.pixels().fill_rect({kFrame.x + 60 + k * 6, kFrame.y - 3, 2, 7}, 45);
    }
    const formats::Vga6Palette palette = table.palette();
    ui::NativePainter painter(table, palette, nullptr);
    ui::draw_tutorial_mark(painter, nullptr, mark, 0);
    for (std::int32_t x = kFrame.x + 12; x < kFrame.x + kFrame.w - 12; ++x) {
        CHECK(table.pixels().at({x, kFrame.y}) > 45);
    }
    // The one beside it glows, and has no frame.
    mark.frame.reset();
    mark.framed = true;
    CHECK(ui::mark_light_area(mark).empty());
    for (const bool lit : {false, true}) {
        mark.light = lit;
        const Access signs(false, true);
        const ui::Surface s = drawn(mark, 0, &art);
        CHECK(lit_dots(s, {80, 80, 170, 15}) == 0);
        CHECK(s.pixels().at({115, 110}) > 30);
    }
}

TEST_CASE("tutorial marks: buttons side by side get one frame that keeps out of their neighbours (#2617)",
          "[ui][tutorial]") {
    using Places = std::vector<render::Rect>;
    // As in the window over a beaten colony: each reaches one row into the next one.
    const render::Rect first{370, 280, 110, 26}, second{370, 305, 110, 26}, third{370, 330, 110, 26};
    CHECK(ui::common_frame(Places{first, second}, Places{third}) == render::Rect{366, 276, 118, 55});
    CHECK(ui::common_frame(Places{second, first}, Places{third}) == render::Rect{366, 276, 118, 55});
    CHECK(ui::common_frame(Places{second, third}, Places{first}) == render::Rect{366, 305, 118, 55});
    CHECK(ui::common_frame(Places{first, second}, Places{}) == render::Rect{366, 276, 118, 59});
    // Three of them, whatever order a campaign names them in.
    CHECK(ui::common_frame(Places{first, second, third}, Places{}) == render::Rect{366, 276, 118, 84});
    CHECK(ui::common_frame(Places{first, third, second}, Places{}) == render::Rect{366, 276, 118, 84});
    CHECK(ui::common_frame(Places{third, first, second}, Places{}) == render::Rect{366, 276, 118, 84});
    // Beside each other, with one at the left and one at the right.
    CHECK(ui::common_frame(Places{{100, 50, 40, 20}, {142, 50, 40, 20}}, Places{{58, 50, 40, 20}, {184, 50, 40, 20}}) ==
          render::Rect{97, 46, 88, 28});
    CHECK_FALSE(ui::common_frame(Places{first}, Places{}));
    CHECK_FALSE(ui::common_frame(Places{first, third}, Places{second}));                // another one between them
    CHECK_FALSE(ui::common_frame(Places{first, {370, 400, 110, 26}}, Places{second}));  // apart
}

TEST_CASE("tutorial marks: the frame of light stays in its window, whole also at the edge (#2501)", "[ui][tutorial]") {
    constexpr render::Rect kWindow{98, 60, 200, 66};  // ends two pixels beside the place, at the left and below
    const ui::Surface s =
        drawn({.kind = Kind::planet, .place = kPlace, .light = true, .light_in = kWindow}, 0, nullptr);
    const ui::Surface plain = screen();
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            if (!kWindow.contains({x, y})) {
                REQUIRE(s.pixels().at({x, y}) == plain.pixels().at({x, y}));
            }
        }
    }
    CHECK(s.pixels().at({99, 112}) > 45);  // its left and its lower side have moved inwards
    CHECK(s.pixels().at({130, 124}) > 45);
    // At the corner of the picture, and beyond it.
    CHECK(lit_dots(drawn({.kind = Kind::planet, .place = {600, 460, 40, 20}, .light = true}, 0, nullptr),
                   {630, 440, 10, 40}) > 60);
    CHECK(changed(drawn({.kind = Kind::planet, .place = {700, 500, 35, 35}, .light = true}, 0, nullptr)) == 0);
}

TEST_CASE("tutorial marks: outside the picture nothing is drawn", "[ui][tutorial]") {
    const ui::TutorialMarkArt art = brackets();
    CHECK(changed(drawn({.kind = Kind::star, .place = {700, 500, 35, 35}}, 0, &art)) == 0);
}

TEST_CASE("tutorial marks: the player's data has the brackets (needs MOO2_LBX_DIR)", "[ui][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto art = ui::load_tutorial_mark_art(assets);
    REQUIRE(art);
    REQUIRE((*art)->brackets.size() == 4);
    for (const ui::PixelImage& image : (*art)->brackets) {
        CHECK(image.size == render::Size{35, 35});
        CHECK(image.at(1, 1) >= 0);
        CHECK(image.at(33, 33) >= 0);
        CHECK(image.at(17, 17) == ui::PixelImage::kClear);
        CHECK(image.at(17, 0) == ui::PixelImage::kClear);
    }
}
