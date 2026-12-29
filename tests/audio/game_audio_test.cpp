// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which music plays where and which effect on which action (#206), with a recording backend instead of a sound card.
#include "openmoo2/audio/game_audio.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <set>
#include <string>
#include <vector>

using namespace openmoo2;
using audio::Effect;
using audio::MusicCue;

namespace {
// Records what would play. `track_ticks`: a one-shot track sounds for that many ticks; loops sound until replaced.
class Recorder final : public audio::AudioBackend {
public:
    std::vector<std::string> log;
    std::vector<int> started;
    int remaining = 0;
    bool looping = false;
    bool playing = false;
    int one_shot_ticks = 3;
    bool fail = false;

    bool start_music(audio::TrackId track, bool loop) override {
        log.push_back("music " + std::to_string(track) + (loop ? " loop" : " once"));
        started.push_back(track);
        if (fail) {
            return false;
        }
        playing = true;
        looping = loop;
        remaining = one_shot_ticks;
        return true;
    }
    void stop_music() override {
        log.emplace_back("stop");
        playing = false;
    }
    bool music_playing() const override { return playing; }
    bool has_track(audio::TrackId track) const override { return missing.count(track) == 0; }
    std::set<int> missing;
    bool play_effect(std::uint8_t entry, int pitch) override {
        log.push_back("effect " + std::to_string(entry) + (pitch == 0 ? "" : " pitch " + std::to_string(pitch)));
        return true;
    }
    bool play_effect_at(std::uint8_t entry, int pitch, const audio::EffectPlace& place) override {
        log.push_back("placed " + std::to_string(place.across));
        return play_effect(entry, pitch);
    }
    void fade_effect(std::uint8_t entry) override { log.push_back("fade " + std::to_string(entry)); }
    void stop_effects() override { log.emplace_back("stop effects"); }
    void tick() override {
        if (playing && !looping && --remaining <= 0) {
            playing = false;
        }
    }
};

// A fixed choice instead of the random one.
unsigned pick_second(unsigned n) {
    return n > 1 ? 1U : 0U;
}
}  // namespace

TEST_CASE("game audio: tracks of the cues", "[audio]") {
    const auto pick = [](unsigned n) { return n - 1; };  // the last of every choice
    CHECK(audio::plan_music(MusicCue::background, 0, pick)->track == 3);
    CHECK(audio::plan_music(MusicCue::combat, 0, pick)->track == 6);
    CHECK(audio::plan_music(MusicCue::ship_design, 0, pick)->track == 8);
    CHECK(audio::plan_music(MusicCue::ground_combat, 0, pick)->track == 10);
    CHECK(audio::plan_music(MusicCue::science, 0, pick)->track == 117);
    CHECK_FALSE(audio::plan_music(MusicCue::science, 0, pick)->loop);
    CHECK(audio::plan_music(MusicCue::science, 0, pick)->then_background);
    CHECK(audio::plan_music(MusicCue::event, 0, pick)->track == 118);
    CHECK(audio::plan_music(MusicCue::council, 0, pick)->track == 119);
    CHECK(audio::plan_music(MusicCue::antaran_room, 0, pick)->track == 120);
    CHECK(audio::plan_music(MusicCue::diplomacy, 5, pick)->track == 105);
    CHECK(audio::plan_music(MusicCue::diplomacy, 0, pick)->track == 116);  // a generic theme 14-16
    CHECK_FALSE(audio::plan_music(MusicCue::silence, 0, pick).has_value());
    CHECK(audio::track_entry(105) == 5);
    CHECK(audio::track_entry(8) == 8);
    CHECK(audio::is_hd_track(101));
    CHECK_FALSE(audio::is_hd_track(100));
}

