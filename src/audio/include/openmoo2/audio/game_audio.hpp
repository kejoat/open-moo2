// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// In-game music and sound effects (#206): which track plays on which screen and which effect on which action, as a
// pure decision layer. Spec and verification marks: docs/re/game-audio.md. The decisions go to an AudioBackend (the
// app's backend reads the player's own STREAM / STREAMHD / SOUND archives and feeds the platform sinks; tests use a
// recording fake). Nothing here touches a sound card or any audio data.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

namespace openmoo2::audio {

// A music track in the original's numbering: 1..100 = entry n of STREAM.LBX, 101.. = entry (n - 100) of STREAMHD.LBX.
using TrackId = std::uint16_t;
inline constexpr TrackId kFirstHdTrack = 101;
[[nodiscard]] constexpr bool is_hd_track(TrackId t) noexcept {
    return t >= kFirstHdTrack;
}
[[nodiscard]] constexpr std::uint16_t track_entry(TrackId t) noexcept {
    return is_hd_track(t) ? static_cast<std::uint16_t>(t - 100) : t;
}

// What the screens ask for. `background` and `combat` pick one of three tracks at random; the others have a fixed
// track (the diplomacy music depends on the other empire's theme).
enum class MusicCue : std::uint8_t {
    silence,     // no music (a video plays its own sound)
    background,  // the everyday screens: random track 1-3, looped; a running background track is kept
    combat,      // tactical battle: random track 4-6, looped
    ship_design,
    ground_combat,
    science,  // a technology is shown: jingle (HD 17), then a random background track
    event,
    council,
    antaran_room,
    diplomacy,  // race theme of the other empire (HD 1-13) or a dark one for hostile words (HD 14-16), looped
};

// Sound effects by their SOUND.LBX entry number (1..68). Only effects with a known role have a name here.
enum class Effect : std::uint8_t {
    click = 0,  // a screen field was clicked (the original's default field sound)
    button,     // a button field was clicked
    new_turn,
    main_menu_button,
    select_ship_or_star,
    explosion_small,
    explosion_large,
    beam_hit_shield,
    missile_launch,
    engine_start,
    teleport,
    boarding,
    retreat,
    colony_landing,    // the landers' descent (entry 58)
    colony_touchdown,  // a lander touches down (entry 57)
    volume_sample,     // the sound slider of the game menu was let go (entry 33)
    // ground combat screen: the five rifles by their entry, and the hit
    rifle_1,
    rifle_9,
    rifle_12,
    rifle_13,
    rifle_19,
    ground_hit,
    // tactical battle: a beam got through to the hull, and the beam weapons by their entry (the rifles' entries are
    // beams as well)
    beam_hit_hull,
    beam_2,
    beam_5,
    beam_11,
    beam_14,
    beam_15,
    beam_18,
    beam_21,
    beam_22,
    beam_23,
    // tactical battle: launches of torpedoes, the field that catches missiles, explosions and monsters, by their entry
    launch_59,
    launch_60,
    launch_61,
    field_4,
    explosion_long,  // entry 43, together with explosion_large
    blast_8,
    blast_20,
    blast_25,
    blast_47,
    monster_62,
    monster_63,
    monster_64,
    monster_65,
    monster_66,
    // tactical battle: special devices, by their entry
    device_3,
    device_10,
    device_27,
    device_68,
    // the opening of the main menu (#473): the monitor moves in, and comes to rest
    menu_monitor_moves,
    menu_monitor_stops,
    // tactical battle: a beam meets a shield while it is thrown back
    beam_back_at_shield,
};
// The kinds of sound that have a volume of their own (#1873).
enum class SoundGroup : std::uint8_t { music, effects, clicks, films };

// The volume of each kind in percent, as it is heard. Classic has two: music, and all the rest (Volumes::two).
struct Volumes {
    int music = 100;
    int effects = 100;
    int clicks = 100;
    int films = 100;
    [[nodiscard]] static constexpr Volumes two(int music, int rest) noexcept { return {music, rest, rest, rest}; }
    // Each within one volume over all. A sound that is on in both is never rounded to silence.
    [[nodiscard]] Volumes within(int master) const noexcept;
    [[nodiscard]] int of(SoundGroup group) const noexcept;
    friend bool operator==(const Volumes&, const Volumes&) = default;
};
// Which volume an entry of SOUND.LBX has: the two sounds of clicked fields are clicks, all others effects.
[[nodiscard]] SoundGroup group_of_entry(std::uint8_t entry) noexcept;
// Whether the music steps back for this entry (#1877): what blows up, a boarding, the call of a new turn.
[[nodiscard]] bool music_steps_back_for(std::uint8_t entry) noexcept;
// Whether it blows something up: such a sound also comes from the speaker for deep sounds, where there is one (#1879).
[[nodiscard]] bool is_blast(std::uint8_t entry) noexcept;

// The room in which the player hears the sounds of a screen (#1880, room.hpp).
enum class Room : std::uint8_t { none, bridge, hall, planet };

// Where in its scene an effect happens (#1979): pixels of the battlefield, or of the picture of the ground combat,
// where the two sides move apart in a wide window. The screen makes an EffectPlace of it when the picture is shown.
struct EffectSpot {
    int x = 0;
    int y = 0;
    int side = 0;
    friend bool operator==(const EffectSpot&, const EffectSpot&) = default;
};
// The same as the player sees it, in percent of half the shown picture: -100 is its left edge, 100 its right one;
// `away` is how far beyond the nearest edge it is, 0 = in sight.
struct EffectPlace {
    int across = 0;
    int away = 0;
    bool blast = false;  // is_blast() of the sound that comes from here; the backend fills it in
    friend bool operator==(const EffectPlace&, const EffectPlace&) = default;
};
// Of a spot at (x, y) from the picture's corner, `width` by `height` large.
[[nodiscard]] EffectPlace place_in_picture(int x, int y, int width, int height) noexcept;

// What a screen asks for: an effect starts, the one started before fades, or every effect stops.
struct EffectOrder {
    enum class Kind : std::uint8_t { play, fade, stop_all };
    Effect effect = Effect::click;
    Kind kind = Kind::play;
    int pitch = 0;                     // played so many samples a second faster or slower
    std::optional<EffectSpot> spot{};  // where it happens; none: a box, a click, something nobody may know the place of
    std::optional<EffectPlace> place{};  // where that is in the picture; none: in the middle, as in the original
    friend bool operator==(const EffectOrder&, const EffectOrder&) = default;
};
// The SOUND.LBX entry of an effect, and names for the log.
[[nodiscard]] std::uint8_t effect_entry(Effect e) noexcept;
[[nodiscard]] std::string_view effect_name(Effect e) noexcept;
[[nodiscard]] std::string_view cue_name(MusicCue c) noexcept;

// One decision for a cue: the track to start, whether it loops, and what follows when it does not loop.
struct MusicPlan {
    TrackId track = 0;
    bool loop = true;
    bool then_background = false;  // after a one-shot track: a random background track (original: follow-up "-2")
};

// The plan of a cue; `pick(n)` returns a number in 0..n-1 (the random choice of the original, injected for tests).
// `theme` is the diplomacy theme (the other empire's race index + 1, or 14..16 for hostile words); other cues ignore
// it. Silence has no plan.
[[nodiscard]] std::optional<MusicPlan> plan_music(MusicCue cue, int theme,
                                                  const std::function<unsigned(unsigned)>& pick);

// The cue of the screen with this name (ui::Screen::name()); nullopt = the screen keeps the current music (popups).
[[nodiscard]] std::optional<MusicCue> cue_for_screen(std::string_view screen_name) noexcept;

// What GameAudio drives. Implemented by the app (real or silent sinks) and by the tests (a recorder).
class AudioBackend {
public:
    AudioBackend() = default;
    AudioBackend(const AudioBackend&) = delete;
    AudioBackend& operator=(const AudioBackend&) = delete;
    virtual ~AudioBackend() = default;

