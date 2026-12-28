// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The cleaner sound out of 8 bit samples (#1881), on made-up waves: less hiss, nothing lost, nothing added, not later.
#include "openmoo2/audio/clean_sound.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>
#include <vector>

using namespace openmoo2;

namespace {

constexpr std::uint32_t kOld = 22050;
constexpr std::uint32_t kNew = audio::CleanSound::kRate;

double wave(double pitch, double level, double time) {
    return level * std::sin(2.0 * std::numbers::pi * pitch * time);
}

// A second of a wave as the game's archives would hold it.
std::vector<std::uint8_t> old_wave(double pitch, double level, std::uint32_t rate = kOld) {
    std::vector<std::uint8_t> out(rate);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<std::uint8_t>(
            std::clamp(std::lround(128.0 + 128.0 * wave(pitch, level, static_cast<double>(i) / rate)), 0L, 255L));
    }
    return out;
}

// How far the samples are from the true wave on average, without the first and last moment.
double error_of(std::span<const float> s, double pitch, double level, double rate) {
    double sum = 0.0;
    std::size_t count = 0;
    for (std::size_t i = s.size() / 10; i < s.size() * 9 / 10; ++i, ++count) {
        const double off = static_cast<double>(s[i]) - wave(pitch, level, static_cast<double>(i) / rate);
        sum += off * off;
    }
    return std::sqrt(sum / static_cast<double>(count));
}

// How strong one pitch is in the samples.
double strength(std::span<const float> s, double pitch) {
    double re = 0.0;
    double im = 0.0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const double turn = 2.0 * std::numbers::pi * pitch * static_cast<double>(i) / kNew;
        const double window =
            0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(s.size()));
        re += static_cast<double>(s[i]) * std::cos(turn) * window;
        im += static_cast<double>(s[i]) * std::sin(turn) * window;
    }
    return 4.0 * std::sqrt(re * re + im * im) / static_cast<double>(s.size());
}

float loudest(std::span<const float> s) {
    float peak = 0.0F;
    for (const float v : s) {
        peak = std::max(peak, std::abs(v));
    }
    return peak;
}

}  // namespace

TEST_CASE("clean sound: a quiet wave has less hiss, is as loud as before and not later", "[audio][clean]") {
    constexpr double kLevel = 0.06;
    const std::vector<std::uint8_t> old = old_wave(437.3, kLevel);
    std::vector<float> raw;
    for (const std::uint8_t v : old) {
        raw.push_back((static_cast<float>(v) - 128.0F) / 128.0F);
    }
    const std::vector<float> clean = audio::clean_sound(old, {kOld, 1});
    CHECK(clean.size() == kNew);
    // A wave that came later would be far from the true one: a tenth of a millisecond alone makes 0.012.
    const double before = error_of(raw, 437.3, kLevel, kOld);
    const double after = error_of(clean, 437.3, kLevel, kNew);
    CAPTURE(before, after);
    CHECK(before > 0.002);
    CHECK(after < 0.75 * before);
    CHECK(std::abs(strength(clean, 437.3) - kLevel) < 0.002);
}

TEST_CASE("clean sound: the treble of music and weapons stays, and none is made up", "[audio][clean]") {
    for (const double pitch : {1000.0, 5000.0, 8000.0}) {
        CAPTURE(pitch);
        const std::vector<float> clean = audio::clean_sound(old_wave(pitch, 0.5), {kOld, 1});
        CHECK(std::abs(strength(clean, pitch) - 0.5) < 0.02);
        CHECK(strength(clean, kOld - pitch) < 0.002);  // the mirrored tone that a simple way would add
        CHECK(loudest(clean) < 0.56F);
    }
}

TEST_CASE("clean sound: silence is silence, and the loudest wave goes over full scale by little", "[audio][clean]") {
    const std::vector<float> silent = audio::clean_sound(std::vector<std::uint8_t>(5000, 128), {kOld, 2});
    CHECK(std::ranges::all_of(silent, [](float v) { return v == 0.0F; }));
    const std::vector<float> loud = audio::clean_sound(old_wave(300.0, 1.0), {kOld, 1});
    CHECK(loudest(loud) < 1.02F);  // the limiter behind it takes the rest
    CHECK(loudest(loud) > 0.97F);
}

TEST_CASE("clean sound: pieces of any size give the same as the whole, for every form of the archives",
          "[audio][clean]") {
    for (const audio::PcmFormat from :
         {audio::PcmFormat{22050, 1}, audio::PcmFormat{22050, 2}, audio::PcmFormat{10989, 1},
          audio::PcmFormat{11000, 2}, audio::PcmFormat{44100, 2}, audio::PcmFormat{96000, 1}}) {
        CAPTURE(from.rate, from.channels);
        std::vector<std::uint8_t> old = old_wave(200.0, 0.7, from.rate);
        const std::vector<float> whole = audio::clean_sound(old, from);
        const std::uint64_t frames = old.size() / from.channels;
        const std::uint64_t wanted = (frames * kNew + from.rate - 1) / from.rate;
        CHECK(whole.size() == wanted * from.channels);
        audio::CleanSound cleaner(from);
        CHECK(cleaner.format() == audio::PcmFormat{kNew, from.channels, audio::SampleKind::f32});
        std::vector<float> pieces;
        const std::size_t step = 37 * std::size_t{from.channels};
        for (std::size_t at = 0; at < old.size(); at += step) {
            cleaner.feed(std::span{old}.subspan(at, std::min(step, old.size() - at)), pieces);
        }
        cleaner.finish(pieces);
        CHECK(pieces == whole);
    }
    CHECK(audio::clean_sound({}, {kOld, 1}).empty());
}
