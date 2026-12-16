// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Volume setting for streaming sound (#161): wraps any AudioSink and scales the unsigned 8-bit samples around the
// silence value 128 before queueing them. 100 % passes the samples unchanged, 0 % queues silence.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "openmoo2/audio/stream.hpp"

namespace openmoo2::audio {

// One sample scaled to `percent` (0..100, clamped) of its distance from the silence value 128.
[[nodiscard]] std::uint8_t scale_sample_u8(std::uint8_t sample, int percent) noexcept;

class VolumeSink final : public AudioSink {
public:
    explicit VolumeSink(std::unique_ptr<AudioSink> inner, int percent = 100) : inner_(std::move(inner)) {
        set_volume(percent);
    }

    // Takes effect for samples queued from now on (already queued sound keeps its volume).
    void set_volume(int percent) noexcept { percent_ = percent < 0 ? 0 : (percent > 100 ? 100 : percent); }
    [[nodiscard]] int volume() const noexcept { return percent_; }

    [[nodiscard]] bool open(const PcmFormat& format) override { return inner_->open(format); }
    void queue(std::span<const std::uint8_t> samples) override;
    [[nodiscard]] std::size_t queued_bytes() const override { return inner_->queued_bytes(); }
    [[nodiscard]] bool is_clock() const noexcept override { return inner_->is_clock(); }
    void close() override { inner_->close(); }

private:
    std::unique_ptr<AudioSink> inner_;
    int percent_ = 100;
    std::vector<std::uint8_t> scratch_;
};

}  // namespace openmoo2::audio