    // Starts the track (the old one stops); false when it cannot be played (missing data), the caller goes on.
    virtual bool start_music(TrackId track, bool loop) = 0;
    virtual void stop_music() = 0;
    // True while a started track is still sounding (a looping track keeps sounding).
    [[nodiscard]] virtual bool music_playing() const = 0;
    // Whether the player's data have this track.
    [[nodiscard]] virtual bool has_track(TrackId /*track*/) const { return true; }
    // `pitch` is added to the sound's rate.
    virtual bool play_effect(std::uint8_t entry, int pitch) = 0;
    // The same from a place in the picture; a backend without places plays it in the middle.
    virtual bool play_effect_at(std::uint8_t entry, int pitch, const EffectPlace& /*place*/) {
        return play_effect(entry, pitch);
    }
    // The newest sound of the entry that still plays fades out within about half a second.
    virtual void fade_effect(std::uint8_t /*entry*/) {}
    virtual void stop_effects() {}
    // The sounds that start from now on are heard in this room.
    virtual void enter_room(Room /*room*/) {}
    // Called every screen tick: the backend feeds its sinks.
    virtual void tick() {}
};

// Turns the screens' wishes into calls of the backend.
class GameAudio {
public:
    // `pick` replaces the random source (default: a small generator seeded with `seed`).
    explicit GameAudio(AudioBackend& backend, std::uint32_t seed = 1);
    GameAudio(AudioBackend& backend, std::function<unsigned(unsigned)> pick);

