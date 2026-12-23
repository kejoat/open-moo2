// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A film as large as the window allows (#520): its place in windows of every shape, and the smooth enlargement.
#include "openmoo2/render/film.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <cstdlib>

using namespace openmoo2;

namespace {

// A picture of one colour.
render::Rgba32Image flat(render::Size size, std::uint8_t level) {
    render::Rgba32Image p{.size = size, .bytes = {}};
    p.bytes.assign(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h) * 4, level);
    return p;
}

int value_at(const render::Rgba32Image& p, int x, int y) {
    return p.bytes[(static_cast<std::size_t>(y) * p.pitch()) + (static_cast<std::size_t>(x) * 4)];
}

}  // namespace

TEST_CASE("film: the largest place with its own proportions in every window", "[render][film]") {
    using render::Rect;
    CHECK(render::film_place({480, 160}, {1920, 1080}) == Rect{0, 220, 1920, 640});
    CHECK(render::film_place({480, 160}, {3440, 1440}) == Rect{0, 146, 3440, 1147});
    CHECK(render::film_place({480, 160}, {5120, 2160}) == Rect{0, 226, 5120, 1707});
    CHECK(render::film_place({640, 480}, {5120, 2160}) == Rect{1120, 0, 2880, 2160});
    CHECK(render::film_place({288, 208}, {1920, 1080}) == Rect{212, 0, 1495, 1080});
    CHECK(render::film_place({480, 160}, {0, 1080}).empty());
    CHECK(render::film_place({0, 160}, {1920, 1080}).empty());

    // 4:3, 16:9, 16:10, 21:9, 32:9, tall, tiny: whole inside, touches two opposite edges, in the middle, not stretched.
    for (const render::Size window : {render::Size{640, 480},
                                      {1024, 768},
                                      {1920, 1080},
                                      {1920, 1200},
                                      {2560, 1440},
                                      {3440, 1440},
                                      {5120, 1440},
                                      {5120, 2160},
                                      {3840, 2160},
                                      {1080, 1920},
                                      {1366, 768},
                                      {301, 977},
                                      {100, 40}}) {
        for (const render::Size film : {render::Size{640, 480}, {480, 160}, {288, 208}}) {
            CAPTURE(window.w, window.h, film.w, film.h);
            const Rect r = render::film_place(film, window);
            CHECK(render::intersect(r, {0, 0, window.w, window.h}) == r);
            CHECK((r.w == window.w || r.h == window.h));
            CHECK(std::abs(window.w - r.w - (2 * r.x)) <= 1);
            CHECK(std::abs(window.h - r.h - (2 * r.y)) <= 1);
            // Less than one pixel beside the exact proportions.
            const std::int64_t skew = (std::int64_t{r.w} * film.h) - (std::int64_t{r.h} * film.w);
            CHECK(std::abs(skew) < std::max(film.w, film.h));
        }
    }
}

TEST_CASE("film: enlarged by the next whole number, at most four times", "[render][film]") {
    CHECK(render::film_factor({480, 160}, {0, 0, 5120, 1707}) == 4);
    CHECK(render::film_factor({480, 160}, {0, 0, 1366, 455}) == 3);
    CHECK(render::film_factor({640, 480}, {0, 0, 640, 480}) == 1);
    CHECK(render::film_factor({640, 480}, {0, 0, 320, 240}) == 1);
    CHECK(render::film_factor({640, 480}, {0, 0, 1440, 1080}) == 3);
}

TEST_CASE("film: smooth enlargement follows the curve of Mitchell and Netravali", "[render][film]") {
    const auto curve = [](double x) {
        x = std::abs(x);
        return x < 1   ? ((7 * x * x * x) - (12 * x * x) + (16.0 / 3)) / 6
               : x < 2 ? ((-7.0 / 3 * x * x * x) + (12 * x * x) - (20 * x) + (32.0 / 3)) / 6
                       : 0.0;
    };
    // Noise in all four channels, with widths that fill whole steps of eight values and ones that do not.
    std::uint32_t seed = 520;
    for (const render::Size size : {render::Size{16, 9}, {13, 7}, {1, 1}, {3, 2}}) {
        render::Rgba32Image src = flat(size, 0);
        for (std::uint8_t& v : src.bytes) {
            seed = (seed * 1664525U) + 1013904223U;
            v = static_cast<std::uint8_t>(seed >> 24U);
        }
        for (const std::int32_t factor : {2, 3, 4}) {
            CAPTURE(size.w, size.h, factor);
            render::Rgba32Image out;
            render::enlarge_smooth(src, factor, out);
            double worst = 0;
            for (int y = 0; y < out.size.h; ++y) {
                for (int x = 0; x < out.size.w; ++x) {
                    const double sx = ((x + 0.5) / factor) - 0.5;
                    const double sy = ((y + 0.5) / factor) - 0.5;
                    for (int c = 0; c < 4; ++c) {
                        double sum = 0;
                        for (int j = static_cast<int>(std::floor(sy)) - 1; j <= std::floor(sy) + 2; ++j) {
                            for (int i = static_cast<int>(std::floor(sx)) - 1; i <= std::floor(sx) + 2; ++i) {
                                const int from = (std::clamp(j, 0, size.h - 1) * size.w) + std::clamp(i, 0, size.w - 1);
                                sum +=
                                    curve(sx - i) * curve(sy - j) * src.bytes[static_cast<std::size_t>((from * 4) + c)];
                            }
                        }
                        const int got = out.bytes[static_cast<std::size_t>((((y * out.size.w) + x) * 4) + c)];
                        worst = std::max(worst, std::abs(std::clamp(sum, 0.0, 255.0) - got));
                    }
                }
            }
            CHECK(worst < 1.0);
        }
    }
}

TEST_CASE("film: smooth enlargement keeps colours, edges and symmetry", "[render][film]") {
    render::Rgba32Image out;
    for (const std::int32_t factor : {1, 2, 3, 4}) {
        CAPTURE(factor);
        for (const int level : {0, 1, 128, 255}) {
            render::enlarge_smooth(flat({7, 5}, static_cast<std::uint8_t>(level)), factor, out);
            CHECK(out.size == render::Size{7 * factor, 5 * factor});
            CHECK(std::ranges::all_of(out.bytes, [level](std::uint8_t v) { return v == level; }));
        }
    }
    // Black and white halves: even steps from one to the other, the same from both sides, plain colour further away.
    render::Rgba32Image halves = flat({12, 3}, 0);
    for (std::size_t i = 0; i < halves.bytes.size(); ++i) {
        halves.bytes[i] = i % halves.pitch() >= 6 * 4 ? 255 : 0;
    }
    render::enlarge_smooth(halves, 4, out);
    for (int x = 16; x < 31; ++x) {
        CAPTURE(x);
        CHECK(value_at(out, x + 1, 5) >= value_at(out, x, 5) - 10);
        CHECK(std::abs(value_at(out, x, 5) + value_at(out, 47 - x, 5) - 255) <= 1);
    }
    CHECK(value_at(out, 23, 5) > 90);
    CHECK(value_at(out, 24, 5) < 165);
    CHECK(value_at(out, 0, 0) == 0);
    CHECK(value_at(out, 47, 11) == 255);
    // Limits: other factors and empty pictures.
    render::enlarge_smooth(halves, 9, out);
    CHECK(out.size == render::Size{48, 12});
    render::enlarge_smooth(halves, 0, out);
    CHECK(out.bytes == halves.bytes);
    render::enlarge_smooth({}, 4, out);
    CHECK(out.bytes.empty());
}
