// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The app's AudioBackend (#206): reads the music tracks and sound effects of the player's own STREAM / STREAMHD /
// SOUND archives and feeds them to the platform sinks (or to silent sinks for --mute and headless runs). Never writes
// any audio; a missing archive or entry only makes that sound unavailable. In the Remake files of mods and of the
// player can take the place of a sound (#1883): they are read here, in the program's own thread, never in that of the
// sound.
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/audio/clean_sound.hpp"
#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/audio/own_sound.hpp"
#include "openmoo2/audio/placed_sound.hpp"
#include "openmoo2/audio/room.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/audio/volume_sink.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/platform/sound_trial.hpp"
#include "sound_watch.hpp"

namespace openmoo2::app {

// The volumes of the settings in use (effective_comfort_settings), as they are heard.
[[nodiscard]] audio::Volumes volumes_of(const ComfortSettings& in_use) noexcept;

// What the player can add to the music in the Remake; all off = as in the original.
struct SoundFeatures {
    bool crossfade = false;  // the tracks overlap when the music changes (#1877)
    bool ducking = false;    // the music steps back for important effects (#1877)
    bool clean = false;      // the 8 bit sounds worked out anew, with less hiss (#1881)
    friend bool operator==(const SoundFeatures&, const SoundFeatures&) = default;
};
[[nodiscard]] SoundFeatures features_of(const ComfortSettings& in_use) noexcept;

// How the player hears the places of sounds; none = there are no places.
[[nodiscard]] std::optional<audio::Listening> listening_of(const ComfortSettings& in_use) noexcept;
// The speakers among which music may also come from behind; none = the player does not want it.
[[nodiscard]] std::optional<audio::Listening> rear_music_of(const ComfortSettings& in_use) noexcept;

// How strong the echo of the rooms is.
[[nodiscard]] float rooms_of(const ComfortSettings& in_use) noexcept;

// So many effects sound at once: as in the original, and in the Remake (#1876).
inline constexpr std::size_t kClassicVoices = 4;
inline constexpr std::size_t kRemakeVoices = 32;

// Where the sound goes, and what differs between the two modes. Without `drop` nobody watches whether the connection
// lives. Another way to play sound is another one of these (docs/design/sound.md).
struct SoundSystem {
    std::function<std::unique_ptr<audio::AudioSink>()> stream{};  // a device for one channel
    std::function<void()> drop{};                                 // ends the connection to the server
    std::function<platform::SoundAnswer()> ask{};                 // whether a server answers; never waits
    std::function<SoundWatch::Clock::time_point()> now{};
    std::size_t voices = kClassicVoices;
    // Whether what plays stands on a chosen device that has gone; asks nobody who could hang.
    std::function<bool()> lost{};
    // The device by its name; `at_once`: also what plays goes there. Unset in Classic: always the system's default.
    std::function<void(const std::string& name, bool at_once)> choose{};
    // Sounds with a place come from the library from now on (#1878), for this way to listen. Unset in Classic and where
    // nothing is played: the library is never loaded there.
    std::function<void(std::optional<audio::Listening>)> listen{};
    // More than two speakers (#1879), the Remake's as well: a device for the music, unset = `stream`; whether it also
    // comes from behind; and a look at how many speakers there are, after a device has changed.
    std::function<std::unique_ptr<audio::AudioSink>()> music{};
    std::function<void(std::optional<audio::Listening>)> music_to_rear{};
    std::function<void()> look_at_speakers{};
    // The echo of rooms (#1880), the Remake's as well: this room from now on, from 0 = no echo to 1; and whether the
    // library can do it.
    std::function<void(audio::Room, float)> room{};
    std::function<bool()> has_rooms{};
    // How loud what the library plays is, echoes that still ring too, from 0 = in the background to 1.
    std::function<void(float)> front{};
};
// The devices of the player's computer, or silent ones for --mute and headless runs. Classic: every sound opens the
// default device for itself, four effects at once. Remake: many on one device, whose limiter keeps their sum whole.
[[nodiscard]] SoundSystem sound_of_player(bool silent, bool classic);

class GameSound final : public audio::AudioBackend {
public:
    // `files` may be null (no data folder: everything is unavailable) and must outlive this object. `silent` = --mute
    // or headless: nothing reaches a sound card, the track clock is simulated from the screen ticks; as Classic does
    // it.
    GameSound(content::DataFiles* files, bool silent, const audio::Volumes& volumes);
    GameSound(content::DataFiles* files, SoundSystem system, const audio::Volumes& volumes);
    // One volume for the music and one for all the rest, as in the original.
    GameSound(content::DataFiles* files, bool silent, int music_percent, int effects_percent)
        : GameSound(files, silent, audio::Volumes::two(music_percent, effects_percent)) {}
    GameSound(content::DataFiles* files, SoundSystem system, int music_percent, int effects_percent)
        : GameSound(files, std::move(system), audio::Volumes::two(music_percent, effects_percent)) {}

