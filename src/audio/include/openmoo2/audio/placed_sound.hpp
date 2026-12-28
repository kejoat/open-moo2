// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// An effect that comes from its place in the picture (#1979, Remake): left and right by the loudness of the two sides,
// quieter beyond the edge. Mild on purpose: a battle is seen from above, all of it lies in front of the player.
#include <cstddef>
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

// What a player listens with who hears sounds from their place: two speakers, headphones, or more speakers (#1879).
// `by_device` is a wish only: as many as the device has.
enum class Listening : std::uint8_t { speakers, headphones, surround_51, surround_71, by_device };
// What a wish comes to on a device with so many channels. More speakers than it has are never played.
[[nodiscard]] Listening listening_on(Listening wish, int channels) noexcept;
// The channels of the finished sound, in the order that SDL and OpenAL Soft share: the two in front, the middle, the
// one for deep sounds, the two behind, and with 7.1 the two beside.
[[nodiscard]] std::size_t channels_of(Listening how) noexcept;

// With headphones, worked out by a library (#1878): the direction around the head in degrees, 0 = straight ahead, 90 =
// at the right ear, and how loud. The field lies in front; only what is far beyond a side goes a little to the back.
struct HeadPlace {
    float degrees = 0.0F;
    float loud = 1.0F;
};
[[nodiscard]] HeadPlace head_place(const EffectPlace& place) noexcept;
// The same for speakers around the player (#1879): the picture reaches from a little beside the one front speaker to a
// little beside the other, what is beyond its edge comes from the sides.
[[nodiscard]] HeadPlace ring_place(const EffectPlace& place) noexcept;

// What the speaker for deep sounds gets of a blast (#1879): the part below about 110 Hz, at the same rate.
[[nodiscard]] std::vector<float> deep_part(std::span<const float> samples, std::uint32_t rate);

// The sound as one point: one channel of floating point at the same rate, the mean of the sides of a stereo sound.
[[nodiscard]] std::vector<float> point_sound(std::span<const std::uint8_t> samples, const PcmFormat& format);

// The sound for two speakers, as floating point at the same rate. A stereo sound becomes one point: the mean of its
// sides.
[[nodiscard]] std::vector<float> placed_sound(std::span<const std::uint8_t> samples, const PcmFormat& format,
                                              const SideGains& gains);

}  // namespace openmoo2::audio
