// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which music belongs to a screen and which sound to an action; the app's backend plays it.
#include "openmoo2/audio/game_audio.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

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

[[nodiscard]] bool is_background_track(TrackId t) noexcept {
    return t >= kBackgroundFirst && t < kBackgroundFirst + kBackgroundCount;
}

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

SoundGroup group_of_entry(std::uint8_t entry) noexcept {
    const bool click = entry == effect_entry(Effect::click) || entry == effect_entry(Effect::button);
    return click ? SoundGroup::clicks : SoundGroup::effects;
}

bool music_steps_back_for(std::uint8_t entry) noexcept {
    constexpr std::array kImportant{Effect::explosion_small, Effect::explosion_large, Effect::explosion_long,
                                    Effect::blast_8,         Effect::blast_20,        Effect::blast_25,
                                    Effect::blast_47,        Effect::monster_62,      Effect::monster_63,
                                    Effect::monster_64,      Effect::monster_65,      Effect::monster_66,
                                    Effect::boarding,        Effect::new_turn};
    return std::ranges::any_of(kImportant, [entry](Effect e) { return effect_entry(e) == entry; });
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
    if (name == "invader-room") {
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
    if (name == "council") {
        return MusicCue::council;
    }
    if (name == "tactical") {
        return MusicCue::combat;
    }
    if (name == "ship-design") {
        return MusicCue::ship_design;
    }
    if (name == "news") {
        return MusicCue::event;
    }
    if (name == "audience") {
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

void GameAudio::begin_again() {
    if (followed_) {  // the jingle of the screen is over: not once more
        if (const auto plan = plan_music(MusicCue::background, 0, pick_)) {
            start(*plan, MusicCue::background);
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
    if (cue == MusicCue::background && cue_ == MusicCue::background && is_background_track(track_) &&
        backend_.music_playing()) {
        return;  // the running background track is kept
    }
    if (const auto plan = plan_music(cue, theme, pick_)) {
        start(*plan, cue);
    }
}

void GameAudio::pass_screen(std::string_view screen_name, int theme) {
    if (const auto cue = cue_for_screen(screen_name)) {
        passed_ = Wish{*cue, theme};
        left_ = left_ || *cue != requested_;
    }
}

// The screen's cue; a box right after a film gets the background music.
void GameAudio::follow_screen(std::string_view screen_name, int theme) {
    std::optional<MusicCue> cue = cue_for_screen(screen_name);
    const bool left = std::exchange(left_, false);
    if (const auto passed = std::exchange(passed_, std::nullopt)) {
        if (!cue && passed->cue != MusicCue::silence) {
            cue = passed->cue;  // a box: the music of the screen that was in front for a moment before it
            theme = passed->theme;
        } else if (!cue) {
            after_film_ = true;
        } else if (cue == requested_ && left) {
            requested_ = MusicCue::silence;  // the same kind of screen anew, a battle after a battle: its music too
            cue_ = MusicCue::silence;
        }
    }
    if (!cue && after_film_) {
        OPENMOO2_LOG_DEBUG("audio", "music: background again after a film, screen {}", screen_name);
        cue = MusicCue::background;
    }
    if (cue) {
        after_film_ = *cue == MusicCue::silence;
        request_music(*cue, theme);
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
void GameAudio::effect(Effect e, int pitch) {
    const std::uint8_t entry = effect_entry(e);
    if (entry == 0 || volumes_.of(group_of_entry(entry)) == 0) {
        return;
    }
    OPENMOO2_LOG_DEBUG("audio", "effect: {} (entry {})", effect_name(e), entry);
    backend_.play_effect(entry, pitch);
}

// An effect order of a screen: play, fade or stop all.
void GameAudio::order(const EffectOrder& o) {
    switch (o.kind) {
        case EffectOrder::Kind::play:
            effect(o.effect, o.pitch);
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
    if (pending_follow_ && volumes_.music > 0 && !backend_.music_playing()) {
        pending_follow_ = false;
        followed_ = true;
        if (const auto plan = plan_music(MusicCue::background, 0, pick_)) {
            start(*plan, MusicCue::background);
        }
    }
}

}  // namespace openmoo2::audio
