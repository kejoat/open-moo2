// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which music belongs to a screen and which sound to an action; the app's backend plays it.
#include "openmoo2/audio/game_audio.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <utility>

#include "openmoo2/audio/room.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::audio {
namespace {

// Track numbers by their use.
constexpr TrackId kBackgroundFirst = 1;  // STREAM.LBX 1-3
constexpr TrackId kBackgroundCount = 3;
constexpr TrackId kCombatFirst = 4;  // STREAM.LBX 4-6
constexpr TrackId kCombatCount = 3;
constexpr TrackId kShipDesignTrack = 8;     // STREAM.LBX 8
constexpr TrackId kGroundCombatTrack = 10;  // STREAM.LBX 10
constexpr TrackId kScienceTrack = 117;      // STREAMHD.LBX 17
constexpr TrackId kEventTrack = 118;        // STREAMHD.LBX 18
constexpr TrackId kCouncilTrack = 119;      // STREAMHD.LBX 19
constexpr TrackId kAntaranTrack = 120;      // STREAMHD.LBX 20
constexpr int kThemeFirst = 1;              // STREAMHD.LBX 1-13 = race themes, 14-16 = generic themes
constexpr int kThemeLast = 16;

// Effect names for the log, in the order of audio::Effect.
struct EffectInfo {
    std::uint8_t entry;
    std::string_view name;
};
// Entry numbers of SOUND.LBX as the original's call sites pass them (docs/re/game-audio.md).
constexpr std::array<EffectInfo, 54> kEffects{{
    {41, "click"},
    {40, "button"},
    {51, "new-turn"},
    {54, "main-menu-button"},
    {41, "select-ship-or-star"},
    {24, "explosion-small"},
    {30, "explosion-large"},
    {38, "beam-hit-shield"},
    {32, "missile-launch"},
    {31, "engine-start"},
    {55, "teleport"},
    {67, "boarding"},
    {52, "retreat"},
    {58, "colony-landing"},
    {57, "colony-touchdown"},
    {33, "volume-sample"},
    {1, "rifle-1"},
    {9, "rifle-9"},
    {12, "rifle-12"},
    {13, "rifle-13"},
    {19, "rifle-19"},
    {28, "ground-hit"},
    {29, "beam-hit-hull"},
    {2, "beam-2"},
    {5, "beam-5"},
    {11, "beam-11"},
    {14, "beam-14"},
    {15, "beam-15"},
    {18, "beam-18"},
    {21, "beam-21"},
    {22, "beam-22"},
    {23, "beam-23"},
    {59, "launch-59"},
    {60, "launch-60"},
    {61, "launch-61"},
    {4, "field-4"},
    {43, "explosion-long"},
    {8, "blast-8"},
    {20, "blast-20"},
    {25, "blast-25"},
    {47, "blast-47"},
    {62, "monster-62"},
    {63, "monster-63"},
    {64, "monster-64"},
    {65, "monster-65"},
    {66, "monster-66"},
    {3, "device-3"},
    {10, "device-10"},
    {27, "device-27"},
    {68, "device-68"},
    {53, "menu-monitor-moves"},
    {54, "menu-monitor-stops"},
    {42, "beam-back-at-shield"},
    {0, "?"},
}};

// A small generator of its own: the music's choice never touches the game's random numbers.
[[nodiscard]] std::function<unsigned(unsigned)> default_pick(std::uint32_t seed) {
    auto state = std::make_shared<std::uint32_t>(seed == 0 ? 1U : seed);
    return [state](unsigned n) -> unsigned {
        *state = *state * 1664525U + 1013904223U;
        return n == 0 ? 0U : (*state >> 8) % n;
    };
}

// Every piece of the game but the short jingle of the science room.
constexpr std::array<TrackId, 27> kAllTracks{1,   2,   3,   4,   5,   6,   8,   10,  101, 102, 103, 104, 105, 106,
                                             107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 118, 119, 120};

}  // namespace

std::uint8_t effect_entry(Effect e) noexcept {
    const auto i = static_cast<std::size_t>(e);
    return i < kEffects.size() ? kEffects[i].entry : std::uint8_t{0};
}

std::string_view effect_name(Effect e) noexcept {
    const auto i = static_cast<std::size_t>(e);
    return i < kEffects.size() ? kEffects[i].name : std::string_view{"?"};
}

