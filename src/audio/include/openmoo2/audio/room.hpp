// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The echo of the room in which a sound is heard (#1880, Remake, only when the player wants it): which room a screen
// is, what sounds in it, and what it does to a sound. Our own values.
#include <cstdint>
#include <optional>
#include <string_view>

#include "openmoo2/audio/game_audio.hpp"

namespace openmoo2::audio {

// The room of a screen (ui::Screen::name()); nullopt = a box, the room stays. The bridge: battles, the map, the lists;
// the hall: the council and those who talk to the player; the planet: landings and battles on the ground; none: films.
[[nodiscard]] std::optional<Room> room_of_screen(std::string_view screen_name) noexcept;
// Whether a sound of this kind has an echo there. Clicks have one only in the hall, else every click would; music and
// films never.
[[nodiscard]] bool echoes(Room room, SoundGroup group) noexcept;

// What a room does, in the terms that echoes are described with; times in seconds, loudness as a factor.
struct RoomShape {
    float gain = 0.0F;          // of the whole echo; 0 = none
    float treble = 1.0F;        // how much of the treble comes back
    float decay = 1.0F;         // until it has gone down by 60 dB
    float decay_treble = 0.8F;  // the same for the treble, as a part of it
    float early = 0.0F;         // the first walls
    float early_delay = 0.0F;
    float late = 0.0F;  // the tail
    float late_delay = 0.0F;
    float density = 1.0F;
    float diffusion = 1.0F;
    // Deep tones hardly come back (#2294): the first walls answer them in step with the sound on the right and against
    // it on the left, so a whole battle leaned to one side.
    float bass = 0.2F;          // how much of them comes back
    float bass_below = 100.0F;  // and where they begin, in Hz
};
// `strength` from 0 (none) to 1.
[[nodiscard]] RoomShape shape_of(Room room, float strength) noexcept;

}  // namespace openmoo2::audio
