// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/audio/volume_sink.hpp"

#include <cstring>

namespace openmoo2::audio {
namespace {
// Floating point samples that lie in bytes; `by` gives the factor of the n-th one.
template <class Factor>
void scale_floats(std::span<std::uint8_t> bytes, Factor by) noexcept {
    for (std::size_t n = 0; (n + 1) * sizeof(float) <= bytes.size(); ++n) {
        float sample = 0.0F;
        std::memcpy(&sample, &bytes[n * sizeof(float)], sizeof(float));
        sample *= by(n);
        std::memcpy(&bytes[n * sizeof(float)], &sample, sizeof(float));
    }
}
}  // namespace

void fall_to_silence(std::span<std::uint8_t> samples, const PcmFormat& format) noexcept {
    if (format.kind == SampleKind::f32) {
        const auto count = static_cast<float>(samples.size() / sizeof(float));
        scale_floats(samples, [count](std::size_t n) { return 1.0F - static_cast<float>(n) / count; });
        return;
    }
    for (std::size_t i = 0; i < samples.size(); ++i) {
        samples[i] = scale_sample_u8(samples[i], static_cast<int>(100 - 100 * i / samples.size()));
    }
}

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
    if (kind_ == SampleKind::f32) {
        scratch_.assign(samples.begin(), samples.end());
        scale_floats(scratch_, [this](std::size_t) { return static_cast<float>(percent_) / 100.0F; });
        inner_->queue(scratch_);
        return;
    }
    scratch_.resize(samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        scratch_[i] = scale_sample_u8(samples[i], percent_);
    }
    inner_->queue(scratch_);
}

}  // namespace openmoo2::audio
