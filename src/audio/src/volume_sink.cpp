// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/audio/volume_sink.hpp"

namespace openmoo2::audio {

std::uint8_t scale_sample_u8(std::uint8_t sample, int percent) noexcept {
    const int p = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
    const int centred = static_cast<int>(sample) - 128;
    return static_cast<std::uint8_t>(128 + centred * p / 100);
}

void VolumeSink::queue(std::span<const std::uint8_t> samples) {
    if (percent_ >= 100 || at_once_) {
        inner_->queue(samples);
        return;
    }
    scratch_.resize(samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        scratch_[i] = scale_sample_u8(samples[i], percent_);
    }
    inner_->queue(scratch_);
}

}  // namespace openmoo2::audio