    // Linux: a sound server that ends takes the connection of the program with it, and SDL does not connect again. The
    // game does (#1579), and its music goes on where it was. What the window hears of the devices:
    void device_came();
    void device_gone();
    // No new connection while this sink of a film plays, for its sound breaks off then; only when it goes nowhere
    // because the chosen device has gone, and then the film is told to take it up again. Its volume is set here, too.
    void watch_film(audio::AudioSink* film);
    // True once after a new connection while no track ran, or while a film waits for its sound.
    [[nodiscard]] bool take_reconnected() { return std::exchange(reconnected_, false); }

    // Volumes in percent, applied to the running sinks.
    void set_volumes(const audio::Volumes& volumes);
    void set_volumes(int music_percent, int effects_percent) {
        set_volumes(audio::Volumes::two(music_percent, effects_percent));
    }

    // The sound device by its name, empty = the system's default (#1875). What plays goes on there.
    // True: it is another one than before, so music that could not start may be tried again.
    bool choose_device(const std::string& name);
    // How the player hears the places of sounds, none = there are no places. At once, also for what plays.
    void listen(std::optional<audio::Listening> how);
    // Music softly from behind, too, where these speakers are there; at once.
    void music_to_rear(std::optional<audio::Listening> how);
    // How strong the echo of the rooms is, from 0 = none to 1.
    void set_rooms(float strength);
    void enter_room(audio::Room room) override;
    // A device has another number of speakers, or another one is the default now.
    void look_at_speakers();
    // At once; a change of the music that runs goes on as it began.
    void set_features(const SoundFeatures& features);
    // The files in place of the game's sounds; null = none (#1883). A piece that plays and now has another file begins
    // again with it.
    void set_own_sounds(std::shared_ptr<const audio::OwnSounds> sounds);
    // The player has gone to another window and wants silence there (#1874): everything goes down within a quarter of a
    // second, and comes back the same way. Nothing stops meanwhile.
    void set_away(bool away);

    // audio::AudioBackend: one music track and the voices of the effects. As in the original a running track goes down
    // first and only then the next one comes up (docs/re/game-audio.md "How the music fades", #1674); nothing waits for
    // it. With SoundFeatures::crossfade both overlap.
    bool start_music(audio::TrackId track, bool loop) override;
    void stop_music() override;
    [[nodiscard]] bool music_playing() const override;
    [[nodiscard]] bool has_track(audio::TrackId track) const override {
        if (original_track(track, false).has_value()) {
            return true;
        }
        const auto* const entry = own_entry(true, track);  // a listed file may be gone since the look
        return entry != nullptr && entry->open().sound != nullptr;
    }
    // Whether this is the sound of the Remake, not that of Classic.
    [[nodiscard]] bool remake() const noexcept { return system_.voices > kClassicVoices; }
    bool play_effect(std::uint8_t entry, int pitch) override { return play(entry, pitch, nullptr); }
    bool play_effect_at(std::uint8_t entry, int pitch, const audio::EffectPlace& place) override {
        return play(entry, pitch, &place);
    }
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
    [[nodiscard]] int music_level() const noexcept;

private:
    // A sink for one channel.
    [[nodiscard]] std::unique_ptr<audio::VolumeSink> make_sink(int percent) const;
    [[nodiscard]] std::unique_ptr<audio::VolumeSink> make_music_sink(int percent) const;
    // Tracks on their way out while the next one plays already (crossfade); what they need is in their queue.
    struct Leaving {
        std::unique_ptr<audio::VolumeSink> sink{};
        double share = 1.0;  // of the volume of the music, as the way began
        std::chrono::microseconds passed{0};
        std::chrono::microseconds length{0};
        [[nodiscard]] double level() const noexcept;
    };
    void let_leave();      // the running track goes there
    void hurry_leaving();  // a film begins: silence soon
    void close_leaving();
    void pass_crossfade(std::chrono::microseconds time);
    void pass_ducking(std::chrono::microseconds time);
    [[nodiscard]] bool nearly_over() const;  // a track without a loop ends within the time of a crossfade