Volumes Volumes::within(int master) const noexcept {
    const int all = std::clamp(master, 0, 100);
    const auto scaled = [all](int percent) {
        const int own = std::clamp(percent, 0, 100);
        return own == 0 || all == 0 ? 0 : std::max(1, (own * all + 50) / 100);
    };
    return {scaled(music), scaled(effects), scaled(clicks), scaled(films)};
}

int Volumes::of(SoundGroup group) const noexcept {
    switch (group) {
        case SoundGroup::music:
            return music;
        case SoundGroup::effects:
            return effects;
        case SoundGroup::clicks:
            return clicks;
        case SoundGroup::films:
            return films;
    }
    return effects;
}

EffectPlace place_in_picture(int x, int y, int width, int height) noexcept {
    const auto percent = [](int at, int size) {
        const int half = std::max(size / 2, 1);
        return (at - half) * 100 / half;
    };
    const int across = percent(x, width);
    const int down = percent(y, height);
    return {.across = across, .away = std::max({0, std::abs(across) - 100, std::abs(down) - 100})};
}

SoundGroup group_of_entry(std::uint8_t entry) noexcept {
    const bool click = entry == effect_entry(Effect::click) || entry == effect_entry(Effect::button);
    return click ? SoundGroup::clicks : SoundGroup::effects;
}

bool is_blast(std::uint8_t entry) noexcept {
    constexpr std::array kBlasts{Effect::explosion_small, Effect::explosion_large, Effect::explosion_long,
                                 Effect::blast_8,         Effect::blast_20,        Effect::blast_25,
                                 Effect::blast_47,        Effect::monster_62,      Effect::monster_63,
                                 Effect::monster_64,      Effect::monster_65,      Effect::monster_66};
    return std::ranges::any_of(kBlasts, [entry](Effect e) { return effect_entry(e) == entry; });
}

bool music_steps_back_for(std::uint8_t entry) noexcept {
    return is_blast(entry) || entry == effect_entry(Effect::boarding) || entry == effect_entry(Effect::new_turn);
}

std::string_view cue_name(MusicCue c) noexcept {
    switch (c) {
        case MusicCue::silence:
            return "silence";
        case MusicCue::background:
            return "background";
        case MusicCue::combat:
            return "combat";
        case MusicCue::ship_design:
            return "ship-design";
        case MusicCue::ground_combat:
            return "ground-combat";
        case MusicCue::science:
            return "science";
        case MusicCue::event:
            return "event";
        case MusicCue::council:
            return "council";
        case MusicCue::antaran_room:
            return "antaran-room";
        case MusicCue::diplomacy:
            return "diplomacy";
    }
    return "?";
}

std::optional<MusicPlan> plan_music(MusicCue cue, int theme, const std::function<unsigned(unsigned)>& pick) {
    switch (cue) {
        case MusicCue::silence:
            return std::nullopt;
        case MusicCue::background:
            return MusicPlan{static_cast<TrackId>(kBackgroundFirst + pick(kBackgroundCount)), true, false};
        case MusicCue::combat:
            return MusicPlan{static_cast<TrackId>(kCombatFirst + pick(kCombatCount)), true, false};
        case MusicCue::ship_design:
            return MusicPlan{kShipDesignTrack, true, false};
        case MusicCue::ground_combat:
            return MusicPlan{kGroundCombatTrack, true, false};
        case MusicCue::science:
            return MusicPlan{kScienceTrack, false, true};
        case MusicCue::event:
            return MusicPlan{kEventTrack, true, false};
        case MusicCue::council:
            return MusicPlan{kCouncilTrack, true, false};
        case MusicCue::antaran_room:
            return MusicPlan{kAntaranTrack, true, false};
        case MusicCue::diplomacy: {
            // No known theme (0 or out of range): one of the three generic themes, as the original does for an empire
            // without a standard race.
            const int t = theme >= kThemeFirst && theme <= kThemeLast ? theme : static_cast<int>(14 + pick(3));
            return MusicPlan{static_cast<TrackId>(kFirstHdTrack - 1 + t), true, false};
        }
    }
    return std::nullopt;
}

