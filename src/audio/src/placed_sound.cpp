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

float loud_at(const EffectPlace& place) noexcept {
    const float away = static_cast<float>(std::max(place.away, 0)) / 100.0F;
    return std::max(kQuietest, 1.0F / (1.0F + kDistance * away));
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
    const float inside = kEdge * static_cast<float>(std::clamp(place.across, -100, 100)) / 100.0F;
    const float over = static_cast<float>(std::max(std::abs(place.across) - 100, 0)) / 100.0F;
    const float further = kBeyond * over / (1.0F + over);
    return {.degrees = place.across < 0 ? inside - further : inside + further, .loud = loud_at(place)};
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
