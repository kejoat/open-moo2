// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "game_sound.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/audio/audio.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/platform/audio_stream.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {
namespace {
// The real sink is kept filled this far ahead: the music goes on while the program stands, for Windows does not come
// back from a window that is held at its title bar or its edge (#1274). A sink without a volume of its own gets less,
// or a change of the volume would come late.
constexpr std::size_t kLeadSeconds = 60;
constexpr std::size_t kShortLeadSeconds = 1;
constexpr std::uint64_t kFadesPerSecond = 2;  // a fading effect takes ten ticks of the 18.2 Hz timer in the original
}  // namespace

// Music and effects of the player's data: one channel of music and a few of effects.
GameSound::GameSound(content::DataFiles* files, bool silent, int music_percent, int effects_percent)
    : files_(files), silent_(silent), music_sink_(make_sink(music_percent)) {
    for (auto& sink : effect_sinks_) {
        sink = make_sink(effects_percent);
    }
}

// A device for one channel, or a silent one.
std::unique_ptr<audio::VolumeSink> GameSound::make_sink(int percent) const {
    std::unique_ptr<audio::AudioSink> device;
    if (silent_) {
        device = std::make_unique<audio::NullSink>();
    } else {
        device = std::make_unique<platform::AudioStream>();
    }
    return std::make_unique<audio::VolumeSink>(std::move(device), percent);
}

void GameSound::set_volumes(int music_percent, int effects_percent) {
    music_sink_->set_volume(music_percent);
    for (auto& sink : effect_sinks_) {
        sink->set_volume(effects_percent);
    }
}

// Starts a track of the stream archives; false leaves silence.
bool GameSound::start_music(audio::TrackId track, bool loop) {
    stop_music();
    if (files_ == nullptr) {
        return false;
    }
    const char* archive = audio::is_hd_track(track) ? "STREAMHD.LBX" : "STREAM.LBX";
    auto entry = files_->entry(archive, audio::track_entry(track));
    if (!entry) {
        OPENMOO2_LOG_DEBUG("audio", "music track {}: {}", track, entry.error());
        return false;
    }
    auto clip = audio::pcm_from_wav(*entry, std::format("{} {}", archive, audio::track_entry(track)));
    if (!clip) {
        OPENMOO2_LOG_WARN("audio", "music track {}: {}", track, clip.error());
        return false;
    }
    if (clip->bits != 8 || clip->data.empty()) {
        OPENMOO2_LOG_WARN("audio", "music track {}: {} bit samples are not supported", track, clip->bits);
        return false;
    }
    format_ = {clip->rate, clip->channels};
    if (!music_sink_->open(format_)) {
        return false;  // no sound device: the game goes on silently
    }
    samples_ = clip->data;
    loop_ = loop;
    fed_ = 0;
    clock_pos_ = 0.0;
    finished_ = false;
    active_ = true;
    OPENMOO2_LOG_DEBUG("audio", "music track {} starts, loop={}, {} Hz, {} channels", track, loop, format_.rate,
                       format_.channels);
    tick();  // fill the first chunk now
    return true;
}

void GameSound::stop_music() {
    if (active_) {
        OPENMOO2_LOG_DEBUG("audio", "music stops");
        music_sink_->close();
    }
    active_ = false;
    finished_ = false;
    samples_ = {};
}

bool GameSound::music_playing() const {
    return active_ && (loop_ || !finished_);
}

// Once per screen tick: feeds the device, or advances the silent clock.
void GameSound::tick() {
    if (!active_ || samples_.empty()) {
        return;
    }
    const std::size_t bps = static_cast<std::size_t>(format_.bytes_per_second());
    if (!music_sink_->is_clock()) {
        // Silent: nothing is queued, the position runs with the screen clock so that one-shot tracks end.
        clock_pos_ += static_cast<double>(bps) / ui::ScreenStack::kTicksPerSecond;
        if (clock_pos_ >= static_cast<double>(samples_.size())) {
            if (loop_) {
                clock_pos_ = 0.0;
            } else {
                finished_ = true;
            }
        }
        return;
    }
    const std::size_t lead = bps * (music_sink_->follows_at_once() ? kLeadSeconds : kShortLeadSeconds);
    while (fed_ < samples_.size() && music_sink_->queued_bytes() < lead) {
        const std::size_t frame = std::max<std::size_t>(format_.channels, 1);
        std::size_t n = std::min(samples_.size() - fed_, bps / 4);
        n -= n % frame;
        if (n == 0) {
            n = samples_.size() - fed_;
        }
        const std::size_t before = music_sink_->queued_bytes();
        music_sink_->queue(samples_.subspan(fed_, n));
        fed_ += n;
        if (fed_ >= samples_.size() && loop_) {
            fed_ = 0;  // seamless loop
        }
        if (music_sink_->queued_bytes() <= before) {
            break;  // the device takes nothing (closed or failing): try again next tick
        }
    }
    if (!loop_ && fed_ >= samples_.size() && music_sink_->queued_bytes() == 0) {
        finished_ = true;
    }
}

