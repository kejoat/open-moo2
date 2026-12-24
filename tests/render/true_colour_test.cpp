// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Drawing in true colours (#904): scaling keeps colours and places, layers and fades.
#include "openmoo2/render/true_colour.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <vector>

using namespace openmoo2;

namespace {

// Red grows to the right, green downwards.
std::vector<std::uint8_t> slope(render::Size size) {
    std::vector<std::uint8_t> out;
    for (std::int32_t y = 0; y < size.h; ++y) {
        for (std::int32_t x = 0; x < size.w; ++x) {
            out.push_back(static_cast<std::uint8_t>(255 * x / (size.w - 1)));
            out.push_back(static_cast<std::uint8_t>(255 * y / (size.h - 1)));
            out.push_back(77);
        }
    }
    return out;
}

}  // namespace

TEST_CASE("true colours: a picture keeps its colours and places at every size", "[render][own]") {
    const render::Size from{200, 100};
    const std::vector<std::uint8_t> bytes = slope(from);
    for (const render::Size to : {render::Size{100, 50}, render::Size{130, 65}, render::Size{200, 100},
                                  render::Size{500, 250}, render::Size{37, 18}}) {
        INFO(to.w << "x" << to.h);
        render::Rgba32Image out;
        render::resample({bytes, from, 3}, {0, 0, static_cast<double>(from.w) / to.w}, to, out);
        REQUIRE(out.size == to);
        REQUIRE(out.bytes.size() == static_cast<std::size_t>(to.w) * static_cast<std::size_t>(to.h) * 4);
        int worst = 0;
        for (std::int32_t y = to.h / 10; y < to.h * 9 / 10; ++y) {
            for (std::int32_t x = to.w / 10; x < to.w * 9 / 10; ++x) {
                const std::uint8_t* p =
                    &out.bytes[(static_cast<std::size_t>(y) * out.pitch()) + (static_cast<std::size_t>(x) * 4)];
                const double u = (((x + 0.5) * from.w / to.w) - 0.5) / (from.w - 1);
                worst = std::max(worst, std::abs(p[0] - static_cast<int>(255 * u)));
                worst = std::max(worst, std::abs(p[2] - 77));
                worst = std::max(worst, 255 - p[3]);
            }
        }
        CHECK(worst <= 3);
    }
}

TEST_CASE("true colours: broken input gives an empty picture, never a read outside", "[render][own]") {
    render::Rgba32Image out;
    const std::vector<std::uint8_t> few(10, 9);
    render::resample({few, {100, 100}, 3}, {}, {8, 8}, out);
    CHECK(std::ranges::all_of(out.bytes, [](std::uint8_t b) { return b == 0; }));
    render::resample({few, {1, 3}, 3}, {0, 0, 0}, {8, 8}, out);
    CHECK(std::ranges::all_of(out.bytes, [](std::uint8_t b) { return b == 0; }));
    render::resample({few, {1, 3}, 3}, {}, {-1, 8}, out);
    CHECK(out.bytes.empty());
    // Far beside the picture its edge goes on.
    render::resample({few, {1, 3}, 3}, {-500, 700, 1}, {2, 2}, out);
    CHECK(out.bytes == std::vector<std::uint8_t>{9, 9, 9, 255, 9, 9, 9, 255, 9, 9, 9, 255, 9, 9, 9, 255});
}

TEST_CASE("true colours: a layer lies over a picture and is cut at its edges", "[render][own]") {
    render::Rgba32Image under{{2, 2}, std::vector<std::uint8_t>(16, 200)};
    render::Rgba32Image layer{{2, 2}, {50, 0, 0, 255, 50, 0, 0, 128, 0, 0, 0, 0, 1, 1, 1, 255}};
    render::lay_over(under, layer, {0, 0});
    CHECK(under.bytes[0] == 50);  // covers
    CHECK(under.bytes[1] == 0);
    CHECK(under.bytes[4] == 50 + (200 * 127 + 127) / 255);  // half
    CHECK(under.bytes[8] == 200);                           // clear
    CHECK(under.bytes[12] == 1);
    const render::Rgba32Image before = under;
    render::lay_over(under, layer, {2, 0});
    render::lay_over(under, layer, {-2, -5});
    CHECK(under.bytes == before.bytes);
    render::lay_over(under, layer, {1, 1});
    CHECK(under.bytes[12] == 50);
    render::dim(under, 10);
    CHECK(under.bytes[12] == 50);
    render::dim(under, 5);
    CHECK(under.bytes[12] == 25);
    render::dim(under, 0);
    CHECK(under.bytes[0] == 0);
}
