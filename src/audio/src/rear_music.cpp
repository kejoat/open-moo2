// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/audio/rear_music.hpp"

#include <algorithm>

namespace openmoo2::audio {
namespace {
constexpr float kRear = 0.4F;       // of the front, for both speakers of a side together with 7.1
constexpr float kSoftness = 0.45F;  // a low-pass at about 4,500 Hz
constexpr float kShared = 0.70710678F;
}  // namespace

void RearMusic::process(std::span<const float> stereo, std::span<float> out, std::size_t channels) noexcept {
    std::ranges::fill(out, 0.0F);
    if (channels < 6) {
        return;
    }
    const std::size_t frames = std::min(stereo.size() / 2, out.size() / channels);
    for (std::size_t f = 0; f < frames; ++f) {
        for (std::size_t side = 0; side < 2; ++side) {
            const float now = stereo[2 * f + side];
            float& waiting = line_[2 * at_ + side];
            soft_[side] += kSoftness * (waiting - soft_[side]);
            waiting = now;
            out[f * channels + side] = now;
            const float rear = kRear * soft_[side] * (channels >= 8 ? kShared : 1.0F);
            for (std::size_t c = 4 + side; c < channels; c += 2) {
                out[f * channels + c] = rear;
            }
        }
        at_ = (at_ + 1) % kLater;
    }
}

}  // namespace openmoo2::audio
