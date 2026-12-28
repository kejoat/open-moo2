// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/audio/limiter.hpp"

#include <algorithm>
#include <cmath>

namespace openmoo2::audio {
namespace {
constexpr float kFull = 1.0F;
constexpr std::uint32_t kAheadPerSecond = 200;  // 5 ms
constexpr float kBackSeconds = 0.12F;           // most of the way back
constexpr float kNearlyBack = 0.999F;           // nobody hears the rest, and in steps of a float it would never end
}  // namespace

Limiter::Limiter() : line_(kMostAhead * kMostChannels), needs_(kMostAhead), past_(kMostAhead) {}

void Limiter::begin(std::size_t channels, std::uint32_t rate) noexcept {
    channels_ = channels;
    rate_ = rate;
    ahead_ = std::clamp<std::size_t>(rate / kAheadPerSecond, 1, kMostAhead);
    back_ = 1.0F - std::exp(-1.0F / (kBackSeconds * static_cast<float>(std::max<std::uint32_t>(rate, 1))));
    now_ = 0;
    std::ranges::fill(line_, 0.0F);
    first_ = count_ = 0;
    held_ = kFull;
    std::ranges::fill(past_, kFull);
    sum_ = static_cast<double>(ahead_);
    at_rest_ = ahead_;
}

// The gain of the frame that leaves now, after one came that needs `needed`.
float Limiter::gain_for(float needed) noexcept {
    // The smallest of the frames on their way; the oldest one has left.
    while (count_ > 0 && needs_[first_].frame + ahead_ <= now_) {
        first_ = (first_ + 1) % ahead_;
        --count_;
    }
    while (count_ > 0 && needs_[(first_ + count_ - 1) % ahead_].gain >= needed) {
        --count_;
    }
    needs_[(first_ + count_) % ahead_] = {now_, needed};
    ++count_;
    const float smallest = needs_[first_].gain;
    // Down at once, back slowly. The mean below makes a slope of every step.
    held_ = smallest <= held_ ? smallest : held_ + (smallest - held_) * back_;
    if (smallest >= kFull && held_ > kNearlyBack) {
        held_ = kFull;
    }
    float& oldest = past_[now_ % ahead_];
    at_rest_ += (held_ >= kFull ? std::size_t{1} : std::size_t{0});
    at_rest_ -= (oldest >= kFull ? std::size_t{1} : std::size_t{0});
    sum_ += static_cast<double>(held_) - static_cast<double>(oldest);
    oldest = held_;
    if (at_rest_ == ahead_) {  // exact, whatever the sum has gathered
        sum_ = static_cast<double>(ahead_);
        return kFull;
    }
    return static_cast<float>(sum_ / static_cast<double>(ahead_));
}

void Limiter::process(std::span<float> samples, std::size_t channels, std::uint32_t rate) noexcept {
    if (channels == 0) {
        return;
    }
    if (channels > kMostChannels) {
        for (float& s : samples) {
            s = std::clamp(s, -kFull, kFull);
        }
        return;
    }
    if (channels != channels_ || rate != rate_) {
        begin(channels, rate);
    }
    for (std::size_t at = 0; at + channels <= samples.size(); at += channels) {
        const std::span<float> frame = samples.subspan(at, channels);
        float peak = 0.0F;
        for (float& s : frame) {
            s = std::isfinite(s) ? s : 0.0F;
            peak = std::max(peak, std::abs(s));
        }
        const float gain = gain_for(peak > kFull ? kFull / peak : kFull);
        const std::size_t in = now_ % ahead_;
        const std::size_t out = (now_ + 1) % ahead_;
        for (std::size_t c = 0; c < channels; ++c) {
            line_[in * channels + c] = frame[c];
        }
        for (std::size_t c = 0; c < channels; ++c) {
            frame[c] = std::clamp(line_[out * channels + c] * gain, -kFull, kFull);
        }
        ++now_;
    }
}

}  // namespace openmoo2::audio
