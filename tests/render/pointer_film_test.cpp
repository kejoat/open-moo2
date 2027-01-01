// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Pointers that move (#2426, #2440): which picture is shown when, how large, and where it clicks.
#include "openmoo2/render/pointer_film.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

using namespace openmoo2;
using std::chrono::milliseconds;

namespace {

// A square picture, every dot with its own number as red, solid.
render::Rgba32Image numbered(std::int32_t side) {
    render::Rgba32Image out{{side, side}, {}};
    for (std::int32_t i = 0; i < side * side; ++i) {
        out.bytes.insert(out.bytes.end(), {static_cast<std::uint8_t>(i), 0, 0, 255});
    }
    return out;
}

render::PointerFilm film(std::size_t pictures, int ms) {
    render::PointerFilm out;
    out.pictures.assign(pictures, numbered(2));
    out.each = milliseconds{ms};
    return out;
}

std::array<int, 4> dot(const render::Rgba32Image& picture, std::int32_t x, std::int32_t y) {
    const auto at = static_cast<std::size_t>(y * picture.size.w + x) * 4;
    return {picture.bytes[at], picture.bytes[at + 1], picture.bytes[at + 2], picture.bytes[at + 3]};
}

}  // namespace

TEST_CASE("pointer film: a click plays once, then the other one goes round (#2440)", "[render][pointer]") {
    const render::PointerFilm click = film(3, 50);
    const render::PointerFilm idle = film(2, 100);
    const auto at = [&](int ms) { return render::pointer_picture(&click, idle, milliseconds{ms}); };
    CHECK(at(0) == render::PointerPicture{&click, 0});
    CHECK(at(49) == render::PointerPicture{&click, 0});
    CHECK(at(50) == render::PointerPicture{&click, 1});
    CHECK(at(149) == render::PointerPicture{&click, 2});
    CHECK(at(150) == render::PointerPicture{&idle, 0});
    CHECK(at(250) == render::PointerPicture{&idle, 1});
    CHECK(at(350) == render::PointerPicture{&idle, 0});
    CHECK(at(-5) == render::PointerPicture{&click, 0});  // a clock that was set back
    CHECK(render::pointer_picture(nullptr, idle, milliseconds{100}) == render::PointerPicture{&idle, 1});
}

TEST_CASE("pointer film: whole pixels for each dot where that is near enough (#2426)", "[render][pointer]") {
    const auto side = [](std::int32_t rows, std::int32_t shown, int percent, std::int32_t dots = 32) {
        return render::pointer_side(dots, rows, shown, percent);
    };
    CHECK(side(480, 480, 100) == 32);
    CHECK(side(480, 540, 100) == 32);    // 1.125 pixels for a dot: one
    CHECK(side(480, 720, 100) == 48);    // 1.5 is too far from both neighbours
    CHECK(side(480, 1080, 100) == 64);   // 2.25: two
    CHECK(side(480, 2160, 100) == 128);  // 4.5: of 4 and 5 the smaller one
    CHECK(side(540, 2160, 100) == 128);
    CHECK(side(480, 2160, 75) == 96);
    CHECK(side(480, 2160, 125) == 160);  // from the size at 100, not of 5.6 pixels anew
    CHECK(side(480, 2160, 150) == 192);
    CHECK(side(480, 2160, 200) == 256);  // never larger than a system takes
    CHECK(side(480, 4320, 200) == 256);
    CHECK(side(480, 2160, 100, 24) == 96);   // the original's pictures beside them
    CHECK(side(480, 4320, 200, 24) == 240);  // whole dots here, too
    // Our own drawings at 100 percent: 24 dots of the game's picture (#2981), what 16 dots had at 150 before.
    constexpr std::int32_t kOurs = render::kPointerDots;
    CHECK(render::PointerFilm{}.dots == kOurs);
    CHECK(side(480, 2160, 100, kOurs) == 96);
    CHECK(side(480, 1080, 100, kOurs) == 48);
    CHECK(side(480, 480, 100, kOurs) == 24);
    for (std::int32_t shown = 240; shown <= 4320; shown += 60) {
        CAPTURE(shown);
        CHECK(side(480, shown, 100, kOurs) == side(480, shown, 150, 16));
    }
    CHECK(side(480, 480, 50, kOurs) == render::kFewestPointerSide);  // smaller nobody knows what it is
    CHECK(side(480, 100, 50) == render::kFewestPointerSide);
    CHECK(side(480, 3360, 150, 24) == 240);  // 252 before, more than at 200 (#2728)
    // Larger settings never give a smaller pointer, whatever the pictures and the window are.
    for (const std::int32_t dots : {kOurs, 24, 32}) {
        for (std::int32_t shown = 240; shown <= 4320; shown += 60) {
            CAPTURE(dots, shown);
            std::int32_t last = 0;
            for (const int percent : {50, 75, 100, 125, 150, 200}) {
                const std::int32_t now = side(480, shown, percent, dots);
                CHECK(now >= last);
                CHECK(now <= render::kMostPointerSide);
                last = now;
            }
        }
    }
}

