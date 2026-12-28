// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Effects from their place in the picture (#1979), on made-up samples: left, right and distance.
#include "openmoo2/audio/placed_sound.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <vector>

using namespace openmoo2;
using audio::EffectPlace;

TEST_CASE("placed sound: a spot of the picture in percent from its middle, and how far beyond its edge", "[audio]") {
    CHECK(audio::place_in_picture(320, 175, 640, 350) == EffectPlace{.across = 0, .away = 0});
    CHECK(audio::place_in_picture(0, 175, 640, 350) == EffectPlace{.across = -100, .away = 0});
    CHECK(audio::place_in_picture(640, 0, 640, 350) == EffectPlace{.across = 100, .away = 0});
    CHECK(audio::place_in_picture(960, 175, 640, 350) == EffectPlace{.across = 200, .away = 100});
    CHECK(audio::place_in_picture(320, 700, 640, 350) == EffectPlace{.across = 0, .away = 200});
    CHECK(audio::place_in_picture(640, 175, 1280, 350) == EffectPlace{});  // a wider window shows more
    CHECK(audio::place_in_picture(5, 5, 0, 0).away >= 0);
}

TEST_CASE("placed sound: the sides are mild, equal in power, and quieter only with the distance", "[audio]") {
    const audio::SideGains middle = audio::gains_at({});
    CHECK(middle.left == 1.0F);
    CHECK(middle.right == 1.0F);
    float before = 1.0F;
    for (int across = 1; across <= 100; ++across) {
        const audio::SideGains right = audio::gains_at({.across = across});
        const audio::SideGains left = audio::gains_at({.across = -across});
        CHECK(std::abs(right.left * right.left + right.right * right.right - 2.0F) < 0.001F);
        CHECK(std::abs(right.left - left.right) < 0.0001F);
        CHECK(right.left < before);
        CHECK(before - right.left < 0.02F);  // no jump
        before = right.left;
    }
    CHECK(before > 0.4F);  // at the edge the other ear still hears it well
    CHECK(audio::gains_at({.across = 300}).left == audio::gains_at({.across = 100}).left);
    const auto power = [](const audio::SideGains& g) {
        return std::sqrt((g.left * g.left + g.right * g.right) / 2.0F);
    };
    CHECK(power(audio::gains_at({.across = 100, .away = 50})) < 0.75F);
    CHECK(power(audio::gains_at({.across = 200, .away = 100})) < 0.6F);
    CHECK(power(audio::gains_at({.across = 9000, .away = 8900})) > 0.34F);
}

TEST_CASE("placed sound: every sample goes to both sides, and a stereo sound becomes one point", "[audio]") {
    const std::vector<std::uint8_t> mono{128, 255, 0, 192};
    const std::vector<float> placed = audio::placed_sound(mono, {22050, 1}, {.left = 0.5F, .right = 1.0F});
    CHECK(placed == std::vector<float>{0.0F, 0.0F, 127.0F / 256.0F, 127.0F / 128.0F, -0.5F, -1.0F, 0.25F, 0.5F});
    const std::vector<std::uint8_t> stereo{192, 64, 192, 192, 7};  // the last byte is no whole sample
    CHECK(audio::placed_sound(stereo, {22050, 2}, {}) == std::vector<float>{0.0F, 0.0F, 0.5F, 0.5F});
    const std::vector<float> clean{0.25F, -0.5F};
    const auto* const bytes = reinterpret_cast<const std::uint8_t*>(clean.data());  // NOLINT(*-reinterpret-cast)
    CHECK(audio::placed_sound({bytes, sizeof(float) * 2}, {48000, 1, audio::SampleKind::f32}, {}) ==
          std::vector<float>{0.25F, 0.25F, -0.5F, -0.5F});
}