TEST_CASE("game audio: screens choose the cue", "[audio]") {
    CHECK(audio::cue_for_screen("main-menu") == MusicCue::background);
    CHECK(audio::cue_for_screen("galaxy-map") == MusicCue::background);
    CHECK(audio::cue_for_screen("colony") == MusicCue::background);
    CHECK(audio::cue_for_screen("tactical") == MusicCue::combat);
    CHECK(audio::cue_for_screen("audience") == MusicCue::diplomacy);
    CHECK(audio::cue_for_screen("ship-design") == MusicCue::ship_design);
    CHECK(audio::cue_for_screen("video") == MusicCue::silence);
    CHECK(audio::cue_for_screen("score") == MusicCue::background);
    CHECK(audio::cue_for_screen("hall-of-fame") == MusicCue::background);
    CHECK(audio::cue_for_screen("council") == MusicCue::council);
    CHECK(audio::cue_for_screen("news") == MusicCue::event);
    CHECK(audio::cue_for_screen("ground-combat") == MusicCue::ground_combat);
    // The original's own routines: the invaders' room asks for track 120 (0x14AE9), a film stops the music (0x14E14).
    CHECK(audio::cue_for_screen("invader-room") == MusicCue::antaran_room);
    CHECK(audio::cue_for_screen("event-clip") == MusicCue::silence);
    // Somebody of a campaign speaks there (#1937): the music of the real rooms.
    CHECK(audio::cue_for_screen("room-invaders") == MusicCue::antaran_room);
    CHECK(audio::cue_for_screen("room-council") == MusicCue::council);
    CHECK(audio::cue_for_screen("room-news") == MusicCue::event);
    CHECK(audio::cue_for_screen("room-audience") == MusicCue::diplomacy);
    CHECK_FALSE(audio::cue_for_screen("portrait-box").has_value());
    // Between the battles of a turn the map's music is back, as in the original when a battle, a landing or a talk
    // ends.
    CHECK(audio::cue_for_screen("turn-battles") == MusicCue::background);
    CHECK(audio::cue_for_screen("next-player") == MusicCue::background);
    CHECK(audio::cue_for_screen("hand-over") == MusicCue::background);
    CHECK_FALSE(audio::cue_for_screen("settings").has_value());
    CHECK_FALSE(audio::cue_for_screen("human-answer").has_value());  // the talk's music goes on (recorded, #1004)
    CHECK_FALSE(audio::cue_for_screen("star-system-popup").has_value());
    CHECK_FALSE(audio::cue_for_screen("no-such-screen").has_value());
}

TEST_CASE("game audio: music follows the screens, popups keep it", "[audio]") {
    Recorder rec;
    audio::GameAudio game(rec, pick_second);
    game.request_music(MusicCue::background);
    REQUIRE(rec.log.size() == 1);
    CHECK(rec.log[0] == "music 2 loop");       // pick_second -> the second of the three
    game.request_music(MusicCue::background);  // same cue: nothing
    CHECK(rec.log.size() == 1);
    game.request_music(MusicCue::combat);
    CHECK(rec.log.back() == "music 5 loop");
    game.request_music(MusicCue::background);  // back from the battle: a new background track
    CHECK(rec.log.back() == "music 2 loop");
    CHECK(rec.log.size() == 3);
    game.request_music(MusicCue::silence);  // a video
    CHECK(rec.log.back() == "stop");
    game.request_music(MusicCue::background);
    CHECK(rec.log.back() == "music 2 loop");
    CHECK(game.current_track() == 2);
}

TEST_CASE("game audio: the box after a small film has the map's music back (#872)", "[audio]") {
    Recorder rec;
    audio::GameAudio game(rec, pick_second);
    game.follow_screen("notice-box");  // before anything asked for music: nothing
    CHECK(rec.log.empty());
    game.follow_screen("galaxy-map");
    game.follow_screen("event-clip");
    game.follow_screen("event-clip");
    CHECK(rec.log == std::vector<std::string>{"music 2 loop", "stop"});
    game.follow_screen("notice-box");  // the reward
    CHECK(rec.log.size() == 3);
    CHECK(rec.log.back() == "music 2 loop");
    game.follow_screen("notice-box");
    game.follow_screen("galaxy-map");  // the same track goes on
    CHECK(rec.log.size() == 3);
    game.follow_screen("event-clip");  // a film before a screen with music of its own
    game.follow_screen("council");
    CHECK(rec.log.back() == "music 119 loop");
    game.follow_screen("notice-box");  // a box over it keeps that music
    CHECK(rec.log.back() == "music 119 loop");
    CHECK(rec.log.size() == 5);
}

