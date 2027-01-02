// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Another word on a button (#1053), on made-up pictures, and the quiet line beside one.
#include "openmoo2/ui/button_words.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <memory>
#include <string_view>
#include <utility>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/quiet_line.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_lists.hpp"

using namespace openmoo2;

namespace {

// A button of colour 3 with a word of colour 9 in the columns 2 to 4 of the rows 2 and 3.
std::shared_ptr<const render::Sprite> button() {
    render::Sprite s;
    s.size = {12, 6};
    s.coding = render::Sprite::Coding::raw;
    s.bytes.assign(72, 3);
    for (const std::size_t at : {26U, 27U, 28U, 38U}) {
        s.bytes[at] = 9;
    }
    return std::make_shared<const render::Sprite>(std::move(s));
}

std::uint8_t pixel(const render::Sprite& s, std::int32_t x, std::int32_t y) {
    render::Framebuffer8 fb({12, 6}, 0);
    render::draw_sprite(fb, s, {0, 0}, nullptr);
    return fb.at({x, y});
}

// Letters of 2, 3, 4 ... pixels in the fonts 0, 1, 2 ...; the fonts are 5, 7, 9 and 11 rows high.
render::FontSet fonts() {
    render::FontSet out;
    for (std::size_t f = 0; f < out.faces.size(); ++f) {
        out.faces[f].height = 5 + 2 * static_cast<std::int32_t>(f);
        out.faces[f].advance.fill(static_cast<std::uint8_t>(2 + f));
    }
    return out;
}

}  // namespace

TEST_CASE("button words: the old word goes, its letters stand at their new places", "[ui][button_words]") {
    constexpr std::array<ui::LetterPiece, 1> kPieces{{{{2, 2, 3, 2}, {7, 2}}}};
    const ui::ButtonWord word{{2, 2, 8, 2}, kPieces, {}};
    const auto made = ui::respelled(button(), nullptr, word);
    REQUIRE(made);
    CHECK(pixel(*made, 2, 2) == 3);
    CHECK(pixel(*made, 7, 2) == 9);
    CHECK(pixel(*made, 9, 2) == 9);
    CHECK(pixel(*made, 7, 3) == 9);
    CHECK(pixel(*made, 8, 3) == 3);  // only ink moves
    CHECK(pixel(*made, 0, 0) == 3);
    CHECK_FALSE(ui::respelled(nullptr, nullptr, word));
    CHECK_FALSE(ui::respelled(button(), nullptr, ui::button_word(ui::ButtonWordKind::map_run)));  // too small for it
}

// The button of the ship design screen with a word of our own lettering (#3049), on a made-up plate: nothing of the old
// word is left, the new one stands in the middle of the metal and nowhere else, at rest and held down.
TEST_CASE("button words: DEFAULT and Standard stand in the middle of their plate", "[ui][button_words]") {
    constexpr std::uint8_t kMetal = 1, kRim = 2, kOld = 3, kInk = 4, kLit = 5;
    constexpr render::Rect kPlate{10, 20, 68, 23};
    formats::Vga6Palette palette{};
    palette[kMetal] = {30, 30, 30};
    palette[kRim] = {8, 8, 10};
    palette[kOld] = {40, 0, 0};
    palette[kInk] = {0, 3, 0};
    palette[kLit] = {63, 34, 0};
    for (const bool held : {false, true}) {
        render::Sprite s;
        s.size = {100, 50};
        s.coding = render::Sprite::Coding::raw;
        for (std::int32_t y = 0; y < s.size.h; ++y) {
            for (std::int32_t x = 0; x < s.size.w; ++x) {
                const render::Point p{x - kPlate.x, y - kPlate.y};
                const std::int32_t top = held ? 10 : 7;
                const bool word = p.x >= 13 && p.x < 57 && p.y >= top && p.y < top + 8;
                const bool metal = p.x >= 4 && p.x < 65 && p.y >= 3 && p.y < 20;
                // The colours of the letters stand on the rim once, as they do in the painted word.
                s.bytes.push_back(word ? kOld : metal ? kMetal : p.x == 0 ? kInk : p.x == 1 ? kLit : kRim);
            }
        }
        for (const std::string_view text : {"DEFAULT", "Standard"}) {
            CAPTURE(held, text);
            const auto made = ui::design_button({&s, kPlate}, held, text, palette);
            REQUIRE(made);
            CHECK(made->size == render::Size{kPlate.w, kPlate.h});
            const ui::PixelImage face = ui::to_pixels(*made);
            const std::uint8_t ink = held ? kLit : kInk;
            std::int32_t first = 100, last = -1, top = 100, low = -1, old = 0;
            for (std::int32_t y = 3; y < 20; ++y) {
                for (std::int32_t x = 4; x < 65; ++x) {
                    old += face.at(x, y) == kOld && !held ? 1 : 0;
                    if (face.at(x, y) == ink) {
                        first = std::min(first, x);
                        last = std::max(last, x);
                        top = std::min(top, y);
                        low = std::max(low, y);
                    }
                }
            }
            CHECK(old == 0);
            CHECK(std::abs((first - 4) - (64 - last)) <= 1);
            CHECK(first >= 6);
            CHECK(last <= 62);
            CHECK(top == (held ? 10 : 7));  // the rows of the painted letters
            CHECK(low == (held ? 17 : 14));
        }
        CHECK_FALSE(ui::design_button({&s, {40, 20, 68, 23}}, held, "DEFAULT", palette));  // not all there
        CHECK_FALSE(ui::design_button({nullptr, kPlate}, held, "DEFAULT", palette));
        CHECK_FALSE(ui::design_button({&s, kPlate}, held, "", palette));
    }
}

