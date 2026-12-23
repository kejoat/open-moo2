// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Sound and music logic (no SDL; the device is platform's job, ADR 0005).
//
// PcmClip: the samples of one WAV entry (PCM, 8 or 16 bit) as a view into the entry bytes.
// AudioDevice: what the programs play through. NullAudioDevice is the silent one (--mute, tests, headless runs): it
// keeps the state of a playing clip (advanced by advance()), so views and tests behave as with a real device but
// nothing is ever sent to the sound card. The SDL device is platform::open_audio_device().
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::audio {

// The samples of one WAV entry.
struct PcmClip {
    std::uint16_t channels = 0;
    std::uint32_t rate = 0;
    std::uint16_t bits = 0;                // 8 (unsigned samples) or 16 (signed, little endian)
    std::span<const std::uint8_t> data{};  // the samples, a view into the WAV entry (keep it alive)

    [[nodiscard]] std::size_t frame_bytes() const noexcept { return static_cast<std::size_t>(channels) * bits / 8; }
    [[nodiscard]] double seconds() const noexcept;
};

// Finds the format and the "data" chunk of a WAV entry. Fails (message with the values) for anything but PCM with 1-2
// channels and 8 or 16 bits, a zero rate or a missing data chunk. A data chunk that passes the entry end is cut.
[[nodiscard]] Expected<PcmClip, std::string> pcm_from_wav(std::span<const std::uint8_t> entry,
                                                          std::string_view name = "<entry>");

// What the programs play whole clips through.
class AudioDevice {
public:
    AudioDevice() = default;
    AudioDevice(const AudioDevice&) = delete;
    AudioDevice& operator=(const AudioDevice&) = delete;
    virtual ~AudioDevice() = default;

    // Starts the clip (replacing a playing one). False with `error` set when the device cannot play it.
    virtual bool play(const PcmClip& clip, std::string& error) = 0;
    virtual void stop() = 0;
    [[nodiscard]] virtual bool playing() const = 0;
    // Time passed (the viewer calls it every frame); only the silent device needs it.
    virtual void advance(std::uint32_t /*elapsed_ms*/) {}
    // True when nothing reaches a sound card (shown in the viewer's status line).
    [[nodiscard]] virtual bool muted() const = 0;
};

// The silent device: keeps the state of a playing clip and nothing more.
class NullAudioDevice final : public AudioDevice {
public:
    bool play(const PcmClip& clip, std::string& error) override;
    void stop() override;
    [[nodiscard]] bool playing() const override { return playing_; }
    void advance(std::uint32_t elapsed_ms) override;
    [[nodiscard]] bool muted() const override { return true; }
    [[nodiscard]] std::size_t clips_started() const noexcept { return started_; }

private:
    bool playing_ = false;
    double remaining_ = 0.0;
    std::size_t started_ = 0;
};

}  // namespace openmoo2::audio
