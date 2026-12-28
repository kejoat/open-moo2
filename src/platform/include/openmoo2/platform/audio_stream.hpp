// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The default playback device as a streaming audio::AudioSink (SDL3 audio stream, 8-bit unsigned PCM). Starts the SDL
// audio subsystem on first open() and stops it again in the destructor. Never throws: a device that cannot be opened is
// logged and open() returns false, the game goes on silently.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "openmoo2/audio/stream.hpp"

namespace openmoo2::platform {

void drop_sound_connection();

// One device for many streams (#1876, Remake): the system mixes them, and an audio::Limiter in front of the card keeps
// the sum from being cut off, however many sound at once. Opened with the first stream that plays. A copy is the same
// output; its streams keep it alive.
class SoundOutput {
public:
    SoundOutput();
    [[nodiscard]] std::unique_ptr<audio::AudioSink> stream() const;

    struct Device;  // of audio_stream.cpp

private:
    std::shared_ptr<Device> device_;
};

// Without a SoundOutput every stream opens the default device for itself, as Classic does.
class AudioStream final : public audio::AudioSink {
public:
    AudioStream();
    explicit AudioStream(std::shared_ptr<SoundOutput::Device> shared);
    ~AudioStream() override;

    [[nodiscard]] bool open(const audio::PcmFormat& format) override;
    void queue(std::span<const std::uint8_t> samples) override;
    [[nodiscard]] std::size_t queued_bytes() const override;
    [[nodiscard]] bool is_clock() const noexcept override;
    void close() override;
    bool set_gain(int percent) noexcept override;

private:
    friend void drop_sound_connection();
    static void drop_all();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// SDL connects to the sound server once, when the first stream opens, and all streams share that connection. A server
// that restarts leaves it dead: SDL neither says so nor connects again (#1579).
// Ends the connection and closes every stream; the next open() connects anew, to the same kind of server. That one can
// wait without an end when the server hangs: ask a SoundTrial first.
void drop_sound_connection();

}  // namespace openmoo2::platform
