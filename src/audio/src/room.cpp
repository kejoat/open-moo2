// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/audio/room.hpp"

#include <algorithm>

namespace openmoo2::audio {

std::optional<Room> room_of_screen(std::string_view screen_name) noexcept {
    // Also the rooms in which somebody of a campaign speaks (#1937).
    if (screen_name == "council" || screen_name == "audience" || screen_name == "invader-room" ||
        screen_name == "room-council" || screen_name == "room-audience" || screen_name == "room-invaders") {
        return Room::hall;
    }
    if (screen_name == "ground-combat" || screen_name == "landing") {
        return Room::planet;
    }
    if (const auto cue = cue_for_screen(screen_name)) {
        return *cue == MusicCue::silence ? Room::none : Room::bridge;
    }
    return std::nullopt;
}

bool echoes(Room room, SoundGroup group) noexcept {
    if (room == Room::none) {
        return false;
    }
    return group == SoundGroup::effects || (group == SoundGroup::clicks && room == Room::hall);
}

RoomShape shape_of(Room room, float strength) noexcept {
    RoomShape out;
    switch (room) {
        case Room::none:
            return out;
        case Room::bridge:  // small, metal walls
            out = {.gain = 0.40F,
                   .treble = 0.8F,
                   .decay = 0.6F,
                   .decay_treble = 1.1F,
                   .early = 0.8F,
                   .early_delay = 0.004F,
                   .late = 1.0F,
                   .late_delay = 0.009F,
                   .density = 0.35F,
                   .diffusion = 0.7F};
            break;
        case Room::hall:  // large, high, stone
            out = {.gain = 0.30F,
                   .treble = 0.6F,
                   .decay = 2.4F,
                   .decay_treble = 0.6F,
                   .early = 0.4F,
                   .early_delay = 0.022F,
                   .late = 1.1F,
                   .late_delay = 0.03F,
                   .density = 1.0F,
                   .diffusion = 1.0F};
            break;
        case Room::planet:  // open air: little comes back, late and dull
            out = {.gain = 0.30F,
                   .treble = 0.35F,
                   .decay = 1.3F,
                   .decay_treble = 0.4F,
                   .early = 0.25F,
                   .early_delay = 0.11F,
                   .late = 0.45F,
                   .late_delay = 0.08F,
                   .density = 1.0F,
                   .diffusion = 0.4F};
            break;
    }
    out.gain *= std::clamp(strength, 0.0F, 1.0F);
    return out;
}

}  // namespace openmoo2::audio
