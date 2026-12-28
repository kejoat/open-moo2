// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Many sounds at once are not cut off, and a sound that is not too loud passes as it is (#1876). Made-up waves only.
#include "openmoo2/audio/limiter.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>
#include <vector>

using namespace openmoo2;

namespace {

constexpr std::uint32_t kRate = 48000;
constexpr std::size_t kSecond = kRate;

// `voices` waves of nearly the same pitch, each at `level`, both channels alike.
std::vector<float> waves(int voices, float level, std::size_t frames) {
    std::vector<float> out(frames * 2);
    for (std::size_t i = 0; i < frames; ++i) {
        float sum = 0.0F;
        for (int v = 0; v < voices; ++v) {
            const double pitch = 220.0 + 3.0 * v;
            sum += level * static_cast<float>(
                               std::sin(2.0 * std::numbers::pi * pitch * static_cast<double>(i) / double{kRate}));
        }
        out[2 * i] = out[2 * i + 1] = sum;
    }
    return out;
}

// In pieces, as the sound card asks for them.
std::vector<float> limited(std::vector<float> mix, std::size_t piece = 480 * 2) {
    audio::Limiter limiter;
    for (std::size_t at = 0; at < mix.size(); at += piece) {
        limiter.process(std::span{mix}.subspan(at, std::min(piece, mix.size() - at)), 2, kRate);
    }
    return mix;
}

float loudest(std::span<const float> s) {
    float peak = 0.0F;
    for (const float v : s) {
        peak = std::max(peak, std::abs(v));
    }
    return peak;
}

}  // namespace

TEST_CASE("limiter: what is not too loud passes bit for bit, five milliseconds later", "[audio][limiter]") {
    const std::vector<float> one = waves(1, 1.0F, kSecond);
    const std::vector<float> out = limited(one);
    constexpr std::size_t kLater = (kRate / 200 - 1) * 2;
    CHECK(std::ranges::all_of(out.begin(), out.begin() + kLater, [](float v) { return v == 0.0F; }));
    CHECK(std::equal(out.begin() + kLater, out.end(), one.begin()));
}

TEST_CASE("limiter: 32 loud sounds at once stay whole", "[audio][limiter]") {
    const std::vector<float> mix = waves(32, 1.0F, kSecond);
    REQUIRE(loudest(mix) > 25.0F);
    const std::vector<float> out = limited(mix);
    CHECK(loudest(out) <= 1.0F);
    CHECK(loudest(std::span{out}.first(kSecond / 5)) > 0.8F);  // and loud
    // Cutting off would make flat tops: neighbours that both stand at full scale.
    std::size_t flat = 0;
    for (std::size_t i = 2; i < out.size(); i += 2) {
        flat += std::abs(out[i]) >= 0.99999F && std::abs(out[i - 2]) >= 0.99999F ? std::size_t{1} : std::size_t{0};
    }
    CHECK(flat < 40);
    // The size of the pieces does not matter.
    CHECK(limited(mix, 2 * 37) == out);
    CHECK(limited(mix, mix.size()) == out);
}

TEST_CASE("limiter: the way down is a slope, and the quiet sound after a blast comes back without waves",
          "[audio][limiter]") {
    // A quiet wave, a blast in its middle, the quiet wave alone again.
    std::vector<float> mix = waves(1, 0.1F, 3 * kSecond);
    const std::vector<float> quiet = mix;
    for (std::size_t i = kSecond; i < kSecond + kSecond / 10; ++i) {
        const float blast = (i / 60) % 2 == 0 ? 3.0F : -3.0F;
        mix[2 * i] += blast;
        mix[2 * i + 1] += blast;
    }
    const std::vector<float> out = limited(mix);
    CHECK(loudest(out) <= 1.0F);
    constexpr std::size_t kLater = kRate / 200 - 1;
    // How loud the quiet wave is against what went in, by its loudest sample in 10 ms.
    const auto gain = [&](std::size_t frame) {
        return loudest(std::span{out}.subspan(2 * (frame + kLater), 960)) /
               loudest(std::span{quiet}.subspan(2 * frame, 960));
    };
    CHECK(gain(kSecond / 2) == 1.0F);
    float before = 0.0F;
    for (std::size_t f = kSecond + kSecond / 10 + 480; f + 960 + kLater < 3 * kSecond; f += 480) {  // only upwards
        const float now = gain(f);
        CHECK(now >= before - 0.002F);
        before = now;
    }
    CHECK(gain(kSecond + kSecond / 10 + kSecond / 2) > 0.98F);
    CHECK(gain(3 * kSecond - 2000) == 1.0F);
    // No step in what the wave gets on the way down: neighbours differ by little more than the wave itself does.
    std::vector<float> steady(kSecond * 2, 0.5F);
    for (std::size_t i = kSecond; i < steady.size(); ++i) {
        steady[i] = 2.0F;
    }
    const std::vector<float> down = limited(steady);
    float step = 0.0F;
    for (std::size_t i = 2 * (kLater + 1); i < kSecond + 2 * kLater - 2; i += 2) {
        step = std::max(step, std::abs(down[i] - down[i - 2]));
    }
    CHECK(step < 0.01F);
}

TEST_CASE("limiter: another format begins anew, and nonsense does no harm", "[audio][limiter]") {
    audio::Limiter limiter;
    std::vector<float> loud(2000, 4.0F);
    limiter.process(loud, 2, kRate);
    std::vector<float> one(2000, 0.5F);
    limiter.process(one, 1, 44100);
    CHECK(one.front() == 0.0F);
    CHECK(one.back() == 0.5F);
    std::vector<float> odd(2000, 0.25F);
    odd[100] = std::nanf("");
    odd[200] = HUGE_VALF;
    limiter.process(odd, 1, 44100);
    CHECK(std::ranges::all_of(odd, [](float v) { return std::isfinite(v) && std::abs(v) <= 1.0F; }));
    std::vector<float> many(1200, -7.0F);  // twelve speakers
    limiter.process(many, 12, kRate);
    CHECK(loudest(many) == 1.0F);
    limiter.process({}, 2, kRate);
    limiter.process(many, 0, kRate);
    std::vector<float> slow(8, 9.0F);
    limiter.process(slow, 1, 1);
    CHECK(loudest(slow) <= 1.0F);
}
