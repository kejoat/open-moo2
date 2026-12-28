// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "game_sound.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/audio/audio.hpp"
#include "openmoo2/audio/placed_sound.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/platform/audio_stream.hpp"
#include "openmoo2/platform/spatial_mixer.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {
namespace {
// The real sink is kept filled this far ahead: the music goes on while the program stands, for Windows does not come
// back from a window that is held at its title bar or its edge (#1274). A sink without a volume of its own gets less,
// or a change of the volume would come late.
constexpr std::size_t kLeadSeconds = 60;
constexpr std::size_t kShortLeadSeconds = 1;
constexpr std::uint64_t kCutsPerSecond = 100;
constexpr std::uint64_t kFadesPerSecond = 2;  // a fading effect takes ten ticks of the 18.2 Hz timer in the original
// The steps of the original's music at each pass of its sound routine, a tick of the 18.2 Hz timer (measured, #1674).
// Down they count on the sound card's scale of 0 to 127, up in percent (docs/re/game-audio.md "How the music fades").
// Its background and battle music goes down in steps of 1 while the game stands still and does nothing else, so those
// passes are short: the same step here.
constexpr int kMusicStep = 30;
constexpr int kStopStep = 25;                 // before a film
constexpr std::int64_t kUsualRate = 22050;    // of the original's sounds
constexpr audio::PcmFormat kTrial{22050, 1};  // to see whether a server answers
constexpr std::chrono::microseconds kPass{54'925};
constexpr int kFullLevel = 127;                          // the loudest on the card's scale
constexpr std::chrono::microseconds kFrontWay{250'000};  // to silence in the background, and back
constexpr std::chrono::microseconds kDefaultLook{1'000'000};
// The Remake's additions (#1877): both tracks of a crossfade together stay about as loud as one, by the quarters of a
// circle; before a film the old ones are gone as fast as the original's music.
constexpr std::chrono::microseconds kCrossfade{1'200'000};
constexpr std::chrono::microseconds kHurry{220'000};
constexpr double kDucked = 0.45;                         // the music's share while it stands back
constexpr std::chrono::microseconds kDuckDown{120'000};  // from full to there
constexpr std::chrono::microseconds kDuckUp{900'000};
constexpr std::chrono::microseconds kDuckMost{1'200'000};  // for one sound, however long
// Working out a clean sound takes time: the music's lead grows by so many quarters of a second at each pass.
constexpr int kCleanPieces = 1;
// A file is read from the disk while it plays: so many quarters of a second at each pass, until the lead is there.
constexpr int kOwnPieces = 8;
// One that is packed, in an archive, as FLAC or OGG, is unpacked and looked at first: so long at each pass, less than
// half of a picture's time at 60 a second.
constexpr std::chrono::microseconds kPrepareTime{6'000};
// The effects of files that stay in memory; the longest one has 6 MB.
constexpr std::size_t kMostOwnEffectBytes = std::size_t{32} << 20;
constexpr std::chrono::microseconds kScreenTick{1'000'000 / ui::ScreenStack::kTicksPerSecond};

// A volume in percent on the card's scale, and back as the original reads it, rounded down both times.
constexpr int level_of(int percent) {
    return std::clamp(percent, 0, 100) * kFullLevel / 100;
}
constexpr int percent_read(int level) {
    return level * 100 / kFullLevel;
}
// The percent that gives this level: what a sink is told.
constexpr int percent_for(int level) {
    return (level * 100 + kFullLevel - 1) / kFullLevel;
}

// The library lets a voice that is stopped fade over 64 of its 48,000 samples a second. What takes its place comes up
// in the same time: at full strength at once, both together would tick. One channel of floating point.
void come_up(std::span<std::uint8_t> sound, const audio::PcmFormat& format) {
    const std::size_t count = std::min<std::size_t>(format.rate / 750, sound.size() / sizeof(float));
    for (std::size_t n = 0; n < count; ++n) {
        float sample = 0.0F;
        std::memcpy(&sample, &sound[n * sizeof(float)], sizeof(float));
        sample *= static_cast<float>(n) / static_cast<float>(count);
        std::memcpy(&sound[n * sizeof(float)], &sample, sizeof(float));
    }
}

// Samples as the bytes a sink takes.
std::span<const std::uint8_t> bytes_of(const std::vector<float>& samples) {
    const auto bytes = std::as_bytes(std::span{samples});
    return {reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()};  // NOLINT(*-reinterpret-cast)
}
}  // namespace

// Only the servers of Linux come and go under a running program.
SoundSystem sound_of_player(bool silent, bool classic) {
    const std::size_t voices = classic ? kClassicVoices : kRemakeVoices;
    if (silent) {
        return {.stream = [] { return std::make_unique<audio::NullSink>(); }, .voices = voices};
    }
    SoundSystem system{.voices = voices};
    if (classic) {
        system.stream = [] { return std::make_unique<platform::AudioStream>(); };
    } else {
        const platform::SoundOutput output(platform::spatial_library_file(content::executable_dir()));
        system.stream = [output] { return output.stream(); };
        system.choose = [output](const std::string& name, bool at_once) {
            output.choose(name);
            if (at_once) {
                output.move();
            }
        };
        system.lost = [output] { return output.lost(); };
        system.listen = [output](std::optional<audio::Listening> how) { output.listen(how); };
        system.music = [output] { return output.music_stream(); };
        system.music_to_rear = [output](std::optional<audio::Listening> how) { output.music_to_rear(how); };
        system.look_at_speakers = [output] { output.look_at_speakers(); };
        system.room = [output](audio::Room room, float strength) { output.room(room, strength); };
        system.has_rooms = [output] { return output.has_rooms(); };
        system.front = [output](float share) { output.front(share); };
    }
#if defined(__linux__)
    system.drop = [] { platform::drop_sound_connection(); };
    system.ask = [trial = std::make_shared<platform::SoundTrial>()] { return trial->look(); };
    system.now = [] { return SoundWatch::Clock::now(); };
#endif
    return system;
}

namespace {
audio::Listening wish_of(Speakers speakers) noexcept {
    switch (speakers) {
        case Speakers::stereo:
            return audio::Listening::speakers;
        case Speakers::headphones:
            return audio::Listening::headphones;
        case Speakers::surround_51:
            return audio::Listening::surround_51;
        case Speakers::surround_71:
            return audio::Listening::surround_71;
        case Speakers::automatic:
            break;
    }
    return audio::Listening::by_device;
}
}  // namespace

std::optional<audio::Listening> listening_of(const ComfortSettings& in_use) noexcept {
    return in_use.sound_places ? std::optional{wish_of(in_use.speakers)} : std::nullopt;
}

float rooms_of(const ComfortSettings& in_use) noexcept {
    switch (in_use.room_sound) {
        case RoomSound::subtle:
            return 0.4F;
        case RoomSound::full:
            return 1.0F;
        case RoomSound::off:
            break;
    }
    return 0.0F;
}

std::optional<audio::Listening> rear_music_of(const ComfortSettings& in_use) noexcept {
    return in_use.music_rear ? std::optional{wish_of(in_use.speakers)} : std::nullopt;
}

audio::Volumes volumes_of(const ComfortSettings& in_use) noexcept {
    const audio::Volumes each{in_use.music_volume, in_use.effects_volume, in_use.clicks_volume, in_use.films_volume};
    return each.within(in_use.master_volume);
}

SoundFeatures features_of(const ComfortSettings& in_use) noexcept {
    return {.crossfade = in_use.music_crossfade, .ducking = in_use.music_ducking, .clean = in_use.clean_sound};
}

// Music and effects of the player's data: one channel of music and the voices of the effects.
GameSound::GameSound(content::DataFiles* files, bool silent, const audio::Volumes& volumes)
    : GameSound(files, sound_of_player(silent, true), volumes) {}

GameSound::GameSound(content::DataFiles* files, SoundSystem system, const audio::Volumes& volumes)
    : files_(files),
      system_(std::move(system)),
      music_sink_(make_music_sink(volumes.music)),
      volumes_(volumes),
      front_(kFrontWay) {
    const std::size_t voices = std::max<std::size_t>(system_.voices, 1);
    effect_sinks_.reserve(voices);
    while (effect_sinks_.size() < voices) {
        effect_sinks_.push_back(make_sink(volumes.effects));
    }
    playing_.resize(voices);
    left_.resize(voices + 1);
}

void GameSound::watch_film(audio::AudioSink* film) {
    film_ = film;
    if (film_ != nullptr) {
        static_cast<void>(film_->set_gain(heard(volumes_.films)));
    }
}

int GameSound::heard(int percent) const noexcept {
    return static_cast<int>(percent * front_.count() / kFrontWay.count());
}

// A device for one channel, or a silent one.
std::unique_ptr<audio::VolumeSink> GameSound::make_sink(int percent) const {
    return std::make_unique<audio::VolumeSink>(system_.stream(), percent);
}

std::unique_ptr<audio::VolumeSink> GameSound::make_music_sink(int percent) const {
    return system_.music ? std::make_unique<audio::VolumeSink>(system_.music(), percent) : make_sink(percent);
}

void GameSound::set_volumes(const audio::Volumes& volumes) {
    volumes_ = volumes;
    if (rising_) {
        pass_crossfade({});        // the same place on the way to another volume
    } else if (fade_step_ >= 0) {  // on the way down the old track goes on to silence
        const int wanted = level_of(volumes.music);
        level_ = fade_step_ > 0 ? std::min(level_, wanted) : wanted;
    } else if (system_.voices > kClassicVoices) {  // Remake: a lower volume is heard at once on the way down, too
        level_ = std::min(level_, level_of(volumes.music));
    }
    apply_volumes();
}

void GameSound::apply_volumes() {
    music_sink_->set_volume(music_level());
    for (const Leaving& track : leaving_) {
        track.sink->set_volume(heard(static_cast<int>(std::lround(volumes_.music * track.level() * duck_))));
    }
    for (std::size_t c = 0; c < effect_sinks_.size(); ++c) {
        effect_sinks_[c]->set_volume(heard(volumes_.of(audio::group_of_entry(playing_[c].entry))));
    }
    if (film_ != nullptr) {
        static_cast<void>(film_->set_gain(heard(volumes_.films)));
    }
}

void GameSound::listen(std::optional<audio::Listening> how) {
    if (how == listening_) {
        return;
    }
    listening_ = how;
    if (system_.listen && !dead_) {  // else with the new connection
        system_.listen(how);
    }
}

void GameSound::music_to_rear(std::optional<audio::Listening> how) {
    rear_ = how;
    if (system_.music_to_rear && !dead_) {  // else with the new connection
        system_.music_to_rear(how);
    }
}

void GameSound::set_rooms(float strength) {
    if (strength != rooms_) {
        rooms_ = strength;
        if (system_.room && !dead_) {  // else with the new connection
            system_.room(room_, rooms_);
        }
    }
}

void GameSound::enter_room(audio::Room room) {
    if (room != room_) {
        room_ = room;
        if (system_.room && rooms_ > 0.0F && !dead_) {
            system_.room(room_, rooms_);
        }
    }
}

void GameSound::look_at_speakers() {
    if (system_.look_at_speakers && !dead_) {
        system_.look_at_speakers();
    }
}

void GameSound::set_features(const SoundFeatures& features) {
    const bool other_sound = features.clean != features_.clean;
    features_ = features;
    if (other_sound && active_ && !own_) {
        const std::size_t place = heard_until();
        const bool plays = music_sink_->is_clock();
        cleaner_.reset();
        if (features_.clean) {
            cleaner_.emplace(format_);
        }
        if (dead_) {  // nothing is opened now: the new connection opens the stream for the other format
            music_sink_->close();
            go_on_from(place);
        } else if (plays && reopen_music(place)) {
            feed();
        } else {
            go_on_from(place);
        }
    }
}

bool GameSound::reopen_music(std::size_t place) {
    const bool opened = music_sink_->open(sent_format());
    go_on_from(place);
    return opened;
}

std::size_t GameSound::queued_of_track() const {
    const std::size_t queued = music_sink_->queued_bytes();
    if (!cleaner_ && !own_) {
        return queued;
    }
    const std::uint64_t frames = queued / sent_format().frame_bytes() * format_.rate / sent_format().rate;
    return static_cast<std::size_t>(frames) * track_frame();
}

bool GameSound::queue_track(std::size_t from, std::size_t count) {
    if (own_) {
        cleaned_.clear();
        if (!own_->read(from / track_frame(), count / track_frame(), own_gain_, cleaned_)) {
            return false;
        }
        music_sink_->queue(bytes_of(cleaned_));
        return true;
    }
    const std::span<const std::uint8_t> piece = samples_.subspan(from, count);
    if (!cleaner_) {
        music_sink_->queue(piece);
        return true;
    }
    cleaned_.clear();
    cleaner_->feed(piece, cleaned_);
    music_sink_->queue(bytes_of(cleaned_));
    return true;
}

const audio::OwnSounds::Entry* GameSound::own_entry(bool music, std::uint16_t number) const {
    return own_sounds_ && !failed_.contains({music, number}) ? own_sounds_->find(music, number) : nullptr;
}

void GameSound::set_own_sounds(std::shared_ptr<const audio::OwnSounds> sounds) {
    if (own_sounds_ && sounds && own_sounds_->same_files(*sounds)) {
        return;  // what is ready stays, and what has failed has not become better
    }
    own_sounds_ = std::move(sounds);
    failed_.clear();
    own_effects_.clear();
    preparing_.clear();
    to_prepare_.clear();
    if (own_sounds_) {
        for (const auto& [number, entry] : own_sounds_->effects) {
            if (entry.packed) {
                to_prepare_.push_back(static_cast<std::uint8_t>(number));
            }
        }
    }
    if (next_) {
        next_ = find_track(next_->id, next_->loop);
        return;  // the running track is on its way out
    }
    if (dead_) {
        own_changed_ = true;  // the running piece is looked at with the new connection
        return;
    }
    follow_own_files();
}

void GameSound::follow_own_files() {
    const auto* const entry = active_ ? own_entry(true, track_id_) : nullptr;
    if (active_ && (loop_ || !finished_) && fade_step_ >= 0 &&
        (entry == nullptr ? std::string{} : entry->mark) != own_mark_) {
        static_cast<void>(start_music(track_id_, loop_));
    }
}

void GameSound::own_track_failed() {
    OPENMOO2_LOG_WARN("audio", "music track {}: its file cannot be read any more; the game's own plays", track_id_);
    if (const auto* const entry = own_entry(true, track_id_);
        entry != nullptr && entry->packed && entry->is_damaged && own_ && own_->problem() != nullptr) {
        entry->is_damaged(*own_->problem());
    }
    failed_.insert({true, track_id_});
    if (fade_step_ < 0) {  // it was on its way out: what follows it comes now
        end_or_next(std::exchange(next_, std::nullopt));
        return;
    }
    end_or_next(original_track(track_id_, loop_));
}

void GameSound::end_or_next(std::optional<Track> next) {
    close_music();
    if (next && !open_track(*next)) {
        OPENMOO2_LOG_DEBUG("audio", "no sound device for music track {}: it waits for one", next->id);
    }
}

void GameSound::measure_track() {
    own_measured_ = true;
    if (!own_state_.empty() && own_->state() == audio::OwnSound::State::ready) {
        measured_files_[own_state_] = own_->measured();
    }
    if (const auto* const entry = own_entry(true, track_id_); entry != nullptr && entry->is_ready) {
        entry->is_ready(own_);
    }
    own_gain_ = audio::gain_for(own_->loudness(), own_loudness_);
    OPENMOO2_LOG_DEBUG("audio", "music track {}: a file takes its place, {:.0f} s, times {:.2f}", track_id_,
                       own_->shape().seconds(), own_gain_);
}

// The running piece first, then the effects, so that they are there when they are needed.
void GameSound::prepare_own() {
    if (next_ && next_->own && next_->own->state() == audio::OwnSound::State::more) {
        static_cast<void>(next_->own->prepare(kPrepareTime));  // while the piece before it goes down
        return;
    }
    if (track_waits()) {
        if (own_->prepare(kPrepareTime) == audio::OwnSound::State::damaged) {
            own_track_failed();
        }
        return;
    }
    if (!to_prepare_.empty()) {
        const std::uint8_t entry = to_prepare_.back();
        if (make_own_effect(entry, kPrepareTime) != nullptr || !preparing_.contains(entry)) {
            std::erase(to_prepare_, entry);
        }
        std::size_t bytes = 0;
        for (const auto& [other, effect] : own_effects_) {
            bytes += effect.samples->size() * sizeof(float);
        }
        if (bytes > kMostOwnEffectBytes / 2) {
            to_prepare_.clear();  // the others when they are first played
        }
    }
}

double GameSound::Leaving::level() const noexcept {
    const double way = std::clamp(static_cast<double>(passed.count()) / static_cast<double>(length.count()), 0.0, 1.0);
    return way >= 1.0 ? 0.0 : share * std::cos(way * std::numbers::pi / 2.0);
}

// The running track goes on in a queue of its own; the next one gets another sink.
void GameSound::let_leave() {
    const int whole = level_of(volumes_.music);
    const double share = whole > 0 ? static_cast<double>(level_) / whole : 0.0;
    leaving_.push_back({.sink = std::move(music_sink_), .share = share, .passed = {}, .length = kCrossfade});
    if (spare_.empty()) {
        music_sink_ = make_music_sink(0);
    } else {
        music_sink_ = std::move(spare_.back());
        spare_.pop_back();
    }
    active_ = false;
    finished_ = false;
    samples_ = {};
    own_.reset();
    own_mark_.clear();
    level_ = 0;
    fade_step_ = 0;
    rising_.reset();
}

void GameSound::hurry_leaving() {
    for (Leaving& track : leaving_) {
        if (track.length - track.passed > kHurry) {
            track.share = track.level();
            track.passed = {};
            track.length = kHurry;
        }
    }
}

void GameSound::close_leaving() {
    for (Leaving& track : leaving_) {
        track.sink->close();
        spare_.push_back(std::move(track.sink));
    }
    leaving_.clear();
}

// Both ways of a crossfade.
void GameSound::pass_crossfade(std::chrono::microseconds time) {
    if (rising_ && !track_waits()) {
        *rising_ += time;
        const double way = static_cast<double>(rising_->count()) / static_cast<double>(kCrossfade.count());
        if (way >= 1.0) {
            rising_.reset();
            level_ = level_of(volumes_.music);
        } else {
            level_ = static_cast<int>(std::lround(level_of(volumes_.music) * std::sin(way * std::numbers::pi / 2.0)));
        }
    }
    for (Leaving& track : leaving_) {
        track.passed += time;
    }
    const auto gone = std::ranges::partition(leaving_, [](const Leaving& t) { return t.passed < t.length; });
    for (Leaving& track : gone) {
        track.sink->close();
        spare_.push_back(std::move(track.sink));
    }
    leaving_.erase(gone.begin(), gone.end());
}

// The music goes back quickly and comes again slowly.
void GameSound::pass_ducking(std::chrono::microseconds time) {
    const auto part = [&](std::chrono::microseconds way) {
        return (1.0 - kDucked) * static_cast<double>(time.count()) / static_cast<double>(way.count());
    };
    if (back_for_.count() > 0) {
        back_for_ = std::max(back_for_ - time, std::chrono::microseconds{0});
        duck_ = std::max(kDucked, duck_ - part(kDuckDown));
    } else {
        duck_ = std::min(1.0, duck_ + part(kDuckUp));
    }
}

bool GameSound::nearly_over() const {
    if (loop_ || !active_ || rising_) {
        return false;
    }
    if (track_size() == 0) {
        return false;  // a file that is still looked at
    }
    const std::size_t left = music_sink_->is_clock() ? track_size() - fed_ + queued_of_track()
                                                     : track_size() - std::min(track_size(), heard_until());
    return left < std::uint64_t{track_second()} * static_cast<std::uint64_t>(kCrossfade.count()) / 1'000'000;
}

void GameSound::set_away(bool away) {
    if (away != away_) {
        OPENMOO2_LOG_INFO("audio", "{}", away ? "the game is in the background: silent" : "the game is in front again");
        away_ = away;
    }
}

// The file that takes the place of a track, else the track of the stream archives.
std::optional<GameSound::Track> GameSound::find_track(audio::TrackId track, bool loop) const {
    std::optional<Track> original = original_track(track, loop);
    const auto* const entry = own_entry(true, track);
    audio::OwnSounds::Opened opened = entry == nullptr ? audio::OwnSounds::Opened{} : entry->open();
    const std::shared_ptr<const audio::OwnSound> own = std::move(opened.sound);
    if (!own) {  // the same file is tried again with the next start of the track
        return original;
    }
    if (const auto known = measured_files_.find(opened.state); known != measured_files_.end()) {
        own->take_measured(known->second);
    }
    const auto [wanted, first] = track_loudness_.try_emplace(track, 0.0);
    if (first && original) {
        wanted->second = audio::loudness_u8(original->samples, original->format.channels, original->format.rate);
    }
    return Track{.id = track,
                 .format = {own->shape().rate, own->shape().channels, audio::SampleKind::f32},
                 .loop = loop,
                 .own = own,
                 .mark = entry->mark,
                 .state = std::move(opened.state),
                 .loudness = wanted->second};
}

std::optional<GameSound::Track> GameSound::original_track(audio::TrackId track, bool loop) const {
    if (files_ == nullptr) {
        return std::nullopt;
    }
    const char* archive = audio::is_hd_track(track) ? "STREAMHD.LBX" : "STREAM.LBX";
    auto entry = files_->entry(archive, audio::track_entry(track));
    if (!entry) {
        OPENMOO2_LOG_DEBUG("audio", "music track {}: {}", track, entry.error());
        return std::nullopt;
    }
    auto clip = audio::pcm_from_wav(*entry, std::format("{} {}", archive, audio::track_entry(track)));
    if (!clip) {
        OPENMOO2_LOG_WARN("audio", "music track {}: {}", track, clip.error());
        return std::nullopt;
    }
    if (clip->bits != 8 || clip->data.empty()) {
        OPENMOO2_LOG_WARN("audio", "music track {}: {} bit samples are not supported", track, clip->bits);
        return std::nullopt;
    }
    return Track{.id = track, .samples = clip->data, .format = {clip->rate, clip->channels}, .loop = loop};
}

// Starts a track, after the running one has gone down; false leaves silence.
bool GameSound::start_music(audio::TrackId track, bool loop) {
    if (dead_) {  // no fade: the new connection would play the old track on
        next_.reset();
        close_music();
        close_leaving();
        return false;
    }
    const auto found = find_track(track, loop);
    if (!found) {
        stop_music();
        return false;
    }
    if (active_ && !(finished_ && !loop_) && level_ > 0) {
        if (features_.crossfade) {
            next_.reset();
            let_leave();
            if (!open_track(*found)) {
                return false;
            }
            fade_step_ = 0;
            rising_ = std::chrono::microseconds{0};
            return true;
        }
        OPENMOO2_LOG_DEBUG("audio", "music track {} waits until the one before has gone down", track);
        next_ = *found;
        fade_step_ = -kMusicStep;
        return true;
    }
    close_music();
    return open_track(*found);
}

bool GameSound::open_track(const Track& track) {
    if (dead_) {
        return false;
    }
    level_ = 0;
    music_sink_->set_volume(music_level());
    track_id_ = track.id;
    own_ = track.own;
    own_mark_ = track.mark;
    own_state_ = track.state;
    own_loudness_ = track.loudness;
    own_measured_ = false;
    if (own_) {
        own_->go_to(0);  // it may have been played before
    }
    format_ = track.format;
    cleaner_.reset();
    cleaned_all_ = false;
    if (features_.clean && !own_) {
        cleaner_.emplace(format_);
    }
    if (!music_sink_->open(sent_format())) {
        // No sound device: the game goes on silently. A server of Linux that starts late says nothing, so it is asked
        // for as for one that has gone (look_after_connection).
        refused_ = system_.drop != nullptr;
        return false;
    }
    refused_ = false;
    samples_ = track.samples;
    loop_ = track.loop;
    fed_ = 0;
    clock_pos_ = 0.0;
    finished_ = false;
    active_ = true;
    fade_step_ = kMusicStep;
    rising_.reset();
    fade_clock_ = {};
    OPENMOO2_LOG_DEBUG("audio", "music track {} starts, loop={}, {} Hz, {} channels", track.id, loop_, format_.rate,
                       format_.channels);
    if (track_waits()) {
        prepare_own();  // a small one is there at once
    }
    feed();  // fill the first chunk now
    return true;
}

// The music goes down and ends; at once when nobody hears it.
void GameSound::stop_music() {
    next_.reset();
    hurry_leaving();
    if (active_ && level_ > 0 && volumes_.music > 0) {
        fade_step_ = -kStopStep;
        rising_.reset();
        return;
    }
    close_music();
}

void GameSound::close_music() {
    if (active_) {
        OPENMOO2_LOG_DEBUG("audio", "music stops");
        music_sink_->close();
    }
    active_ = false;
    refused_ = false;  // no music is wanted any more
    finished_ = false;
    samples_ = {};
    own_.reset();
    own_mark_.clear();
    level_ = 0;
    fade_step_ = 0;
    rising_.reset();
}

bool GameSound::music_playing() const {
    if (features_.crossfade && nearly_over()) {
        return false;  // the next one can begin, this one goes on below it
    }
    return next_ || (active_ && fade_step_ >= 0 && (loop_ || !finished_));
}

void GameSound::fade_music(std::chrono::microseconds passed) {
    fade_clock_ += passed;
    while (fade_step_ != 0 && fade_clock_ >= kPass) {
        fade_clock_ -= kPass;
        const int wanted = level_of(volumes_.music);
        level_ = fade_step_ > 0 ? std::min(level_of(percent_read(level_) + fade_step_), wanted)
                                : std::max(level_ + fade_step_, 0);
        if (fade_step_ > 0 && level_ == wanted) {
            fade_step_ = 0;
        } else if (fade_step_ < 0 && level_ == 0) {
            const std::optional<Track> next = std::exchange(next_, std::nullopt);
            close_music();
            if (next && !open_track(*next)) {
                OPENMOO2_LOG_DEBUG("audio", "no sound device for music track {}: it waits for one", next->id);
            }
            return;
        }
        music_sink_->set_volume(music_level());
    }
}

int GameSound::music_level() const noexcept {
    return active_ ? heard(static_cast<int>(std::lround(percent_for(level_) * duck_))) : 0;
}

void GameSound::tick() {
    std::chrono::microseconds passed = kScreenTick;
    if (hears_device()) {
        const auto now = system_.now ? system_.now() : std::chrono::steady_clock::now();
        const auto before = std::exchange(last_tick_, now);
        passed = before ? std::chrono::duration_cast<std::chrono::microseconds>(now - *before) : kScreenTick;
    } else {
        last_tick_.reset();
    }
    pass(passed);
}

// Whether a device takes sound, so that fades have to go by real time. During a film or with the music off that is not
// the music's stream; in Classic only the music fades.
bool GameSound::hears_device() const {
    if (music_sink_->is_clock()) {
        return true;
    }
    if (system_.voices <= kClassicVoices) {
        return false;
    }
    return (film_ != nullptr && film_->is_clock()) ||
           std::ranges::any_of(effect_sinks_, [](const auto& sink) { return sink->is_clock(); }) ||
           std::ranges::any_of(leaving_, [](const Leaving& track) { return track.sink->is_clock(); });
}

// The connection, a fade, and the running track.
void GameSound::pass(std::chrono::microseconds time) {
    if (system_.drop) {
        look_after_connection();
        // SDL does not say reliably on Linux that another device is the default (SoundOutput::move).
        since_look_ += time;
        if (since_look_ >= kDefaultLook && !dead_) {
            since_look_ = {};
            go_to_device();
        }
    }
    if (front_ != (away_ ? std::chrono::microseconds{0} : kFrontWay)) {
        front_ = std::clamp(front_ + (away_ ? -time : time), std::chrono::microseconds{0}, kFrontWay);
        apply_volumes();
        if (system_.front) {
            system_.front(static_cast<float>(front_.count()) / static_cast<float>(kFrontWay.count()));
        }
    }
    if (rising_ || !leaving_.empty() || back_for_.count() > 0 || duck_ < 1.0) {
        pass_crossfade(time);
        pass_ducking(time);
        apply_volumes();
    }
    prepare_own();
    if (active_ && fade_step_ != 0 && !(fade_step_ > 0 && track_waits())) {
        fade_music(time);
    } else {
        fade_clock_ = {};  // the next fade begins with a whole step
    }
    feed();
    left_.back() = active_ ? music_sink_->queued_bytes() : 0;
}

// Sound that waits and does not get less has nobody who plays it.
void GameSound::look_after_connection() {
    bool waits = false;
    bool moves = false;
    const auto look = [&](const audio::AudioSink& sink, std::size_t& left) {
        const std::size_t now = sink.queued_bytes();
        waits = waits || now != 0;
        moves = moves || now < left;
        left = now;
    };
    for (std::size_t c = 0; c < effect_sinks_.size(); ++c) {
        look(*effect_sinks_[c], left_[c]);
    }
    if (active_) {
        look(*music_sink_, left_.back());
    }
    if (film_ != nullptr && film_->queued_bytes() != 0 && !film_lost_device_) {
        return;
    }
    waits = waits || refused_;  // music that found no device
    if (!asking_ && watch_.look(system_.now(), waits, moves)) {
        if (!dead_) {
            no_device_ = refused_;
        }
        dead_ = asking_ = true;
        OPENMOO2_LOG_INFO("audio", "the sound goes nowhere: asking the sound server");
    }
    if (!asking_) {
        return;
    }
    const platform::SoundAnswer answer = system_.ask();
    asking_ = answer == platform::SoundAnswer::waiting;
    if (answer == platform::SoundAnswer::yes) {
        reconnect();
    } else if (answer == platform::SoundAnswer::no) {
        watch_.no_answer(no_device_);
    }
}

// The byte of the track that is heard now.
std::size_t GameSound::heard_until() const {
    if (!music_sink_->is_clock()) {
        return static_cast<std::size_t>(clock_pos_);
    }
    const std::size_t queued = queued_of_track();
    if (loop_ && track_size() != 0) {
        return (fed_ + track_size() - queued % track_size()) % track_size();
    }
    return fed_ - std::min(fed_, queued);
}

void GameSound::go_on_from(std::size_t place) {
    fed_ = place - place % std::max<std::size_t>(track_frame(), 1);
    if (cleaner_) {
        cleaner_.emplace(format_);
    }
    if (own_) {
        own_->go_to(fed_ / track_frame());
    }
    cleaned_all_ = false;
    clock_pos_ = static_cast<double>(fed_);
}

// Ends the connection and begins a new one, after the server has answered. Without a device it is tried again: the
// system can name its default device a moment after the device itself.
void GameSound::reconnect() {
    const std::size_t place = active_ ? heard_until() : 0;
    const bool film_waits = std::exchange(film_lost_device_, false);
    OPENMOO2_LOG_INFO("audio", "the sound server answers: a new connection");
    system_.drop();
    if (system_.listen) {
        system_.listen(listening_);
    }
    if (system_.music_to_rear) {
        system_.music_to_rear(rear_);
    }
    if (system_.room) {
        system_.room(room_, rooms_);
    }
    close_leaving();
    std::ranges::fill(playing_, Playing{});
    std::ranges::fill(left_, std::size_t{0});
    const bool opened = music_sink_->open(active_ ? sent_format() : kTrial);
    if (active_) {
        go_on_from(place);
    }
    if (!opened) {
        film_lost_device_ = film_waits;
        watch_.no_answer(no_device_);
        return;
    }
    dead_ = false;
    refused_ = false;
    watch_.connected();
    if (!active_) {
        music_sink_->close();
    }
    reconnected_ = !active_ || film_waits;
    if (std::exchange(own_changed_, false)) {
        follow_own_files();
    }
}

bool GameSound::choose_device(const std::string& name) {
    if (name == device_) {
        return false;
    }
    device_ = name;
    go_to_device();
    if (system_.choose) {
        revive_music();
    }
    return true;
}

void take_sound_settings(GameSound& sound, audio::GameAudio& music, const ComfortSettings& in_use) {
    sound.set_volumes(volumes_of(in_use));
    sound.set_features(features_of(in_use));
    sound.listen(listening_of(in_use));
    sound.music_to_rear(rear_music_of(in_use));
    sound.set_rooms(rooms_of(in_use));
    const bool other_device = sound.choose_device(in_use.sound_device);
    music.set_volumes(volumes_of(in_use));
    music.set_all_tracks(in_use.music_choice == MusicChoice::all);
    music.set_places(in_use.sound_places);
    music.set_stand_ins(sound.remake());
    music.set_rooms(in_use.room_sound != RoomSound::off);
    if (other_device) {
        music.device_came();
    }
}

void GameSound::go_to_device() {
    if (!system_.choose) {
        return;
    }
    // While the connection is dead nothing is opened: the new one takes the chosen device.
    const std::size_t place = active_ ? heard_until() : 0;
    const bool played = music_sink_->is_clock();
    system_.choose(device_, !dead_);
    if (active_ && played && !music_sink_->is_clock()) {
        go_on_from(place);  // no device: the time of the track goes on in silence
    }
}

void GameSound::revive_music() {
    if (!active_ || dead_ || music_sink_->is_clock()) {
        return;
    }
    if (reopen_music(heard_until())) {
        feed();
    }
}

void GameSound::device_came() {
    if (dead_ && !asking_) {
        watch_.device_gone();  // the next try soon
    }
    go_to_device();
    if (system_.choose) {
        revive_music();
    }
}

void GameSound::device_gone() {
    if (!system_.drop) {  // else the connection is made anew a moment later, on the device that counts then
        go_to_device();
    }
    // SDL moves only what plays on the default device by itself.
    film_lost_device_ = film_lost_device_ || (system_.drop && system_.lost && system_.lost());
    if (system_.drop && !asking_) {
        watch_.device_gone();
    }
}

// Feeds the device, or advances the silent clock.
void GameSound::feed() {
    if (!active_ || track_waits()) {
        return;
    }
    if (own_ && music_sink_->is_clock() && own_->state() == audio::OwnSound::State::damaged) {
        own_track_failed();  // it came out while the piece before it went down
        return;
    }
    if (track_size() == 0) {  // silent, and nobody looks how long a packed file is
        finished_ = !loop_;
        return;
    }
    const std::size_t bps = track_second();
    if (!music_sink_->is_clock()) {
        // Silent: nothing is queued, the position runs with the screen clock so that one-shot tracks end.
        clock_pos_ += static_cast<double>(bps) / ui::ScreenStack::kTicksPerSecond;
        if (clock_pos_ >= static_cast<double>(track_size())) {
            if (loop_) {
                clock_pos_ = 0.0;
            } else {
                finished_ = true;
            }
        }
        return;
    }
    if (own_ && !own_measured_) {
        measure_track();
    }
    const std::size_t lead = bps * (music_sink_->follows_at_once() ? kLeadSeconds : kShortLeadSeconds);
    int pieces = 0;
    while (fed_ < track_size() && queued_of_track() < lead) {
        if ((cleaner_ || own_) && ++pieces > (own_ ? kOwnPieces : kCleanPieces) && queued_of_track() >= bps) {
            break;
        }
        std::size_t n = std::min(track_size() - fed_, bps / 4);
        n -= n % track_frame();
        if (n == 0) {
            n = track_size() - fed_;
        }
        const std::size_t before = music_sink_->queued_bytes();
        if (!queue_track(fed_, n)) {
            own_track_failed();
            return;
        }
        fed_ += n;
        if (fed_ >= track_size() && loop_) {
            fed_ = 0;  // seamless loop
        }
        if (music_sink_->queued_bytes() <= before) {
            break;  // the device takes nothing (closed or failing): try again next tick
        }
    }
    if (cleaner_ && !loop_ && fed_ >= track_size() && !cleaned_all_) {
        cleaned_all_ = true;
        cleaned_.clear();
        cleaner_->finish(cleaned_);
        music_sink_->queue(bytes_of(cleaned_));
    }
    if (!loop_ && fed_ >= track_size() && music_sink_->queued_bytes() == 0) {
        finished_ = true;
    }
}

// A voice that has finished its last effect. Without one the original takes the next in turn; with many voices it is
// the one that has sounded longest. Its sound is cut.
std::size_t GameSound::voice_for_next() const {
    for (std::size_t i = 0; i < effect_sinks_.size(); ++i) {
        const std::size_t c = (next_effect_ + i) % effect_sinks_.size();
        if (effect_sinks_[c]->queued_bytes() == 0) {
            return c;
        }
    }
    if (effect_sinks_.size() <= kClassicVoices) {
        return next_effect_;
    }
    const auto oldest = std::ranges::min_element(playing_, {}, &Playing::number);
    return static_cast<std::size_t>(oldest - playing_.begin());
}

std::pair<std::span<const std::uint8_t>, audio::PcmFormat> GameSound::original_effect(std::uint8_t entry,
                                                                                      std::string& fault) const {
    const auto data = files_->entry("SOUND.LBX", entry);
    if (!data) {
        fault = data.error();
        return {};
    }
    const auto clip = audio::pcm_from_wav(*data, std::format("SOUND {}", entry));
    if (!clip || clip->bits != 8) {
        fault = clip ? "not 8 bit samples" : clip.error();
        return {};
    }
    return {clip->data, {clip->rate, clip->channels}};
}

// The file that takes the place of an effect, as loud as that; read once. Null = there is none that can be played now.
const GameSound::OwnEffect* GameSound::own_effect(std::uint8_t entry) {
    if (own_entry(false, entry) == nullptr) {
        return nullptr;
    }
    if (const auto known = own_effects_.find(entry); known != own_effects_.end()) {
        return &known->second;
    }
    const OwnEffect* const made = make_own_effect(entry, kPrepareTime);
    if (made == nullptr && preparing_.contains(entry)) {  // the game's own this time; it is the next one to be made
        std::erase(to_prepare_, entry);
        to_prepare_.push_back(entry);
    }
    return made;
}

const GameSound::OwnEffect* GameSound::make_own_effect(std::uint8_t entry, std::chrono::microseconds time) {
    const auto* const file = own_entry(false, entry);
    if (file == nullptr) {
        return nullptr;
    }
    std::shared_ptr<const audio::OwnSound> own;
    if (const auto begun = preparing_.find(entry); begun != preparing_.end()) {
        own = begun->second;
    } else {
        const audio::OwnSounds::Opened opened = file->open();
        own = opened.sound;
        if (!own) {
            if (!opened.held) {
                failed_.insert({false, entry});
            }
            return nullptr;
        }
    }
    // A file that lies there as it is, is measured in a moment: the first click is its own already.
    constexpr std::chrono::milliseconds kAtOnce{100};
    const audio::OwnSound::State state = own->prepare(file->packed ? time : kAtOnce);
    if (state == audio::OwnSound::State::more) {
        preparing_[entry] = std::move(own);
        return nullptr;
    }
    preparing_.erase(entry);
    if (own->problem() != nullptr && file->packed && file->is_damaged) {
        file->is_damaged(*own->problem());
    }
    std::string fault;
    const auto [original, format] = original_effect(entry, fault);
    const float gain =
        audio::gain_for(own->loudness(), audio::loudness_u8(original, format.channels, std::max(format.rate, 1U)));
    auto samples = std::make_shared<std::vector<float>>();
    if (state == audio::OwnSound::State::damaged ||
        !own->read(0, static_cast<std::size_t>(own->shape().frames()), gain, *samples)) {
        failed_.insert({false, entry});
        return nullptr;
    }
    std::size_t kept = samples->size();
    for (const auto& [other, effect] : own_effects_) {
        kept += effect.samples->size();
    }
    if (kept * sizeof(float) > kMostOwnEffectBytes) {
        own_effects_.clear();  // what sounds now holds its samples itself
    }
    return &(own_effects_[entry] = {.samples = std::move(samples),
                                    .format = {own->shape().rate, own->shape().channels, audio::SampleKind::f32}});
}

// Plays one effect.
bool GameSound::play(std::uint8_t entry, int pitch, const audio::EffectPlace* place) {
    if (files_ == nullptr || dead_) {
        return false;
    }
    std::string fault;
    auto [samples, format] = original_effect(entry, fault);
    const OwnEffect* const own = own_effect(entry);
    if (own == nullptr && format.rate == 0) {
        OPENMOO2_LOG_DEBUG("audio", "effect {}: {}", entry, fault);
        return false;
    }
    // As much faster or slower as the original's sound would be.
    const std::int64_t old_rate = format.rate == 0 ? kUsualRate : format.rate;
    const auto pitched = [&](std::int64_t rate) {
        return static_cast<std::uint32_t>(std::max<std::int64_t>(1, rate * (old_rate + pitch) / old_rate));
    };
    const std::size_t pick = voice_for_next();
    next_effect_ = (pick + 1) % effect_sinks_.size();
    audio::VolumeSink& sink = *effect_sinks_[pick];
    sink.set_volume(heard(volumes_.of(audio::group_of_entry(entry))));
    std::shared_ptr<const std::vector<float>> held;
    if (own != nullptr) {
        held = own->samples;
        samples = bytes_of(*held);
        format = own->format;
        format.rate = pitched(format.rate);
    } else {
        format.rate = pitched(format.rate);
        if (features_.clean) {
            std::vector<float>& clean = clean_effects_[{entry, format.rate}];
            if (clean.empty()) {
                clean = audio::clean_sound(samples, format);
            }
            samples = bytes_of(clean);
            format = {audio::CleanSound::kRate, format.channels, audio::SampleKind::f32};
        }
    }
    Playing sound{.entry = entry, .samples = samples, .format = format};
    sink.echo(rooms_ > 0.0F && audio::echoes(room_, audio::group_of_entry(entry)));
    if (place != nullptr) {
        audio::EffectPlace from = *place;
        from.blast = audio::is_blast(entry);
        const auto make = [&sound](const std::vector<float>& of, std::uint32_t channels) {
            const std::span<const std::uint8_t> bytes = bytes_of(of);
            sound.made.assign(bytes.begin(), bytes.end());
            sound.samples = sound.made;
            sound.format = {sound.format.rate, channels, audio::SampleKind::f32};
        };
        // The library makes the sides, or we do when there is none.
        if (sink.open_at({format.rate, 1, audio::SampleKind::f32}, from)) {
            sound.place = from;
            make(audio::point_sound(samples, format), 1);
        } else {
            make(audio::placed_sound(samples, format, audio::gains_at(from)), 2);
        }
    }
    if (!sound.place && !sink.open(sound.format)) {
        return false;
    }
    sink.queue(sound.samples);
    sound.own = std::move(held);
    sound.number = ++effects_started_;
    playing_[pick] = std::move(sound);
    left_[pick] = sink.queued_bytes();
    if (features_.ducking && audio::music_steps_back_for(entry)) {
        const std::uint64_t sounds = 1'000'000 * playing_[pick].samples.size() /
                                     std::max<std::uint64_t>(1, playing_[pick].format.bytes_per_second());
        back_for_ = std::max(back_for_, std::min(kDuckMost, std::chrono::microseconds{sounds}));
    }
    OPENMOO2_LOG_TRACE("audio", "effect {} on channel {}, pitch {}", entry, pick, pitch);
    return true;
}

// The whole sound is queued when it starts, so fading replaces the part not played yet by a shorter, falling one.
void GameSound::fade_effect(std::uint8_t entry) {
    std::size_t pick = effect_sinks_.size();
    for (std::size_t c = 0; c < effect_sinks_.size(); ++c) {
        if (playing_[c].entry == entry && effect_sinks_[c]->queued_bytes() != 0 &&
            (pick == effect_sinks_.size() || playing_[c].number > playing_[pick].number)) {
            pick = c;
        }
    }
    if (pick == effect_sinks_.size() || dead_) {
        return;
    }
    let_fall(pick, kFadesPerSecond);
}

// Again from its place, if it has one.
bool GameSound::open_voice(audio::AudioSink& sink, const Playing& sound) {
    return (sound.place && sink.open_at(sound.format, *sound.place)) || sink.open(sound.format);
}

// The part of the sound that nobody has heard yet gives way to a shorter, falling one.
void GameSound::let_fall(std::size_t voice, std::uint64_t a_second) {
    const Playing& p = playing_[voice];
    const std::size_t frame = std::max<std::size_t>(p.format.frame_bytes(), 1);
    std::size_t left = std::min(effect_sinks_[voice]->queued_bytes(), p.samples.size());
    left -= left % frame;
    const std::span<const std::uint8_t> rest = p.samples.last(left);
    auto fade = static_cast<std::size_t>(p.format.bytes_per_second() / a_second);
    fade -= fade % frame;
    std::vector<std::uint8_t> falling(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(std::min(left, fade)));
    audio::fall_to_silence(falling, p.format);
    if (p.place) {
        come_up(falling, p.format);
    }
    Playing end_of{};
    end_of.format = p.format;
    end_of.place = p.place;
    effect_sinks_[voice]->close();
    if (open_voice(*effect_sinks_[voice], end_of)) {
        effect_sinks_[voice]->queue(falling);
    }
    // Without an entry: nobody asks for it by name any more, but it may have to end sooner still.
    end_of.made = std::move(falling);
    end_of.samples = end_of.made;
    playing_[voice] = std::move(end_of);
    left_[voice] = effect_sinks_[voice]->queued_bytes();
}

bool GameSound::effect_playing(std::uint8_t entry) const {
    if (dead_) {
        return false;  // nobody hears it, and it would never end
    }
    for (std::size_t c = 0; c < effect_sinks_.size(); ++c) {
        if (playing_[c].entry == entry && effect_sinks_[c]->queued_bytes() != 0) {
            return true;
        }
    }
    return false;
}

// Cuts all effects; in the Remake within a hundredth of a second, which makes no crack.
void GameSound::stop_effects() {
    OPENMOO2_LOG_TRACE("audio", "effects stop");
    for (std::size_t c = 0; c < effect_sinks_.size(); ++c) {
        if (effect_sinks_.size() > kClassicVoices && !dead_ && effect_sinks_[c]->queued_bytes() != 0) {
            let_fall(c, kCutsPerSecond);
            continue;
        }
        effect_sinks_[c]->close();
        playing_[c] = {};
        left_[c] = 0;
    }
}

}  // namespace openmoo2::app