// Metal that gets lighter from row to row: the wiped place has no edge in its middle (#2431).
TEST_CASE("button words: with its colours the metal goes evenly under the old word", "[ui][button_words]") {
    constexpr std::int32_t kWide = 12, kHigh = 12;
    formats::Vga6Palette palette{};
    render::Sprite s;
    s.size = {kWide, kHigh};
    s.coding = render::Sprite::Coding::raw;
    for (std::int32_t y = 0; y < kHigh; ++y) {
        const auto v = static_cast<std::uint8_t>(10 + 4 * y);
        palette[static_cast<std::size_t>(y) + 1] = {v, v, v};
        for (std::int32_t x = 0; x < kWide; ++x) {
            const bool word = x >= 2 && x < 6 && y >= 2 && y < 10;
            s.bytes.push_back(word ? std::uint8_t{40} : static_cast<std::uint8_t>(y + 1));
        }
    }
    palette[40] = {63, 30, 0};
    const auto painted = std::make_shared<const render::Sprite>(std::move(s));
    const ui::ButtonWord word{{2, 2, 8, 8}, {}, {}};
    const auto at = [](const render::Sprite& made, std::int32_t y) {
        render::Framebuffer8 fb({kWide, kHigh}, 0);
        render::draw_sprite(fb, made, {0, 0}, nullptr);
        return std::int32_t{fb.at({3, y})};
    };
    const auto even = ui::respelled(painted, nullptr, word, &palette);
    const auto plain = ui::respelled(painted, nullptr, word);
    REQUIRE(even);
    REQUIRE(plain);
    // Without the colours the rows above and below are repeated.
    for (std::int32_t y = 2; y < 10; ++y) {
        CAPTURE(y);
        CHECK(at(*plain, y) == (y < 6 ? 2 : 11));
        CHECK(at(*even, y) == y + 1);
    }
}

// A changed picture with holes above or below its word: nothing of the old word stays (#2431).
TEST_CASE("button words: a hole beside the old word does not keep it", "[ui][button_words]") {
    constexpr std::uint8_t kMetal = 3, kInk = 9;
    formats::Vga6Palette palette{};
    palette[kMetal] = {30, 30, 30};
    palette[kInk] = {63, 30, 0};
    // Column 2: open above the word, column 3: below it, column 4: both.
    const auto on = [&](std::uint8_t ground) {
        render::Framebuffer8 fb({12, 6}, kMetal);
        for (std::int32_t y = 2; y < 4; ++y) {
            for (std::int32_t x = 2; x < 6; ++x) {
                fb.put({x, y}, kInk);
            }
        }
        for (const render::Point hole : {render::Point{2, 1}, {3, 4}, {4, 1}, {4, 4}}) {
            fb.put(hole, ground);
        }
        return fb;
    };
    const auto painted = std::make_shared<const render::Sprite>(ui::make_holed_sprite(on(0), on(1)));
    const auto made = ui::respelled(painted, nullptr, {{2, 2, 8, 2}, {}, {}}, &palette);
    REQUIRE(made);
    for (std::int32_t y = 2; y < 4; ++y) {
        CHECK(pixel(*made, 2, y) == kMetal);
        CHECK(pixel(*made, 3, y) == kMetal);
        CHECK(pixel(*made, 4, y) == 0);  // open
        CHECK(pixel(*made, 5, y) == kMetal);
    }
}

