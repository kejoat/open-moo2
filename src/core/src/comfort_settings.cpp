// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which comfort settings each mode really uses. The text form is in config_file.cpp.
#include "openmoo2/core/comfort_settings.hpp"

#include <algorithm>

namespace openmoo2 {

ComfortSettings effective_comfort_settings(const ComfortSettings& stored, bool classic) noexcept {
    if (!classic) {
        ComfortSettings s = stored;
        if (s.access.no_fades) {
            s.fade_speed = 0;
        }
        if (s.access.epilepsy) {  // the file takes more than the page offers; there a shield comes and goes too often
            constexpr int kFastest = 200;
            s.animation_speed = std::min(s.animation_speed, kFastest);
        }
        s.music_volume = volume_in_use(stored.music_volume, classic);
        s.effects_volume = volume_in_use(stored.effects_volume, classic);
        s.clicks_volume = volume_beside_effects(stored.clicks_volume, s.effects_volume);
        s.films_volume = volume_beside_effects(stored.films_volume, s.effects_volume);
        return s;
    }
    ComfortSettings s = default_comfort_settings();
    s.music_volume = volume_in_use(stored.music_volume, classic);
    s.effects_volume = volume_in_use(stored.effects_volume, classic);
    s.clicks_volume = s.films_volume = s.effects_volume;  // the original has two volumes
    s.sound_places = false;
    s.voice_volume = stored.voice_volume;
    s.skip_intro = stored.skip_intro;
    s.language = stored.language;
    s.language_chosen = stored.language_chosen;
    s.data_language = stored.data_language;
    s.data_language_told = stored.data_language_told;
    s.last_rules_classic = stored.last_rules_classic;
    s.last_rules_remake = stored.last_rules_remake;
    s.own_rules = stored.own_rules;      // kept, not used: Classic's window has no places
    s.build_lists = stored.build_lists;  // kept, not used: the switch is off
    s.widescreen = Widescreen::off;
    s.video_letterbox = false;
    s.pointer_moves = PointerMotion::never;  // Classic has the original's pointer, which stands still
    s.save_dir = stored.save_dir;
    s.monitor = stored.monitor;  // only the finished picture: Classic may have it (#307)
    s.game = stored.game;
    s.game.battle.half_fast = false;  // Classic has the original's two speeds (#2427)
    s.overlays = {};                  // Classic shows the original's pictures only
    s.comforts = ComfortFeatures::none();
    return s;
}

}  // namespace openmoo2