std::optional<MusicCue> cue_for_screen(std::string_view name) noexcept {
    // "turn-battles" stands in for the map while a turn runs; "hand-over" can be the first screen of a loaded game.
    constexpr std::array<std::string_view, 21> kBackground{"main-menu",
                                                           "new-game-options",
                                                           "race-select",
                                                           "ruler-name",
                                                           "home-star-prompt",
                                                           "banner-select",
                                                           "custom-race",
                                                           "rules",
                                                           "rules-change",
                                                           "galaxy-map",
                                                           "colony",
                                                           "colonies-list",
                                                           "planets-list",
                                                           "fleets",
                                                           "fleet-panel",
                                                           "build",
                                                           "races",
                                                           "report",
                                                           "next-player",
                                                           "turn-battles",
                                                           "hand-over"};
    for (const std::string_view n : kBackground) {
        if (n == name) {
            return MusicCue::background;
        }
    }
    if (name == "leaders") {
        return MusicCue::background;
    }
    if (name == "video" || name == "event-clip") {  // the small films of events go through the same player
        return MusicCue::silence;
    }
    // The rooms in which somebody of a campaign speaks have the music of the real ones (#1937).
    if (name == "invader-room" || name == "room-invaders") {
        return MusicCue::antaran_room;
    }
    // After a clip the original starts a random background track again (the video player's last step); the screens that
    // follow the ending clips keep it.
    if (name == "score" || name == "hall-of-fame") {
        return MusicCue::background;
    }
    if (name == "ground-combat") {
        return MusicCue::ground_combat;
    }
    if (name == "council" || name == "room-council") {
        return MusicCue::council;
    }
    if (name == "tactical") {
        return MusicCue::combat;
    }
    if (name == "ship-design") {
        return MusicCue::ship_design;
    }
    if (name == "news" || name == "room-news") {
        return MusicCue::event;
    }
    if (name == "audience" || name == "room-audience") {
        return MusicCue::diplomacy;
    }
    if (name == "research-advisor" || name == "science") {  // the box over the map leaves the music alone
        return MusicCue::science;
    }
    return std::nullopt;  // popups and boxes (star-system-popup, confirm-box, notice-box, settings): music goes on
}

GameAudio::GameAudio(AudioBackend& backend, std::uint32_t seed) : backend_(backend), pick_(default_pick(seed)) {}

GameAudio::GameAudio(AudioBackend& backend, std::function<unsigned(unsigned)> pick)
    : backend_(backend), pick_(std::move(pick)) {}

void GameAudio::set_volumes(const Volumes& volumes) {
    const bool was_on = volumes_.music > 0;
    volumes_ = volumes.within(100);
    OPENMOO2_LOG_DEBUG("audio", "volumes: music {} %, effects {} %, clicks {} %, films {} %", volumes_.music,
                       volumes_.effects, volumes_.clicks, volumes_.films);
    if (was_on && volumes_.music == 0) {
        if (track_ != 0) {
            backend_.stop_music();
        }
        track_ = 0;
        pending_follow_ = false;
    } else if (!was_on && volumes_.music > 0) {
        begin_again();
    }
}

TrackId GameAudio::draw_track() {
    if (to_come_.empty()) {
        std::ranges::copy_if(kAllTracks, std::back_inserter(to_come_),
                             [this](TrackId t) { return backend_.has_track(t); });
        for (std::size_t i = to_come_.size(); i > 1; --i) {
            std::swap(to_come_[i - 1], to_come_[pick_(static_cast<unsigned>(i))]);
        }
        if (to_come_.size() > 1 && to_come_.back() == track_) {
            std::swap(to_come_.back(), to_come_.front());  // not the same one twice in a row
        }
    }
    if (to_come_.empty()) {
        return 0;
    }
    const TrackId track = to_come_.back();
    to_come_.pop_back();
    return track;
}

std::optional<MusicPlan> GameAudio::plan(MusicCue cue, int theme) {
    if (cue == MusicCue::background && all_tracks_) {
        if (const TrackId track = draw_track(); track != 0) {
            return MusicPlan{.track = track, .loop = false, .then_background = false};
        }
    }
    std::optional<MusicPlan> planned = plan_music(cue, theme, pick_);
    const bool few = cue == MusicCue::background || cue == MusicCue::combat;
    if (planned && few && stand_ins_ &&
        !backend_.has_track(planned->track)) {  // not in this copy of the game: the next one
        const std::vector<TrackId> others = cue == MusicCue::background
                                                ? other_pieces(kBackgroundFirst, kBackgroundCount, planned->track)
                                                : other_pieces(kCombatFirst, kCombatCount, planned->track);
        if (!others.empty()) {
            planned->track = others.front();
        }
    }
    return planned;
}

