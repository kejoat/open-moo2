// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Only what has changed goes to the graphics card (#2408), and all of it does.
#include "openmoo2/platform/changed_parts.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <random>

using namespace openmoo2;

namespace {

render::Rgba32Image picture_of(render::Size size, std::uint8_t shade) {
    render::Rgba32Image out{.size = size, .bytes = {}};
    out.bytes.assign(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h) * 4, shade);
    return out;
}

// A texture that gets parts of a picture; returns the number of bytes.
std::size_t send(platform::PartsToSend& parts, const render::Rgba32Image& from, render::Rgba32Image& texture,
                 std::size_t most) {
    std::size_t sent = 0;
    while (const auto part = parts.next(most)) {
        REQUIRE(part->x >= 0);
        REQUIRE(part->y >= 0);
        REQUIRE(part->x + part->w <= from.size.w);
        REQUIRE(part->y + part->h <= from.size.h);
        const std::size_t bytes = static_cast<std::size_t>(part->w) * 4;
        CHECK((bytes * static_cast<std::size_t>(part->h) <= most || part->h <= platform::kBandRows));
        for (std::int32_t y = part->y; y < part->y + part->h; ++y) {
            const std::size_t at =
                (static_cast<std::size_t>(y) * from.pitch()) + (static_cast<std::size_t>(part->x) * 4);
            std::copy_n(from.bytes.begin() + static_cast<std::ptrdiff_t>(at), bytes,
                        texture.bytes.begin() + static_cast<std::ptrdiff_t>(at));
        }
        sent += bytes * static_cast<std::size_t>(part->h);
    }
    CHECK(parts.done());
    return sent;
}

}  // namespace

TEST_CASE("two textures by turns get every change, and little more", "[platform][parts]") {
    std::mt19937 random(2408);
    const auto below = [&](int most) { return static_cast<std::int32_t>(random() % static_cast<unsigned>(most)); };
    for (const render::Size size :
         {render::Size{1000, 700}, render::Size{64, 64}, render::Size{333, 65}, render::Size{7, 1}}) {
        CAPTURE(size.w, size.h);
        render::Rgba32Image picture = picture_of(size, 9);
        render::Rgba32Image kept;
        render::Rgba32Image textures[2] = {picture_of(size, 0), picture_of(size, 0)};
        platform::PartsToSend parts[2];
        parts[0].all(size);
        parts[1].all(size);
        for (std::size_t n = 0; n < 60; ++n) {
            const render::Rect box{below(size.w), below(size.h), 1 + below(size.w), 1 + below(size.h)};
            for (std::int32_t y = box.y; n % 4 != 3 && y < std::min(box.y + (box.h / 4) + 1, size.h); ++y) {
                for (std::int32_t x = box.x; x < std::min(box.x + (box.w / 4) + 1, size.w); ++x) {
                    picture.bytes[(static_cast<std::size_t>(y) * picture.pitch()) + (static_cast<std::size_t>(x) * 4)] =
                        static_cast<std::uint8_t>(random());
                }
            }
            const platform::Bands changed = platform::take_changes(picture, kept);
            CHECK(kept.bytes == picture.bytes);
            parts[0].add(changed);
            parts[1].add(changed);
            send(parts[n % 2], kept, textures[n % 2], 100'000);
            REQUIRE(textures[n % 2].bytes == picture.bytes);
        }
    }
}

TEST_CASE("a small change is a small part, no change is none", "[platform][parts]") {
    const render::Size size{5120, 2160};
    render::Rgba32Image picture = picture_of(size, 50);
    render::Rgba32Image kept = picture;
    platform::PartsToSend parts;
    parts.all(size);
    render::Rgba32Image texture = picture_of(size, 0);
    CHECK(send(parts, kept, texture, std::size_t{8} << 20) == picture.bytes.size());
    parts.add(platform::take_changes(picture, kept));
    CHECK(parts.done());
    for (std::int32_t y = 1000; y < 1300; ++y) {
        picture.bytes[(static_cast<std::size_t>(y) * picture.pitch()) + 8000] = 1;
        picture.bytes[(static_cast<std::size_t>(y) * picture.pitch()) + 9000] = 1;
    }
    parts.add(platform::take_changes(picture, kept));
    CHECK(send(parts, kept, texture, std::size_t{8} << 20) < 700'000);  // of 44 million
    CHECK(texture.bytes == picture.bytes);
    // Another size: everything.
    const render::Rgba32Image other = picture_of({10, 10}, 3);
    CHECK(platform::take_changes(other, kept) == platform::whole_bands({10, 10}));
    CHECK(kept.size == other.size);
}
