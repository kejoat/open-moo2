// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Volume setting for streaming sound (#161): wraps any AudioSink. One that has a volume of its own is told (#1274);
// for any other one the samples are scaled before they are queued, those of 8 bits around the silence value 128. 100 %
// passes the samples unchanged, 0 % is silence.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "openmoo2/audio/stream.hpp"

namespace openmoo2::audio {

// One sample scaled to `percent` (0..100, clamped) of its distance from the silence value 128.
[[nodiscard]] std::uint8_t scale_sample_u8(std::uint8_t sample, int percent) noexcept;

// Lets a piece of sound go down to silence, evenly from its first sample to its last.
void fall_to_silence(std::span<std::uint8_t> samples, const PcmFormat& format) noexcept;

class VolumeSink final : public AudioSink {
public:
    explicit VolumeSink(std::unique_ptr<AudioSink> inner, int percent = 100) : inner_(std::move(inner)) {
        set_volume(percent);
    }

    // At once when follows_at_once(), else for samples queued from now on.
    void set_volume(int percent) noexcept {
        percent_ = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
        at_once_ = inner_->set_gain(percent_);
    }
    // Sound that is queued already takes a new volume: a long queue does no harm.
    [[nodiscard]] bool follows_at_once() const noexcept { return at_once_; }
    [[nodiscard]] int volume() const noexcept { return percent_; }

    [[nodiscard]] bool open(const PcmFormat& format) override {
        kind_ = format.kind;
        return inner_->open(format);
    }
    [[nodiscard]] bool open_at(const PcmFormat& format, const EffectPlace& place) override {
        kind_ = format.kind;
        return inner_->open_at(format, place);
    }
    void echo(bool on) override { inner_->echo(on); }
    void queue(std::span<const std::uint8_t> samples) override;
    [[nodiscard]] std::size_t queued_bytes() const override { return inner_->queued_bytes(); }
    [[nodiscard]] bool is_clock() const noexcept override { return inner_->is_clock(); }
    void close() override { inner_->close(); }
    bool set_gain(int percent) noexcept override {
        set_volume(percent);
        return at_once_;
    }

private:
    std::unique_ptr<AudioSink> inner_;
    int percent_ = 100;
    bool at_once_ = false;
    SampleKind kind_ = SampleKind::u8;
    std::vector<std::uint8_t> scratch_;
};

}  // namespace openmoo2::audio