    // Music is off while the music volume is 0 (the original: a setting of 5 or less is off). Effects likewise.
    void set_volumes(const Volumes& volumes);
    void set_volumes(int music_percent, int effects_percent) {
        set_volumes(Volumes::two(music_percent, effects_percent));
    }
    [[nodiscard]] int music_volume() const noexcept { return volumes_.music; }
    [[nodiscard]] int effects_volume() const noexcept { return volumes_.effects; }

    // Asks for the music of a cue; `theme` as in plan_music. The same cue again changes nothing, and a running
    // background track is never restarted by `background`.
    void request_music(MusicCue cue, int theme = 0);
    // The music of the screen in front (cue_for_screen). A screen without a cue keeps what plays; after a film, which
    // plays without music, the background music is back at once, as in the original (#872), and so after a room in
    // which somebody of a campaign speaks (#1937).
    void follow_screen(std::string_view screen_name, int theme = 0);
    // A screen was in front, perhaps only until its next clock tick, which may open another one: a box that comes then
    // gets its music, not that of the closed screen before it. Nothing starts before follow_screen.
    void pass_screen(std::string_view screen_name, int theme = 0);
    // Remake (#1882): the everyday screens play every piece of the game, one after the other in a mixed order, instead
    // of one of the original's three over and over. A change is heard at once.
    void set_all_tracks(bool all);
    // Another piece now: of the three for the everyday screens or for a battle, else any of the game. The screens go on
    // choosing as before. Nothing while no music is wanted.
    void next_track();
    // A sound device was plugged in: music that could not start before starts now; music that plays goes on.
    void device_came();
    void effect(Effect e, int pitch = 0, const std::optional<EffectPlace>& place = {});
    // Remake (#1979): effects come from their place. Off, as in Classic, the backend never hears of one.
    void set_places(bool on) noexcept { places_ = on; }
    // Remake (#2168): a piece the player's data cannot play is passed over for another one. Off, as in Classic.
    void set_stand_ins(bool on) noexcept { stand_ins_ = on; }
    // Remake (#1880): the backend hears of the room of the screen in front. Off, as in Classic, it never does.
    void set_rooms(bool on);
    void order(const EffectOrder& o);
    // Screen clock: starts the follow-up of a one-shot track and keeps the backend fed.
    void tick();

    [[nodiscard]] MusicCue current_cue() const noexcept { return cue_; }
    [[nodiscard]] TrackId current_track() const noexcept { return track_; }  // 0 = none

private:
    // What a screen asked for.
    struct Wish {
        MusicCue cue = MusicCue::silence;
        int theme = 0;
        bool alone = false;  // the music ends with the screen
    };
    void start(const MusicPlan& plan, MusicCue cue);
    [[nodiscard]] TrackId draw_track();  // the next of the mixed order
    // The pieces from `first` on, but not `of`, with stand-ins only those that can be played; the one after `of` comes
    // first.
    [[nodiscard]] std::vector<TrackId> other_pieces(TrackId first, TrackId count, TrackId of) const;
    [[nodiscard]] std::optional<MusicPlan> plan(MusicCue cue, int theme);
    void begin_again();  // the music that was last asked for, or what has followed it since

    AudioBackend& backend_;
    std::function<unsigned(unsigned)> pick_;
    Volumes volumes_{};
    MusicCue cue_ = MusicCue::silence;        // what plays now
    MusicCue requested_ = MusicCue::silence;  // what the screens asked for last
    std::optional<Wish> passed_{};            // of the last screen passed since follow_screen
    bool left_ = false;                       // one of them had other music than the screen before
    bool alone_ended_ = false;                // the last screen with a cue was a film or a room of a campaign
    int theme_ = 0;
    TrackId track_ = 0;
    bool all_tracks_ = false;
    bool places_ = false;
    bool stand_ins_ = false;
    bool rooms_ = false;
    Room room_ = Room::none;
    std::optional<Room> passed_room_{};  // of the last screen passed since follow_screen
    std::vector<TrackId> to_come_{};     // the mixed order, the next one last
    bool pending_follow_ = false;        // the current one-shot track is followed by background music
    bool followed_ = false;              // and that has begun, while the same screen is still in front
};

}  // namespace openmoo2::audio