TEST_CASE("button words: every word stays on its button", "[ui][button_words]") {
    using Kind = ui::ButtonWordKind;
    const std::array<std::pair<Kind, render::Size>, 4> all{{{Kind::map_run, {65, 26}},
                                                            {Kind::map_run_held, {65, 26}},
                                                            {Kind::build_fill, {61, 19}},
                                                            {Kind::build_fill_held, {61, 19}}}};
    for (const auto& [kind, size] : all) {
        const ui::ButtonWord word = ui::button_word(kind);
        INFO(static_cast<int>(kind));
        CHECK_FALSE(word.pieces.empty());
        for (const ui::LetterPiece& p : word.pieces) {
            const auto inside = [&](const render::Point& at, const render::Rect& room) {
                CHECK(at.x >= room.x);
                CHECK(at.y >= room.y);
                CHECK(at.x + p.from.w <= room.x + room.w);
                CHECK(at.y + p.from.h <= room.y + room.h);
            };
            inside({p.from.x, p.from.y}, word.letters);
            inside(p.to, word.letters);
        }
        CHECK(word.letters.x + word.letters.w <= size.w);
        CHECK(word.letters.y + word.letters.h < size.h);
    }
}

TEST_CASE("quiet line: small letters, larger ones with larger boxes where they fit, else none", "[ui][quiet_line]") {
    const render::FontSet f = fonts();
    const auto small = ui::quiet_text(f, "Shift + W: wait", {100, 20}, false);
    CHECK(small.font == 1);
    CHECK(small.lines.size() == 1);
    CHECK(ui::quiet_text(f, "Shift + W: wait", {100, 20}, true).font == 3);
    CHECK(ui::quiet_text(f, "Shift + W: wait", {100, 8}, true).font == 1);  // no rows for the larger ones
    // Too narrow for one line: two, as long as there are rows for them.
    CHECK(ui::quiet_text(f, "Shift + W: wait", {30, 20}, false).lines.size() == 2);
    CHECK(ui::quiet_text(f, "Shift + W: wait", {30, 10}, false).lines.empty());
    CHECK(ui::quiet_text(f, "Shift", {8, 100}, false).lines.empty());
    // At every width with room for the longest word there is a line: one pixel too few only takes a word down.
    for (std::int32_t width = 15; width < 60; ++width) {
        INFO(width);
        CHECK_FALSE(ui::quiet_text(f, "Shift + W: wait", {width, 100}, false).lines.empty());
    }
    CHECK(ui::quiet_text(f, "", {100, 20}, false).lines.empty());
}

TEST_CASE("quiet line: in the middle of its place and a little above the lower edge", "[ui][quiet_line]") {
    render::FontSet f = fonts();  // the small letters: blocks of 3 x 7 pixels
    for (std::int16_t y = 0; y < 7; ++y) {
        for (std::int16_t x = 0; x < 3; ++x) {
            f.faces[1].glyphs['a'].push_back({x, y, 1});
        }
    }
    // The rows and columns the letters take in `room`, without the dark line around them.
    const auto drawn = [&](const char* text, render::Rect room, std::int32_t lift) {
        ui::Surface surface;
        formats::Vga6Palette palette{};
        palette[7] = {30, 34, 41};
        surface.set_palette(palette);
        ui::draw_quiet_line(surface, f, text, room, lift);
        render::Rect out{640, 480, 0, 0};  // w and h: the last column and row
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                if (surface.pixels().at({x, y}) == 7) {
                    out = {std::min(out.x, x), std::min(out.y, y), std::max(out.w, x), std::max(out.h, y)};
                }
            }
        }
        return out;
    };
    const render::Rect one = drawn("aaaa", {100, 100, 60, 40}, 5);
    CHECK(one.x - 100 == 159 - one.w);
    CHECK(one.h == 139 - 5);
    // A full list leaves fewer rows: the line comes down as far as it must and never leaves its place.
    const render::Rect tight = drawn("aaaa", {100, 130, 60, 9}, 5);
    CHECK(tight.y == 130);
    CHECK(tight.h == 136);
    CHECK(drawn("aaaa", {100, 134, 60, 6}, 5).w == 0);  // no room: no line
    // Two lines are about equally long.
    const auto two = ui::quiet_text(f, "aaaa aaaa aaaa aa", {48, 40}, false);
    REQUIRE(two.lines.size() == 2);
    CHECK(two.lines[0] == "aaaa aaaa");
    CHECK(two.lines[1] == "aaaa aa");
}