TEST_CASE("game audio: a screen in front for a moment only counts for the window it opens (#1402)", "[audio]") {
    using Log = std::vector<std::string>;
    Recorder rec;
    audio::GameAudio game(rec, pick_second);
    game.follow_screen("audience", 15);  // the threat before an attack
    game.pass_screen("turn-battles");
    CHECK(rec.log == Log{"music 115 loop"});  // nothing starts yet
    game.follow_screen("battle-attacked");
    CHECK(rec.log == Log{"music 115 loop", "music 2 loop"});
    rec.log.clear();
    game.follow_screen("tactical");
    game.pass_screen("tactical");
    game.follow_screen("tactical");
    CHECK(rec.log == Log{"music 5 loop"});
    game.pass_screen("turn-battles");  // a battle right after a battle has a track of its own
    game.pass_screen("tactical");
    game.follow_screen("tactical");
    CHECK(rec.log == Log{"music 5 loop", "music 5 loop"});
    rec.log.clear();
    game.follow_screen("hand-over");  // a game loaded from the battle: the call to the computer is its only screen
    CHECK(rec.log == Log{"music 2 loop"});
    Recorder first;
    audio::GameAudio started(first, pick_second);
    started.follow_screen("hand-over");  // the program was started with such a game
    CHECK(first.log == Log{"music 2 loop"});
    game.follow_screen("council");
    game.pass_screen("event-clip");  // a film that ended before anybody heard the silence
    game.follow_screen("notice-box");
    CHECK(rec.log.back() == "music 2 loop");
}

// Recorded in the running original (2026-12-26): the scene asks for the track, the choice of the next field after it
// does not ask again, whether the jingle has ended or not.
TEST_CASE("game audio: the choice of the next field goes on with the music of the science scene (#1402)", "[audio]") {
    Recorder rec;
    audio::GameAudio game(rec, pick_second);
    game.follow_screen("science");
    for (int n = 0; n < 5; ++n) {
        game.tick();
    }
    const std::vector<std::string> read_out{"music 117 once", "music 2 loop"};
    CHECK(rec.log == read_out);
    game.pass_screen("research-advisor");
    game.follow_screen("research-advisor");
    CHECK(rec.log == read_out);
    game.pass_screen("galaxy-map");  // closed; a scene of its own, the theft of a spy, has the jingle again
    game.follow_screen("science");
    CHECK(rec.log.back() == "music 117 once");
}

TEST_CASE("game audio: a one-shot track is followed by background music", "[audio]") {
    Recorder rec;
    audio::GameAudio game(rec, pick_second);
    game.request_music(MusicCue::science);
    CHECK(rec.log.back() == "music 117 once");
    game.tick();
    game.tick();
    CHECK(rec.log.size() == 1);  // still sounding
    game.tick();
    game.tick();
    REQUIRE(rec.log.size() == 2);
    CHECK(rec.log.back() == "music 2 loop");
    game.request_music(MusicCue::science);  // the screen is still the same: the jingle does not repeat
    game.tick();
    CHECK(rec.log.size() == 2);
    game.request_music(MusicCue::background);  // leaving the screen keeps the running background track
    CHECK(rec.log.size() == 2);
}

TEST_CASE("game audio: diplomacy theme per empire", "[audio]") {
    Recorder rec;
    audio::GameAudio game(rec, pick_second);
    game.request_music(MusicCue::diplomacy, 4);
    CHECK(rec.log.back() == "music 104 loop");
    game.request_music(MusicCue::diplomacy, 4);
    CHECK(rec.log.size() == 1);
    game.request_music(MusicCue::diplomacy, 9);  // another empire
    CHECK(rec.log.back() == "music 109 loop");
}

TEST_CASE("game audio: volume 0 switches the music off and on again", "[audio][settings]") {
    Recorder rec;
    audio::GameAudio game(rec, pick_second);
    game.set_volumes(0, 100);
    game.request_music(MusicCue::combat);
    CHECK(rec.log.empty());  // remembered only
    game.set_volumes(40, 100);
    REQUIRE(rec.log.size() == 1);
    CHECK(rec.log.back() == "music 5 loop");
    game.set_volumes(0, 100);
    CHECK(rec.log.back() == "stop");
    CHECK(game.current_track() == 0);
}

