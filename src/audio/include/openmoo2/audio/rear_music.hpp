// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Music in stereo for 5.1 and 7.1 speakers (#1879, Remake, only when the player wants it): in front it stays as it is,
// from behind comes a soft copy, a little later and with less treble, so that the music still seems to stand in front.
//
// It belongs to the thread of the sound card: process() neither allocates nor waits nor logs.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace openmoo2::audio {

class RearMusic {
public:
    static constexpr std::uint32_t kRate = 48000;
    static constexpr std::size_t kLater = 720;  // frames: 15 ms, too short to be heard as an echo

    // `stereo` has two samples for each frame, `out` 6 or 8 of them (channels_of). The middle and the speaker for deep
    // sounds stay silent.
    void process(std::span<const float> stereo, std::span<float> out, std::size_t channels) noexcept;

private:
    std::array<float, 2 * kLater> line_{};  // what is on its way to the rear
    std::array<float, 2> soft_{};           // the low-pass of each side
    std::size_t at_ = 0;
};

}  // namespace openmoo2::audio
