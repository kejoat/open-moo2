// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/audio/placed_sound.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <numbers>

namespace openmoo2::audio {
namespace {
constexpr float kWidth = 0.6F;      // of all the way to one side, at the edge of the picture
constexpr float kDistance = 0.8F;   // how much half a picture beyond the edge counts
constexpr float kQuietest = 0.35F;  // however far away: the player shall know that something happens there
// With headphones, in degrees: the edge of the picture, and how much further a sound goes that is far beyond it.
constexpr float kEdge = 50.0F;
constexpr float kBeyond = 60.0F;
// The same with speakers around the player; those in front stand at 30 degrees.
constexpr float kRingEdge = 40.0F;
constexpr float kRingBeyond = 70.0F;
constexpr double kDeep = 110.0;  // Hz

float loud_at(const EffectPlace& place) noexcept {
    const float away = static_cast<float>(std::max(place.away, 0)) / 100.0F;
    return std::max(kQuietest, 1.0F / (1.0F + kDistance * away));
}

// To the side: evenly to the edge of the picture, then ever slower.
float degrees_at(const EffectPlace& place, float edge, float beyond) noexcept {
    const float inside = edge * static_cast<float>(std::clamp(place.across, -100, 100)) / 100.0F;
    const float over = static_cast<float>(std::max(std::abs(place.across) - 100, 0)) / 100.0F;
    const float further = beyond * over / (1.0F + over);
    return place.across < 0 ? inside - further : inside + further;
}

// One sample of a channel, between -1 and 1.
float sample_at(std::span<const std::uint8_t> samples, SampleKind kind, std::size_t index) noexcept {
    if (kind == SampleKind::u8) {
        return (static_cast<float>(samples[index]) - 128.0F) / 128.0F;
    }
    float out = 0.0F;
    std::memcpy(&out, &samples[index * sizeof(float)], sizeof(float));
    return out;
}
}  // namespace

SideGains gains_at(const EffectPlace& place) noexcept {
    const float across = kWidth * static_cast<float>(std::clamp(place.across, -100, 100)) / 100.0F;
    const float turn = (across + 1.0F) * std::numbers::pi_v<float> / 4.0F;
    const float loud = std::numbers::sqrt2_v<float> * loud_at(place);
    if (place.across == 0 && place.away <= 0) {
        return {};  // exactly as without a place
    }
    return {.left = loud * std::cos(turn), .right = loud * std::sin(turn)};
}

HeadPlace head_place(const EffectPlace& place) noexcept {
    return {.degrees = degrees_at(place, kEdge, kBeyond), .loud = loud_at(place)};
}

HeadPlace ring_place(const EffectPlace& place) noexcept {
    return {.degrees = degrees_at(place, kRingEdge, kRingBeyond), .loud = loud_at(place)};
}

Listening listening_on(Listening wish, int channels) noexcept {
    if (wish == Listening::speakers || wish == Listening::headphones || channels < 6) {
        return wish == Listening::headphones ? wish : Listening::speakers;
    }
    return wish == Listening::surround_51 || channels < 8 ? Listening::surround_51 : Listening::surround_71;
}

std::size_t channels_of(Listening how) noexcept {
    return how == Listening::surround_71 ? 8 : how == Listening::surround_51 ? 6 : 2;
}

// Four low-pass steps of the first two orders: 24 dB less for each octave above.
std::vector<float> deep_part(std::span<const float> samples, std::uint32_t rate) {
    std::vector<float> out(samples.begin(), samples.end());
    if (rate < 8 * kDeep) {
        return out;  // nothing else is in it
    }
    const double k = std::tan(std::numbers::pi * kDeep / rate);
    const double norm = 1.0 / (1.0 + std::numbers::sqrt2 * k + k * k);
    const double b = k * k * norm;
    const double a1 = 2.0 * (k * k - 1.0) * norm;
    const double a2 = (1.0 - std::numbers::sqrt2 * k + k * k) * norm;
    for (int pass = 0; pass < 2; ++pass) {
        double z1 = 0.0;
        double z2 = 0.0;
        for (float& sample : out) {
            const double in = sample;
            const double now = b * in + z1;
            z1 = 2.0 * b * in - a1 * now + z2;
            z2 = b * in - a2 * now;
            sample = static_cast<float>(now);
        }
    }
    return out;
}

std::vector<float> point_sound(std::span<const std::uint8_t> samples, const PcmFormat& format) {
    const std::size_t channels = std::max(format.channels, 1U);
    const std::size_t frames = samples.size() / std::max<std::size_t>(format.frame_bytes(), 1);
    std::vector<float> out;
    out.reserve(frames);
    for (std::size_t f = 0; f < frames; ++f) {
        float point = 0.0F;
        for (std::size_t c = 0; c < channels; ++c) {
            point += sample_at(samples, format.kind, f * channels + c);
        }
        out.push_back(point / static_cast<float>(channels));
    }
    return out;
}

std::vector<float> placed_sound(std::span<const std::uint8_t> samples, const PcmFormat& format,
                                const SideGains& gains) {
    const std::vector<float> points = point_sound(samples, format);
    std::vector<float> out;
    out.reserve(points.size() * 2);
    for (const float point : points) {
        out.push_back(point * gains.left);
        out.push_back(point * gains.right);
    }
    return out;
}

}  // namespace openmoo2::audio