TEST_CASE("game audio: effects by SOUND.LBX entry and the effects volume", "[audio]") {
    Recorder rec;
    audio::GameAudio game(rec);
    game.effect(Effect::click);
    game.effect(Effect::button);
    game.effect(Effect::new_turn);
    CHECK(rec.log == std::vector<std::string>{"effect 41", "effect 40", "effect 51"});
    game.set_volumes(100, 0);
    game.effect(Effect::click);
    CHECK(rec.log.size() == 3);  // effects off
    CHECK(audio::effect_entry(Effect::main_menu_button) == 54);
    CHECK(audio::effect_name(Effect::teleport) == "teleport");
}

TEST_CASE("game audio: a track that cannot be played is no error", "[audio]") {
    Recorder rec;
    rec.fail = true;
    audio::GameAudio game(rec, pick_second);
    game.request_music(MusicCue::background);
    CHECK(game.current_track() == 0);
    game.request_music(MusicCue::background);
    CHECK(rec.started.size() == 1);  // no retry storm
}

TEST_CASE("game audio: a sound device that is plugged in later brings the music", "[audio]") {
    Recorder r;
    r.fail = true;  // no device
    audio::GameAudio game(r, pick_second);
    game.follow_screen("galaxy-map");
    game.follow_screen("galaxy-map");  // asked in every frame: one try only
    CHECK(r.started == std::vector<int>{2});
    CHECK(game.current_track() == 0);
    r.fail = false;
    game.device_came();
    CHECK(r.started == std::vector<int>{2, 2});
    CHECK(game.current_track() == 2);
    game.device_came();  // another one: the music goes on
    CHECK(r.started.size() == 2);
    r.playing = false;  // it was to come after another track, and then there was no device (#1674)
    game.device_came();
    CHECK(r.started.size() == 3);
    CHECK(r.playing);
    r.started.pop_back();
    game.set_volumes(0, 100);
    game.device_came();  // switched off stays off
    CHECK(r.started.size() == 2);
    game.set_volumes(100, 100);
    game.follow_screen("video");  // a film has no music
    const std::size_t before = r.started.size();
    game.device_came();
    CHECK(r.started.size() == before);
}

TEST_CASE("game audio: the orders of the ground combat screen name the original's sound entries", "[audio]") {
    using Kind = audio::EffectOrder::Kind;
    Recorder backend;
    audio::GameAudio game(backend);
    for (const Effect e : {Effect::rifle_1, Effect::rifle_9, Effect::rifle_12, Effect::rifle_13, Effect::rifle_19,
                           Effect::ground_hit, Effect::explosion_large, Effect::engine_start}) {
        game.order({.effect = e});
    }
    game.order({.effect = Effect::engine_start, .kind = Kind::fade});
    game.order({.kind = Kind::stop_all});
    CHECK(backend.log == std::vector<std::string>{"effect 1", "effect 9", "effect 12", "effect 13", "effect 19",
                                                  "effect 28", "effect 30", "effect 31", "fade 31", "stop effects"});
}

TEST_CASE("game audio: the jingle of the science room does not come again with the volume or a device (#1918)",
          "[audio]") {
    Recorder r;
    audio::GameAudio game(r, pick_second);
    game.follow_screen("science");
    REQUIRE(r.started == std::vector<int>{117});
    for (int n = 0; n < 5; ++n) {
        game.follow_screen("science");
        game.tick();
    }
    REQUIRE(r.started == std::vector<int>{117, 2});
    game.set_volumes(0, 100);
    game.set_volumes(50, 100);
    CHECK(r.started == std::vector<int>{117, 2, 2});
    r.playing = false;  // the device went, another one comes
    game.device_came();
    CHECK(r.started == std::vector<int>{117, 2, 2, 2});
    game.follow_screen("science");  // the same scene goes on
    CHECK(r.started.size() == 4);
    // The next one has its jingle, and in the middle of it the volume begins it anew.
    game.follow_screen("galaxy-map");
    game.follow_screen("science");
    CHECK(r.started.back() == 117);
    const std::size_t before = r.started.size();
    game.set_volumes(0, 100);
    game.set_volumes(50, 100);
    CHECK(r.started.size() == before + 1);
    CHECK(r.started.back() == 117);
}

