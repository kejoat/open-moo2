// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Streaming sound for videos (#79): the sink the video player queues its sound into. The real one is
// platform::AudioStream, the silent one (NullSink: --mute, headless runs, tests) is here. Whole-clip playback of WAV
// entries is audio::AudioDevice in audio.hpp.
#include <cstddef>
#include <cstdint>
#include <span>

namespace openmoo2::audio {

// The form of one sample: unsigned 8 bit around 128, as all sounds of the original have it, or floating point around 0
// (what the program has worked out itself, clean_sound.hpp).
enum class SampleKind : std::uint8_t { u8, f32 };

// PCM, channels interleaved.
struct PcmFormat {
    std::uint32_t rate = 0;      // samples per second per channel
    std::uint32_t channels = 0;  // 1 or 2
    SampleKind kind = SampleKind::u8;
    // One sample of every channel.
    [[nodiscard]] std::size_t frame_bytes() const noexcept {
        return std::size_t{channels} * (kind == SampleKind::f32 ? sizeof(float) : std::size_t{1});
    }
    [[nodiscard]] std::uint64_t bytes_per_second() const noexcept { return std::uint64_t{rate} * frame_bytes(); }
    friend bool operator==(const PcmFormat&, const PcmFormat&) = default;
};

struct EffectPlace;  // of game_audio.hpp

// A stream of samples to a device, or to nowhere.
class AudioSink {
public:
    AudioSink() = default;
    AudioSink(const AudioSink&) = delete;
    AudioSink& operator=(const AudioSink&) = delete;
    AudioSink(AudioSink&&) = delete;
    AudioSink& operator=(AudioSink&&) = delete;
    virtual ~AudioSink() = default;

    // (Re)starts a stream of this format and drops queued data. False: no sound possible (the caller goes on silently).
    [[nodiscard]] virtual bool open(const PcmFormat& format) = 0;
    // The same for one channel of floating point samples that sound from this place, worked out by a library: the whole
    // sound then comes with one queue(). False: this sink cannot do that, the caller works out the two sides itself.
    [[nodiscard]] virtual bool open_at(const PcmFormat& /*format*/, const EffectPlace& /*place*/) { return false; }
    // Whether sounds opened from now on also have the echo of the room (#1880): they come whole with the first queue().
    virtual void echo(bool /*on*/) {}
    // Appends samples to the stream (only after a successful open): their bytes, whatever their kind.
    virtual void queue(std::span<const std::uint8_t> samples) = 0;
    // Bytes queued but not yet played; the difference to what was queued is the playback position. 0 when everything
    // has been played: who waits for the end of a sound waits for that.
    [[nodiscard]] virtual std::size_t queued_bytes() const = 0;
    // True when the sink plays to a real device whose consumption can serve as the clock of a video.
    [[nodiscard]] virtual bool is_clock() const noexcept = 0;
    // Stops the stream and drops queued data.
    virtual void close() = 0;
    // Volume in percent (0 to 100), at once for all that is queued and for every stream opened later. False: this sink
    // cannot do that, its samples have to come with their volume.
    virtual bool set_gain(int /*percent*/) noexcept { return false; }
};

// Plays nothing and is no clock (the video then runs on the screen clock). Used for --mute and headless runs.
class NullSink final : public AudioSink {
public:
    [[nodiscard]] bool open(const PcmFormat&) override { return true; }
    void queue(std::span<const std::uint8_t>) override {}
    [[nodiscard]] std::size_t queued_bytes() const override { return 0; }
    [[nodiscard]] bool is_clock() const noexcept override { return false; }
    void close() override {}
};

}  // namespace openmoo2::audio