    void go_to_device();  // the chosen one, or the default while that is not there
    // The music's stream anew, from this place of the track on; false: no device.
    bool reopen_music(std::size_t place);
    // What the sink of the music gets, and what lies there in bytes of the track.
    [[nodiscard]] audio::PcmFormat sent_format() const noexcept {
        if (own_) {
            return {format_.rate, format_.channels, audio::SampleKind::f32};
        }
        return cleaner_ ? cleaner_->format() : format_;
    }
    [[nodiscard]] std::size_t queued_of_track() const;
    void revive_music();      // a track whose device had gone, when there is one again
    void follow_own_files();  // the running piece begins anew when another file counts for it now
    [[nodiscard]] bool hears_device() const;

    // A volume with the way to silence in the background, and the same for every sink.
    [[nodiscard]] int heard(int percent) const noexcept;
    void apply_volumes();
    // The connection: a look at the queues, a new one, the place of the track that is heard now.
    void look_after_connection();
    void reconnect();
    [[nodiscard]] std::size_t heard_until() const;
    void go_on_from(std::size_t place);

    content::DataFiles* files_;
    SoundSystem system_;
    SoundWatch watch_;
    audio::AudioSink* film_ = nullptr;
    bool reconnected_ = false;
    bool film_lost_device_ = false;  // the chosen device went while a film may play: its sound goes nowhere
    bool dead_ = false;     // from the first sign until there is a new connection: nothing is opened, that could hang
    bool asking_ = false;   // the server is being tried
    bool refused_ = false;  // Linux: music found no device, so the server is asked for
    bool own_changed_ = false;  // the files in place of the sounds changed while the connection was dead
    bool no_device_ = false;    // the connection counts as dead only because music found no device
    std::unique_ptr<audio::VolumeSink> music_sink_;
    std::vector<std::unique_ptr<audio::VolumeSink>> effect_sinks_{};  // one for each voice
    std::size_t next_effect_ = 0;
    [[nodiscard]] std::size_t voice_for_next() const;
    bool play(std::uint8_t entry, int pitch, const audio::EffectPlace* place);
    void let_fall(std::size_t voice, std::uint64_t a_second);  // to silence within this part of a second
    // What each effect channel plays: a view into the archive kept by files_.
    struct Playing {
        std::uint8_t entry = 0;
        std::span<const std::uint8_t> samples{};
        audio::PcmFormat format{};
        std::optional<audio::EffectPlace> place{};  // it sounds from there, worked out by the library
        std::uint64_t number = 0;                   // counts the started effects
        std::vector<std::uint8_t> made{};  // samples that were made here for this voice alone; `samples` lies in it
        std::shared_ptr<const std::vector<float>> own{};  // holds the samples of a file that took the place
    };
    std::vector<Playing> playing_{};
    [[nodiscard]] static bool open_voice(audio::AudioSink& sink, const Playing& sound);
    // Bytes that lay in each queue after the last look or change: the effect channels, then the music.
    std::vector<std::size_t> left_{};
    std::uint64_t effects_started_ = 0;

    // A track: a view into the archive kept by files_, or a file that takes its place.
    struct Track {
        audio::TrackId id = 0;
        std::span<const std::uint8_t> samples{};
        audio::PcmFormat format{};
        bool loop = false;
        std::shared_ptr<const audio::OwnSound> own{};  // then there are no `samples`
        std::string mark{};                            // of that file, as the list has it
        std::string state{};                           // and as it was when it was opened
        double loudness = 0.0;                         // of the game's own, which it shall have; 0 = there is none
    };
    [[nodiscard]] std::optional<Track> find_track(audio::TrackId track, bool loop) const;
    [[nodiscard]] std::optional<Track> original_track(audio::TrackId track, bool loop) const;
    // The entry of the list, unless its file has failed; null = the game's own sound counts.
    [[nodiscard]] const audio::OwnSounds::Entry* own_entry(bool music, std::uint16_t number) const;
    // The running track in bytes: its length, one frame, one second.
    [[nodiscard]] std::size_t track_size() const noexcept {
        return own_ ? static_cast<std::size_t>(own_->shape().data_bytes) : samples_.size();
    }
    [[nodiscard]] std::size_t track_frame() const noexcept {
        return own_ ? own_->shape().frame_bytes() : std::max<std::size_t>(format_.channels, 1);
    }
    [[nodiscard]] std::size_t track_second() const noexcept { return std::size_t{format_.rate} * track_frame(); }
    [[nodiscard]] bool queue_track(std::size_t from, std::size_t count);  // false: its file cannot be read any more
    void own_track_failed();                                              // the game's own takes over
    // Whether the running piece has to be unpacked or looked at before it is heard; silence meanwhile, and its way up
    // waits, too.
    [[nodiscard]] bool track_waits() const {
        return own_ && music_sink_->is_clock() && own_->state() == audio::OwnSound::State::more;
    }
    void measure_track();                         // once it is there: how loud it has to be
    void prepare_own();                           // a little of what is packed, at each pass
    void end_or_next(std::optional<Track> next);  // the running piece ends at once