// Every size of the list has to be seen (#2615). 300 % was no larger than 200 % at 2160 rows: both ended at 256 pixels.
TEST_CASE("pointer film: every size of the list is another one, in any usual window (#2615)", "[render][pointer]") {
    // On 4320 rows 125 percent and more reach the limit and are equally large (#2981).
    CHECK(render::pointer_side(render::kPointerDots, 480, 4320, 125) == 240);
    CHECK(render::pointer_side(render::kPointerDots, 480, 4320, 200) == 240);
    for (const std::int32_t shown : {480, 720, 800, 900, 1024, 1080, 1200, 1440, 1600, 2160}) {
        for (const std::int32_t rows : {480, 540}) {
            std::int32_t last = 0;
            for (const int percent : {50, 75, 100, 125, 150, 200}) {
                INFO(rows << " rows shown on " << shown << ", " << percent << " percent");
                const std::int32_t now = render::pointer_side(render::kPointerDots, rows, shown, percent);
                CHECK(now > last);
                last = now;
            }
        }
    }
}

// The original's pictures stand in where a set has none. At 100 % they are as before; at 125 and 150 % they were
// equally large at 720, 1080 and 1440 rows.
TEST_CASE("pointer film: the original's pictures differ in every size, too (#2615)", "[render][pointer]") {
    const auto side = [](std::int32_t shown, int percent) { return render::pointer_side(24, 480, shown, percent); };
    CHECK(side(480, 100) == 24);
    CHECK(side(1080, 100) == 48);
    CHECK(side(1440, 100) == 72);
    CHECK(side(2160, 100) == 96);
    for (const std::int32_t shown : {480, 540, 720, 900, 1080, 1200, 1440, 1600, 2160}) {
        std::int32_t last = 0;
        for (const int percent : {50, 75, 100, 125, 150, 200}) {
            INFO(shown << " rows, " << percent << " percent");
            CHECK(side(shown, percent) > last);
            last = side(shown, percent);
        }
    }
}

TEST_CASE("pointer film: larger in blocks, else the mean of what lies under a pixel (#2426)", "[render][pointer]") {
    const render::Rgba32Image small = numbered(2);
    const render::Rgba32Image twice = render::pointer_in_size(small, 4);
    REQUIRE(twice.size == render::Size{4, 4});
    CHECK(dot(twice, 0, 0) == std::array{0, 0, 0, 255});
    CHECK(dot(twice, 1, 1) == std::array{0, 0, 0, 255});
    CHECK(dot(twice, 2, 1) == std::array{1, 0, 0, 255});
    CHECK(dot(twice, 3, 3) == std::array{3, 0, 0, 255});
    // Three pixels for two dots: the one in the middle is half of each.
    render::Rgba32Image pair{{2, 2}, {200, 0, 0, 255, 0, 100, 0, 255, 200, 0, 0, 255, 0, 100, 0, 255}};
    const render::Rgba32Image three = render::pointer_in_size(pair, 3);
    CHECK(dot(three, 0, 0) == std::array{200, 0, 0, 255});
    CHECK(dot(three, 1, 0) == std::array{100, 50, 0, 255});
    CHECK(dot(three, 2, 2) == std::array{0, 100, 0, 255});
    // A clear dot makes its neighbour's edge thinner, not darker.
    pair.bytes = {200, 0, 0, 255, 9, 9, 9, 0, 200, 0, 0, 255, 9, 9, 9, 0};
    CHECK(dot(render::pointer_in_size(pair, 3), 1, 0) == std::array{200, 0, 0, 128});
    CHECK(dot(render::pointer_in_size(pair, 1), 0, 0) == std::array{200, 0, 0, 128});
    CHECK(render::pointer_in_size({}, 4).size == render::Size{});
    CHECK(render::pointer_in_size(small, 0).size == render::Size{});
}

TEST_CASE("pointer film: the dot that clicks stays the same dot (#2426)", "[render][pointer]") {
    for (const std::int32_t side : {32, 48, 64, 96, 128, 256}) {
        const render::Point hot = render::pointer_hot_in_size({3, 16}, 32, side);
        CHECK(hot.x * 32 / side == 3);
        CHECK(hot.y * 32 / side == 16);
        CHECK(render::pointer_hot_in_size({0, 0}, 32, side) == render::Point{0, 0});
    }
    CHECK(render::pointer_hot_in_size({255, 255}, 256, 32) == render::Point{31, 31});
}

TEST_CASE("pointer film: laid over a picture, cut at its edges (#2426)", "[render][pointer]") {
    render::Rgba32Image picture{{3, 2}, std::vector<std::uint8_t>(24, 100)};
    const render::Rgba32Image half{{2, 2}, {200, 200, 200, 255, 200, 0, 0, 0, 0, 0, 0, 128, 200, 200, 200, 255}};
    render::lay_pointer_over(picture, half, {2, 1});
    CHECK(dot(picture, 2, 1) == std::array{200, 200, 200, 100});
    CHECK(dot(picture, 1, 1) == std::array{100, 100, 100, 100});
    render::lay_pointer_over(picture, half, {0, -1});
    CHECK(dot(picture, 0, 0) == std::array{50, 50, 50, 100});
    CHECK(dot(picture, 1, 0) == std::array{200, 200, 200, 100});
    const std::vector<std::uint8_t> before = picture.bytes;
    render::lay_pointer_over(picture, half, {5, 5});
    render::lay_pointer_over(picture, half, {-9, 0});
    CHECK(picture.bytes == before);
}