std::vector<TrackId> GameAudio::other_pieces(TrackId first, TrackId count, TrackId of) const {
    const unsigned from = of >= first && of < first + count ? static_cast<unsigned>(of - first) + 1U : 0U;
    std::vector<TrackId> out;
    for (unsigned i = 0; i < static_cast<unsigned>(count); ++i) {
        const auto track = static_cast<TrackId>(first + (from + i) % static_cast<unsigned>(count));
        if (track != of && (!stand_ins_ || backend_.has_track(track))) {
            out.push_back(track);
        }
    }
    return out;
}

void GameAudio::set_all_tracks(bool all) {
    if (all == all_tracks_) {
        return;
    }
    all_tracks_ = all;
    to_come_.clear();
    if (cue_ == MusicCue::background && track_ != 0) {
        next_track();
    }
}

void GameAudio::next_track() {
    if (volumes_.music == 0 || requested_ == MusicCue::silence) {
        return;
    }
    if (cue_ == MusicCue::science && pending_follow_) {  // what would follow the jingle
        followed_ = true;
        cue_ = MusicCue::background;
    }
    MusicPlan next{.track = 0, .loop = true, .then_background = false};
    const bool everyday = cue_ == MusicCue::background;
    if ((everyday && !all_tracks_) || cue_ == MusicCue::combat) {
        const TrackId first = everyday ? kBackgroundFirst : kCombatFirst;
        const TrackId count = everyday ? kBackgroundCount : kCombatCount;
        // Another one; with stand-ins only one that can be played, and without one the running piece goes on.
        const std::vector<TrackId> others = other_pieces(first, count, track_);
        next.track = others.empty() ? TrackId{0} : others[pick_(static_cast<unsigned>(others.size()))];
    } else {
        next.track = draw_track();
        if (next.track == track_) {
            next.track = draw_track();
        }
        next.loop = !everyday;
    }
    if (next.track != 0) {
        start(next, cue_);
    }
}

void GameAudio::begin_again() {
    if (followed_) {  // the jingle of the screen is over: not once more
        if (const auto next = plan(MusicCue::background, 0)) {
            start(*next, MusicCue::background);
        }
        return;
    }
    const MusicCue wanted = requested_;
    requested_ = MusicCue::silence;  // forces the cue to be applied again
    request_music(wanted, theme_);
}

// Starts the planned track, unless it is playing already.
void GameAudio::start(const MusicPlan& plan, MusicCue cue) {
    if (cue_ == cue && track_ == plan.track && backend_.music_playing()) {
        return;
    }
    OPENMOO2_LOG_INFO("audio", "music: cue {} -> track {}{}", cue_name(cue), plan.track, plan.loop ? " (loop)" : "");
    if (backend_.start_music(plan.track, plan.loop)) {
        track_ = plan.track;
    } else {
        track_ = 0;
        OPENMOO2_LOG_DEBUG("audio", "music track {} not available", plan.track);
    }
    cue_ = cue;
    pending_follow_ = plan.then_background && track_ != 0;
}

// Takes a screen's wish; applied only when it changes something.
void GameAudio::request_music(MusicCue cue, int theme) {
    if (cue == requested_ && (cue != MusicCue::diplomacy || theme == theme_)) {
        return;
    }
    requested_ = cue;
    theme_ = theme;
    followed_ = false;
    OPENMOO2_LOG_TRACE("audio", "music asked: cue {}, theme {}", cue_name(cue), theme);
    if (volumes_.music == 0) {
        return;  // remembered, applied when the music volume rises above 0
    }
    if (cue == MusicCue::silence) {
        backend_.stop_music();
        OPENMOO2_LOG_INFO("audio", "music: stopped");
        track_ = 0;
        cue_ = MusicCue::silence;
        pending_follow_ = false;
        return;
    }
    if (cue == MusicCue::background && cue_ == MusicCue::background && track_ != 0 && backend_.music_playing()) {
        return;  // the running background track is kept
    }
    if (const auto next = plan(cue, theme)) {
        start(*next, cue);
    }
}

namespace {
// Its music, or its silence, ends with it: a film, and a room in which somebody of a campaign speaks (#1937).
bool own_music(std::string_view screen_name) noexcept {
    return cue_for_screen(screen_name) == MusicCue::silence || screen_name.starts_with("room-");
}
}  // namespace