    // An effect ready to be played: of the player's data, or of a file.
    struct OwnEffect {
        std::shared_ptr<const std::vector<float>> samples{};
        audio::PcmFormat format{};
    };
    [[nodiscard]] const OwnEffect* own_effect(std::uint8_t entry);
    // Null when it is packed (in an archive, as FLAC or OGG) and there is more to do than fits between two pictures;
    // then it goes on at the next passes.
    [[nodiscard]] const OwnEffect* make_own_effect(std::uint8_t entry, std::chrono::microseconds time);
    // The samples of the player's data; a format without a rate = there are none, `fault` says why.
    [[nodiscard]] std::pair<std::span<const std::uint8_t>, audio::PcmFormat> original_effect(std::uint8_t entry,
                                                                                             std::string& fault) const;
    bool open_track(const Track& track);  // begins it in silence, it comes up from there
    void close_music();
    void feed();
    void fade_music(std::chrono::microseconds passed);

    audio::Volumes volumes_{};  // the player's
    bool away_ = false;
    std::chrono::microseconds front_;  // the way back from silence, kFrontWay = as loud as set
    std::string device_{};
    std::chrono::microseconds since_look_{0};  // for another default device (Linux)
    std::optional<audio::Listening> listening_{};
    std::optional<audio::Listening> rear_{};  // for the music from behind
    audio::Room room_ = audio::Room::none;
    float rooms_ = 0.0F;
    SoundFeatures features_{};
    std::vector<Leaving> leaving_{};
    std::vector<std::unique_ptr<audio::VolumeSink>> spare_{};  // sinks of tracks that have left
    std::optional<std::chrono::microseconds> rising_{};        // the way up of a crossfade so far
    std::chrono::microseconds back_for_{0};                    // the music stays back so long
    double duck_ = 1.0;                                        // its share of the volume now
    int level_ = 0;                            // that of the track now, on the original's scale of 0 to 127
    int fade_step_ = 0;                        // at every pass: percent up, or levels down (below 0); 0 = no fade
    std::chrono::microseconds fade_clock_{0};  // towards the next step
    std::optional<std::chrono::steady_clock::time_point> last_tick_{};
    std::optional<Track> next_{};  // begins when the running one is silent

    // Of a clean sound (SoundFeatures::clean): the running track's, and the effects played so far by entry and rate.
    std::optional<audio::CleanSound> cleaner_{};
    std::vector<float> cleaned_{};
    bool cleaned_all_ = false;  // the end of a track without a loop has been worked out, too
    std::map<std::pair<std::uint8_t, std::uint32_t>, std::vector<float>> clean_effects_{};

    std::shared_ptr<const audio::OwnSounds> own_sounds_{};
    std::set<std::pair<bool, std::uint16_t>> failed_{};  // music or not, and its number: files that cannot be used
    std::map<std::uint8_t, OwnEffect> own_effects_{};    // those that are ready
    std::vector<std::uint8_t> to_prepare_{};             // packed effects, the next one last
    std::map<std::uint8_t, std::shared_ptr<const audio::OwnSound>> preparing_{};  // those that have begun

    // The running track.
    audio::TrackId track_id_ = 0;
    std::shared_ptr<const audio::OwnSound> own_{};
    std::string own_mark_{};
    double own_loudness_ = 0.0;  // it shall have
    std::string own_state_{};
    bool own_measured_ = false;
    // What is known by the state of a file, and by the track of the game: each is measured once.
    std::map<std::string, audio::OwnSound::Measured> measured_files_{};
    mutable std::map<audio::TrackId, double> track_loudness_{};
    float own_gain_ = 1.0F;
    std::span<const std::uint8_t> samples_{};
    audio::PcmFormat format_{};
    bool active_ = false;
    bool loop_ = false;
    std::size_t fed_ = 0;     // real sink: bytes handed to the sink
    double clock_pos_ = 0.0;  // silent sink: simulated play position in bytes
    bool finished_ = false;
};

// What the settings in use say about the sound, all at once: volumes, music and device.
void take_sound_settings(GameSound& sound, audio::GameAudio& music, const ComfortSettings& in_use);

}  // namespace openmoo2::app