TEST_CASE("game audio: clicks and effects are switched off apart from each other (#1873)", "[audio]") {
    Recorder rec;
    audio::GameAudio game(rec, pick_second);
    CHECK(audio::group_of_entry(41) == audio::SoundGroup::clicks);
    CHECK(audio::group_of_entry(40) == audio::SoundGroup::clicks);
    CHECK(audio::group_of_entry(24) == audio::SoundGroup::effects);
    CHECK(audio::group_of_entry(51) == audio::SoundGroup::effects);  // the call of a new turn
    game.set_volumes({.music = 100, .effects = 50, .clicks = 0, .films = 100});
    game.effect(Effect::click);
    game.effect(Effect::button);
    CHECK(rec.log.empty());
    game.effect(Effect::explosion_small);
    CHECK(rec.log == std::vector<std::string>{"effect 24"});
    game.set_volumes({.music = 100, .effects = 0, .clicks = 50, .films = 100});
    game.effect(Effect::explosion_small);
    game.effect(Effect::click);
    CHECK(rec.log.back() == "effect 41");
    CHECK(rec.log.size() == 2);
}

TEST_CASE("game audio: the volume over all scales the others and silences none by rounding (#1873)", "[audio]") {
    const audio::Volumes own{.music = 100, .effects = 50, .clicks = 1, .films = 0};
    CHECK(own.within(100) == own);
    CHECK(own.within(50) == audio::Volumes{.music = 50, .effects = 25, .clicks = 1, .films = 0});
    CHECK(own.within(0) == audio::Volumes{.music = 0, .effects = 0, .clicks = 0, .films = 0});
    CHECK(audio::Volumes{.music = 140, .effects = -3, .clicks = 5, .films = 5}.within(100) ==
          audio::Volumes{.music = 100, .effects = 0, .clicks = 5, .films = 5});
}

TEST_CASE("game audio: with all pieces each one has its turn, and none comes twice in a row (#1882)", "[audio]") {
    Recorder r;
    r.one_shot_ticks = 2;
    r.missing = {120};  // not in this copy of the game
    audio::GameAudio game(r, 7U);
    game.set_all_tracks(true);
    game.follow_screen("galaxy-map");
    for (int n = 0; n < 400; ++n) {
        game.follow_screen(n % 3 == 0 ? "colony" : "galaxy-map");
        game.tick();
    }
    REQUIRE(r.started.size() >= 52);
    CHECK(std::ranges::adjacent_find(r.started) == r.started.end());
    for (const std::size_t round : {std::size_t{0}, std::size_t{26}}) {
        const auto from = r.started.begin() + static_cast<std::ptrdiff_t>(round);
        const std::set<int> heard(from, from + 26);
        CHECK(heard.size() == 26);
        CHECK_FALSE(heard.contains(117));  // the jingle
        CHECK_FALSE(heard.contains(120));
    }
    CHECK(r.log.back().ends_with("once"));
    // A battle and a talk have their own; the map goes on with the mixed order.
    game.follow_screen("tactical");
    CHECK(r.log.back().ends_with("loop"));
    CHECK(r.started.back() >= 4);
    CHECK(r.started.back() <= 6);
    game.follow_screen("audience", 3);
    CHECK(r.log.back() == "music 103 loop");
    game.follow_screen("galaxy-map");
    CHECK(r.log.back().ends_with("once"));
    // No device: one try, and no more until one comes.
    r.fail = true;
    r.playing = false;
    game.tick();
    const std::size_t tries = r.started.size();
    for (int n = 0; n < 20; ++n) {
        game.tick();
    }
    CHECK(r.started.size() == tries);
    r.fail = false;
    game.device_came();
    CHECK(game.current_track() != 0);
}

TEST_CASE("game audio: the switch between the original's music and all pieces is heard at once (#1882)", "[audio]") {
    Recorder r;
    audio::GameAudio game(r, 3U);
    game.set_all_tracks(false);
    CHECK(r.log.empty());
    game.follow_screen("galaxy-map");
    CHECK(r.log.back().ends_with("loop"));
    game.set_all_tracks(true);
    CHECK(r.log.back().ends_with("once"));
    game.set_all_tracks(false);
    CHECK(r.log.back().ends_with("loop"));
    CHECK(r.started.back() <= 3);
    CHECK(r.started.size() == 3);
    game.follow_screen("tactical");
    game.set_all_tracks(true);  // in a battle nothing changes
    CHECK(r.started.size() == 4);
}