void GameAudio::pass_screen(std::string_view screen_name, int theme) {
    if (const auto cue = cue_for_screen(screen_name)) {
        passed_ = Wish{*cue, theme, own_music(screen_name)};
        left_ = left_ || *cue != requested_;
    }
    if (const auto room = room_of_screen(screen_name)) {
        passed_room_ = room;
    }
}

// The screen's cue; a box right after a film gets the background music.
void GameAudio::follow_screen(std::string_view screen_name, int theme) {
    const std::optional<Room> behind = std::exchange(passed_room_, std::nullopt);
    std::optional<Room> room = room_of_screen(screen_name);
    if (!room) {  // a box: the room of the screen behind it, which was in front for a moment only
        room = behind.value_or(room_);
        if (*room == Room::none) {
            room = Room::bridge;  // after a film
        }
    }
    if (*room != room_) {
        room_ = *room;
        if (rooms_) {
            backend_.enter_room(room_);
        }
    }
    std::optional<MusicCue> cue = cue_for_screen(screen_name);
    const bool left = std::exchange(left_, false);
    if (const auto passed = std::exchange(passed_, std::nullopt)) {
        if (!cue && !passed->alone) {
            cue = passed->cue;  // a box: the music of the screen that was in front for a moment before it
            theme = passed->theme;
        } else if (!cue) {
            alone_ended_ = true;
        } else if (cue == requested_ && left) {
            requested_ = MusicCue::silence;  // the same kind of screen anew, a battle after a battle: its music too
            cue_ = MusicCue::silence;
        }
    }
    if (!cue && alone_ended_) {
        OPENMOO2_LOG_DEBUG("audio", "music: background again after a film or a room, screen {}", screen_name);
        cue = MusicCue::background;
    }
    if (cue) {
        alone_ended_ = own_music(screen_name);
        request_music(*cue, theme);
    }
}

void GameAudio::set_rooms(bool on) {
    if (on != rooms_) {
        rooms_ = on;
        backend_.enter_room(on ? room_ : Room::none);
    }
}

void GameAudio::device_came() {
    // A track can be asked for and not play: it waited for the end of another one, and then there was no device.
    if (volumes_.music == 0 || (track_ != 0 && backend_.music_playing()) || requested_ == MusicCue::silence) {
        return;
    }
    OPENMOO2_LOG_INFO("audio", "a sound device came: the music is tried again");
    begin_again();
}

// Plays one effect unless its kind is off.
void GameAudio::effect(Effect e, int pitch, const std::optional<EffectPlace>& place) {
    const std::uint8_t entry = effect_entry(e);
    if (entry == 0 || volumes_.of(group_of_entry(entry)) == 0) {
        return;
    }
    OPENMOO2_LOG_DEBUG("audio", "effect: {} (entry {})", effect_name(e), entry);
    if (places_ && place) {
        OPENMOO2_LOG_DEBUG("audio", "effect {}: from {} % across, {} % away", entry, place->across, place->away);
        backend_.play_effect_at(entry, pitch, *place);
        return;
    }
    backend_.play_effect(entry, pitch);
}

// An effect order of a screen: play, fade or stop all.
void GameAudio::order(const EffectOrder& o) {
    switch (o.kind) {
        case EffectOrder::Kind::play:
            effect(o.effect, o.pitch, o.place);
            break;
        case EffectOrder::Kind::fade:
            OPENMOO2_LOG_DEBUG("audio", "effect: {} (entry {}) fades", effect_name(o.effect), effect_entry(o.effect));
            backend_.fade_effect(effect_entry(o.effect));
            break;
        case EffectOrder::Kind::stop_all:
            OPENMOO2_LOG_DEBUG("audio", "effects stop");
            backend_.stop_effects();
            break;
    }
}

// Feeds the backend; a finished one-shot track is followed by background music.
void GameAudio::tick() {
    backend_.tick();
    if (all_tracks_ && cue_ == MusicCue::background && track_ != 0 && volumes_.music > 0 && !backend_.music_playing()) {
        if (const auto next = plan(MusicCue::background, 0)) {
            start(*next, MusicCue::background);
        }
    }
    if (pending_follow_ && volumes_.music > 0 && !backend_.music_playing()) {
        pending_follow_ = false;
        followed_ = true;
        if (const auto next = plan(MusicCue::background, 0)) {
            start(*next, MusicCue::background);
        }
    }
}

}  // namespace openmoo2::audio
