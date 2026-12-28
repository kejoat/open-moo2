// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// An effect that comes from its place in the picture (#1979, Remake): left and right by the loudness of the two sides,
// quieter beyond the edge. Mild on purpose: a battle is seen from above, all of it lies in front of the player.
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/audio/stream.hpp"

namespace openmoo2::audio {

// How loud each side is. In the middle both are 1, as without a place; the power of both together stays the same from
// edge to edge and gets less only with the distance.
struct SideGains {
    float left = 1.0F;
    float right = 1.0F;
};
[[nodiscard]] SideGains gains_at(const EffectPlace& place) noexcept;

// What a player listens with who hears sounds from their place. More speakers follow (#1879).
enum class Listening : std::uint8_t { speakers, headphones };

// With headphones, worked out by a library (#1878): the direction around the head in degrees, 0 = straight ahead, 90 =
// at the right ear, and how loud. The field lies in front; only what is far beyond a side goes a little to the back.
struct HeadPlace {
    float degrees = 0.0F;
    float loud = 1.0F;
};
[[nodiscard]] HeadPlace head_place(const EffectPlace& place) noexcept;

// The sound as one point: one channel of floating point at the same rate, the mean of the sides of a stereo sound.
[[nodiscard]] std::vector<float> point_sound(std::span<const std::uint8_t> samples, const PcmFormat& format);

// The sound for two speakers, as floating point at the same rate. A stereo sound becomes one point: the mean of its
// sides.
[[nodiscard]] std::vector<float> placed_sound(std::span<const std::uint8_t> samples, const PcmFormat& format,
                                              const SideGains& gains);

}  // namespace openmoo2::audio