TEST_CASE("game audio: another piece on demand, and the screens go on choosing (#1882)", "[audio]") {
    Recorder r;
    audio::GameAudio game(r, 11U);
    game.next_track();  // nothing is wanted yet
    CHECK(r.log.empty());
    const auto next = [&] {
        const int before = r.started.back();
        game.next_track();
        CHECK(r.started.back() != before);
        return r.started.back();
    };
    game.follow_screen("galaxy-map");
    for (int n = 0; n < 20; ++n) {
        CHECK(next() <= 3);
        CHECK(r.log.back().ends_with("loop"));
    }
    game.follow_screen("tactical");
    for (int n = 0; n < 20; ++n) {
        const int track = next();
        CHECK(track >= 4);
        CHECK(track <= 6);
    }
    game.follow_screen("ship-design");
    CHECK(r.started.back() == 8);
    static_cast<void>(next());  // this screen has one piece only: any other
    const std::size_t before = r.started.size();
    game.follow_screen("ship-design");
    CHECK(r.started.size() == before);
    game.follow_screen("science");
    CHECK(r.started.back() == 117);
    CHECK(next() <= 3);  // the jingle gives way to the music after it
    game.tick();
    CHECK(r.started.back() <= 3);
    game.follow_screen("video");
    const std::size_t at_film = r.started.size();
    game.next_track();
    game.set_volumes(0, 100);
    game.follow_screen("galaxy-map");
    game.next_track();
    CHECK(r.started.size() == at_film);
}

TEST_CASE("game audio: the backend hears of a place only when the Remake wants it (#1979)", "[audio][classic]") {
    const audio::EffectOrder shot{
        .effect = Effect::rifle_1, .spot = audio::EffectSpot{10, 20}, .place = audio::EffectPlace{.across = -40}};
    Recorder classic;
    audio::GameAudio plain(classic, pick_second);  // as it is without a word of the settings
    plain.order(shot);
    CHECK(classic.log == std::vector<std::string>{"effect 1"});
    Recorder remake;
    audio::GameAudio game(remake, pick_second);
    game.set_places(true);
    game.order(shot);
    game.effect(Effect::click);  // no place
    game.order({.effect = Effect::rifle_1, .kind = audio::EffectOrder::Kind::fade});
    CHECK(remake.log == std::vector<std::string>{"placed -40", "effect 1", "effect 41", "fade 1"});
}

TEST_CASE("game audio: a piece that is not there never takes the place of one that plays (#2168)", "[audio]") {
    for (const bool battle : {false, true}) {
        CAPTURE(battle);
        const int first = battle ? 4 : 1;
        const auto one = static_cast<audio::TrackId>(first);
        const auto two = static_cast<audio::TrackId>(first + 1);
        const auto three = static_cast<audio::TrackId>(first + 2);
        Recorder r;
        r.missing = {two};
        audio::GameAudio game(r, pick_second);  // the screen would choose the missing one
        game.set_stand_ins(true);
        game.follow_screen(battle ? "tactical" : "galaxy-map");
        CHECK(r.started == std::vector<int>{three});
        for (int n = 0; n < 6; ++n) {
            game.next_track();
        }
        CHECK(std::ranges::count(r.started, int{two}) == 0);
        CHECK(r.started.size() == 7);  // the two that are there take turns
        r.missing = {two, one == game.current_track() ? three : one};
        game.next_track();
        CHECK(r.started.size() == 7);  // no other one: it goes on
        CHECK(game.current_track() != 0);
    }
}

TEST_CASE("game audio: Classic keeps its choice, also when that piece is missing (#2168)", "[audio][classic]") {
    for (const bool battle : {false, true}) {
        CAPTURE(battle);
        const int two = battle ? 5 : 2;
        Recorder r;
        r.missing = {two};
        audio::GameAudio game(r, pick_second);
        game.follow_screen(battle ? "tactical" : "galaxy-map");
        CHECK(r.started == std::vector<int>{two});
    }
}
