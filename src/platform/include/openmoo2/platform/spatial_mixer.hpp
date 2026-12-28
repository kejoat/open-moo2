// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Sounds with a place, worked out by OpenAL Soft (#1878, docs/design/spatial-sound.md). The library is a file of its
// own beside the program that a player can exchange. It is loaded when it is first needed and gives finished samples
// into memory: it opens no sound card, reads no settings, and this is the only place of the program that talks to it.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>

#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/audio/placed_sound.hpp"
#include "openmoo2/audio/room.hpp"

namespace openmoo2::platform {

// Where the library lies for a program in this folder: beside it, on Linux also in ../lib (the package). Empty
// when the folder is not known: the library never comes from the current folder.
[[nodiscard]] std::filesystem::path spatial_library_file(const std::filesystem::path& program_folder);
// How many different files have been loaded so far. Classic leaves it at 0.
[[nodiscard]] int spatial_libraries_loaded() noexcept;

// One mix of many voices. Everything but render() belongs to the main thread.
class SpatialMixer {
public:
    static constexpr std::uint32_t kRate = 48000;  // what render() gives, whatever the sound card wants
    static constexpr std::size_t kMostChannels = 8;

    // Null when the file is missing or not what it should be, with one line in the log; never a box of the system.
    [[nodiscard]] static std::unique_ptr<SpatialMixer> open(const std::filesystem::path& file, audio::Listening how);
    ~SpatialMixer();
    SpatialMixer(const SpatialMixer&) = delete;
    SpatialMixer& operator=(const SpatialMixer&) = delete;

    [[nodiscard]] audio::Listening listening() const noexcept;
    [[nodiscard]] std::size_t channels() const noexcept;  // of what render() gives: audio::channels_of(listening())
    // Another way to listen; what plays goes on. Nobody may be in render() meanwhile. False: the library refuses, and
    // nothing can be said about what it does from now on.
    [[nodiscard]] bool listen(audio::Listening how);
    // Sounds that start from now on and want it have the echo of this room (#1880); what plays keeps its own. False:
    // the library cannot do it.
    [[nodiscard]] bool has_rooms() const noexcept;
    bool enter(audio::Room room, float strength);
    // The next samples, the channels interleaved in the order of audio::channels_of. For the sound thread: no lock, no
    // memory, no log.
    void render(std::span<float> out) noexcept;

    struct Impl;

    // One sound at a time. It must end before its mixer.
    class Voice {
    public:
        explicit Voice(Impl& mixer);
        ~Voice();
        Voice(const Voice&) = delete;
        Voice& operator=(const Voice&) = delete;

        // Plays this sound (one channel) from its beginning, in place of the one before; false: the library refuses it.
        // `in_room`: also with the echo of the room.
        [[nodiscard]] bool play(std::span<const float> samples, std::uint32_t rate, const audio::EffectPlace& place,
                                int percent, bool in_room = false);
        // Only the echo, of a sound that somebody else plays.
        [[nodiscard]] bool play_echo(std::span<const float> samples, std::uint32_t rate, int percent);
        // Samples that have not been rendered yet; 0 = over.
        [[nodiscard]] std::size_t left() const;
        void set_volume(int percent);
        void stop();

    private:
        void apply_volume() const;
        [[nodiscard]] bool begin(std::span<const float> samples, std::uint32_t rate, const audio::EffectPlace& place,
                                 int percent, bool in_room, bool only_echo);
        void play_deep(std::span<const float> samples, std::uint32_t rate);
        Impl& mixer_;
        unsigned source_ = 0;
        unsigned buffer_ = 0;
        unsigned deep_source_ = 0;  // of a blast, for the speaker for deep sounds; made when it is first needed
        unsigned deep_buffer_ = 0;
        std::size_t length_ = 0;
        float loud_ = 1.0F;  // of its place
        float deep_loud_ = 1.0F;
        int percent_ = 100;
    };
    [[nodiscard]] std::unique_ptr<Voice> voice();

private:
    explicit SpatialMixer(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace openmoo2::platform
