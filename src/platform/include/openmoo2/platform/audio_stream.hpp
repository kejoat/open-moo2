// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The default playback device as a streaming audio::AudioSink (SDL3 audio stream, 8-bit unsigned PCM). Starts the SDL
// audio subsystem on first open() and stops it again in the destructor. Never throws: a device that cannot be opened is
// logged and open() returns false, the game goes on silently.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/audio/placed_sound.hpp"
#include "openmoo2/audio/room.hpp"
#include "openmoo2/audio/stream.hpp"

namespace openmoo2::platform {

void drop_sound_connection();

// One device for many streams (#1876, Remake): the system mixes them, and an audio::Limiter in front of the card keeps
// the sum from being cut off, however many sound at once. Opened with the first stream that plays. A copy is the same
// output; its streams keep it alive.
class SoundOutput {
public:
    // `spatial_library`: the file that works out sounds with a place (spatial_mixer.hpp); without one its streams say
    // no to open_at().
    // `default_name`: who says the name of the system's default device; unset = the system. For tests.
    explicit SoundOutput(std::filesystem::path spatial_library = {}, std::function<std::string()> default_name = {});
    [[nodiscard]] std::unique_ptr<audio::AudioSink> stream() const;
    // The same for music, which can also come from behind (music_to_rear).
    [[nodiscard]] std::unique_ptr<audio::AudioSink> music_stream() const;

    // The device by its name (sound_devices()), empty = the system's default. One that is not there counts as the
    // default until it comes. Takes effect with the next open, or at once by move().
    void choose(std::string name) const;
    // To the device that counts now, after choose(), when one came or went, or when another one is the system's default
    // (SDL goes there by itself, but on Linux it keeps the number of speakers of the one before): what is queued goes
    // on there. Where no device can be opened every stream is closed (is_clock() is false then).
    void move() const;
    // Whether the sounds stand on a device of the player's choice that is gone: SDL moves only those on the default
    // device by itself. False when they are on the default because the chosen one was never there. Opens nothing.
    [[nodiscard]] bool lost() const;

    // Sounds with a place, for this way to listen; none = there are none. Loads the library the first time; one that is
    // missing or wrong is not tried again. At once, also for what plays. More speakers than the device has are not
    // used (audio::listening_on), also when it changes later.
    void listen(std::optional<audio::Listening> how) const;
    // Music softly from the speakers behind, too, where this wish finds more than two of them (#1879); none = never.
    void music_to_rear(std::optional<audio::Listening> how) const;
    // The room whose echo is heard with sounds that want it (AudioSink::echo, #1880), from 0 = none to 1 = full. Loads
    // the library when there is to be one.
    void room(audio::Room room, float strength) const;
    // Whether the library is there and can do that; loads it.
    [[nodiscard]] bool has_rooms() const;
    // How loud everything with a place and every echo is, from 0 to 1: what still rings has no other volume.
    void front(float share) const;
    // The device may have another number of speakers now: another one is the system's default, or the player has set it
    // up anew.
    void look_at_speakers() const;

    struct Device;  // of audio_stream.cpp

private:
    std::shared_ptr<Device> device_;
};

// The names of the devices that can play sound now, each once; empty as long as nothing has opened one.
[[nodiscard]] std::vector<std::string> sound_devices();
// How many channels the device of this name has as the system says (empty or not there = the default); 2 when nobody
// knows.
[[nodiscard]] int sound_channels(const std::string& name);

// Without a SoundOutput every stream opens the default device for itself, as Classic does.
class AudioStream final : public audio::AudioSink {
public:
    AudioStream();
    explicit AudioStream(std::shared_ptr<SoundOutput::Device> shared);
    void is_music();  // it may come from behind, too
    ~AudioStream() override;

    [[nodiscard]] bool open(const audio::PcmFormat& format) override;
    [[nodiscard]] bool open_at(const audio::PcmFormat& format, const audio::EffectPlace& place) override;
    void echo(bool on) override;
    void queue(std::span<const std::uint8_t> samples) override;
    [[nodiscard]] std::size_t queued_bytes() const override;
    [[nodiscard]] bool is_clock() const noexcept override;
    void close() override;
    bool set_gain(int percent) noexcept override;

private:
    friend void drop_sound_connection();
    friend class SoundOutput;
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
