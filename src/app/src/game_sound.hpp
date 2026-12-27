// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The app's AudioBackend (#206): reads the music tracks and sound effects of the player's own STREAM / STREAMHD /
// SOUND archives and feeds them to the platform sinks (or to silent sinks for --mute and headless runs). Never writes
// or caches any audio; a missing archive or entry only makes that sound unavailable.
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>

#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/audio/volume_sink.hpp"
#include "openmoo2/content/data_files.hpp"

namespace openmoo2::app {

// Where the sound goes.
struct SoundSystem {
    std::function<std::unique_ptr<audio::AudioSink>()> stream{};  // a device for one channel
};

class GameSound final : public audio::AudioBackend {
public:
    static constexpr std::size_t kEffectChannels = 4;

    // `files` may be null (no data folder: everything is unavailable) and must outlive this object. `silent` = --mute
    // or headless: nothing reaches a sound card, the track clock is simulated from the screen ticks.
    GameSound(content::DataFiles* files, bool silent, int music_percent, int effects_percent);
    GameSound(content::DataFiles* files, SoundSystem system, int music_percent, int effects_percent);

    // Volumes in percent, applied to the running sinks.
    void set_volumes(int music_percent, int effects_percent);

    // audio::AudioBackend: one music track and four effect channels. As in the original a running track goes down first
    // and only then the next one comes up (docs/re/game-audio.md "How the music fades", #1674); nothing waits for it.
    bool start_music(audio::TrackId track, bool loop) override;
    void stop_music() override;
    [[nodiscard]] bool music_playing() const override;
    bool play_effect(std::uint8_t entry, int pitch) override;
    void fade_effect(std::uint8_t entry) override;
    void stop_effects() override;
    // Once for every picture that is drawn. A fade goes by the time since the last call, for a picture can last as
    // long as it likes; silent sinks count a call as a tick of the screen clock, so a test run is always the same.
    void tick() override;
    // The same after a time of the caller's choice.
    void pass(std::chrono::microseconds time);

    // Whether an effect of this entry still sounds on a channel; never with silent sinks.
    [[nodiscard]] bool effect_playing(std::uint8_t entry) const;
    // How loud the music is now, in percent: below the player's volume while it fades. 0 = none.
    [[nodiscard]] int music_level() const noexcept { return active_ ? level_ : 0; }

private:
    // A sink for one channel.
    [[nodiscard]] std::unique_ptr<audio::VolumeSink> make_sink(int percent) const;

    content::DataFiles* files_;
    SoundSystem system_;
    std::unique_ptr<audio::VolumeSink> music_sink_;
    std::array<std::unique_ptr<audio::VolumeSink>, kEffectChannels> effect_sinks_{};
    std::size_t next_effect_ = 0;
    // What each effect channel plays: a view into the archive kept by files_.
    struct Playing {
        std::uint8_t entry = 0;
        std::span<const std::uint8_t> samples{};
        audio::PcmFormat format{};
        std::uint64_t number = 0;  // counts the started effects
    };
    std::array<Playing, kEffectChannels> playing_{};
    std::uint64_t effects_started_ = 0;

    // A track: a view into the archive kept by files_.
    struct Track {
        audio::TrackId id = 0;
        std::span<const std::uint8_t> samples{};
        audio::PcmFormat format{};
        bool loop = false;
    };
    [[nodiscard]] std::optional<Track> find_track(audio::TrackId track, bool loop) const;
    bool open_track(const Track& track);  // begins it in silence, it comes up from there
    void close_music();
    void feed();
    void fade_music(std::chrono::microseconds passed);

    int music_percent_ = 100;                  // the player's volume
    int level_ = 0;                            // that of the track now
    int fade_step_ = 0;                        // percent at every pass: below 0 on the way down, 0 = no fade
    std::chrono::microseconds fade_clock_{0};  // towards the next step
    std::optional<std::chrono::steady_clock::time_point> last_tick_{};
    std::optional<Track> next_{};  // begins when the running one is silent

    // The running track.
    std::span<const std::uint8_t> samples_{};
    audio::PcmFormat format_{};
    bool active_ = false;
    bool loop_ = false;
    std::size_t fed_ = 0;     // real sink: bytes handed to the sink
    double clock_pos_ = 0.0;  // silent sink: simulated play position in bytes
    bool finished_ = false;
};

}  // namespace openmoo2::app