// Plays one effect on a free channel, else on the next in turn.
bool GameSound::play_effect(std::uint8_t entry, int pitch) {
    if (files_ == nullptr) {
        return false;
    }
    auto data = files_->entry("SOUND.LBX", entry);
    if (!data) {
        OPENMOO2_LOG_DEBUG("audio", "effect {}: {}", entry, data.error());
        return false;
    }
    auto clip = audio::pcm_from_wav(*data, std::format("SOUND {}", entry));
    if (!clip || clip->bits != 8) {
        OPENMOO2_LOG_WARN("audio", "effect {}: {}", entry, clip ? "not 8 bit samples" : clip.error());
        return false;
    }
    // A channel that has finished its last effect, else the next one in turn (its sound is cut).
    std::size_t pick = next_effect_;
    for (std::size_t i = 0; i < kEffectChannels; ++i) {
        const std::size_t c = (next_effect_ + i) % kEffectChannels;
        if (effect_sinks_[c]->queued_bytes() == 0) {
            pick = c;
            break;
        }
    }
    next_effect_ = (pick + 1) % kEffectChannels;
    audio::VolumeSink& sink = *effect_sinks_[pick];
    const auto rate = static_cast<std::uint32_t>(std::max(1, static_cast<int>(clip->rate) + pitch));
    if (!sink.open({rate, clip->channels})) {
        return false;
    }
    sink.queue(clip->data);
    playing_[pick] = {entry, clip->data, {rate, clip->channels}, ++effects_started_};
    OPENMOO2_LOG_TRACE("audio", "effect {} on channel {}, pitch {}", entry, pick, pitch);
    return true;
}

// The whole sound is queued when it starts, so fading replaces the part not played yet by a shorter, falling one.
void GameSound::fade_effect(std::uint8_t entry) {
    std::size_t pick = kEffectChannels;
    for (std::size_t c = 0; c < kEffectChannels; ++c) {
        if (playing_[c].entry == entry && effect_sinks_[c]->queued_bytes() != 0 &&
            (pick == kEffectChannels || playing_[c].number > playing_[pick].number)) {
            pick = c;
        }
    }
    if (pick == kEffectChannels) {
        return;
    }
    const Playing& p = playing_[pick];
    const std::size_t frame = std::max<std::size_t>(p.format.channels, 1);
    std::size_t left = std::min(effect_sinks_[pick]->queued_bytes(), p.samples.size());
    left -= left % frame;
    const std::span<const std::uint8_t> rest = p.samples.last(left);
    const auto fade = static_cast<std::size_t>(p.format.bytes_per_second() / kFadesPerSecond);
    std::vector<std::uint8_t> falling(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(std::min(left, fade)));
    for (std::size_t i = 0; i < falling.size(); ++i) {
        falling[i] = audio::scale_sample_u8(falling[i], static_cast<int>(100 - 100 * i / falling.size()));
    }
    effect_sinks_[pick]->close();
    if (effect_sinks_[pick]->open(p.format)) {
        effect_sinks_[pick]->queue(falling);
    }
    playing_[pick] = {};
}

bool GameSound::effect_playing(std::uint8_t entry) const {
    for (std::size_t c = 0; c < kEffectChannels; ++c) {
        if (playing_[c].entry == entry && effect_sinks_[c]->queued_bytes() != 0) {
            return true;
        }
    }
    return false;
}

// Cuts all effects.
void GameSound::stop_effects() {
    OPENMOO2_LOG_TRACE("audio", "effects stop");
    for (std::size_t c = 0; c < kEffectChannels; ++c) {
        effect_sinks_[c]->close();
        playing_[c] = {};
    }
}

}  // namespace openmoo2::app
