// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The app's AudioBackend (#206): reads the music tracks and sound effects of the player's own STREAM / STREAMHD /
// SOUND archives and feeds them to the platform sinks (or to silent sinks for --mute and headless runs). Never writes
// or caches any audio; a missing archive or entry only makes that sound unavailable.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/audio/volume_sink.hpp"
#include "openmoo2/content/data_files.hpp"

namespace openmoo2::app {

class GameSound final : public audio::AudioBackend {
public:
    static constexpr std::size_t kEffectChannels = 4;

    // `files` may be null (no data folder: everything is unavailable) and must outlive this object. `silent` = --mute
    // or headless: nothing reaches a sound card, the track clock is simulated from the screen ticks.
    GameSound(content::DataFiles* files, bool silent, int music_percent, int effects_percent);

    // Volumes in percent, applied to the running sinks.
    void set_volumes(int music_percent, int effects_percent);

    // audio::AudioBackend: one music track and four effect channels.
    bool start_music(audio::TrackId track, bool loop) override;
    void stop_music() override;
    [[nodiscard]] bool music_playing() const override;
    bool play_effect(std::uint8_t entry, int pitch) override;
    void fade_effect(std::uint8_t entry) override;
    void stop_effects() override;
    void tick() override;

    // Whether an effect of this entry still sounds on a channel; never with silent sinks.
    [[nodiscard]] bool effect_playing(std::uint8_t entry) const;

private:
    // A sink for one channel.
    [[nodiscard]] std::unique_ptr<audio::VolumeSink> make_sink(int percent) const;

    content::DataFiles* files_;
    bool silent_;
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

    // The running track: a view into the archive kept by files_.
    std::span<const std::uint8_t> samples_{};
    audio::PcmFormat format_{};
    bool active_ = false;
    bool loop_ = false;
    std::size_t fed_ = 0;     // real sink: bytes handed to the sink
    double clock_pos_ = 0.0;  // silent sink: simulated play position in bytes
    bool finished_ = false;
};

}  // namespace openmoo2::app
