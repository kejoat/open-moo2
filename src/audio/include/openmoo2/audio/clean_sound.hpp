// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A cleaner sound from the game's 8 bit samples (#1881, Remake, if the player wants it): 48,000 samples a second as
// floating point, worked out with a band-limited filter, so that nothing above the old rate's range is made up. Then
// the treble is turned down while it holds no more than the hiss of 8 bits; music and weapons keep theirs.
//
// Works on one sound from its beginning to its end, in pieces of any size, and a loop goes through without a seam.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/audio/stream.hpp"

namespace openmoo2::audio {

class CleanSound {
public:
    static constexpr std::uint32_t kRate = 48000;

    // `from`: 8 bit samples.
    explicit CleanSound(const PcmFormat& from);

    [[nodiscard]] PcmFormat format() const noexcept { return {kRate, from_.channels, SampleKind::f32}; }

    // Adds the finished sound of these samples to `out`. A few of the last ones wait for what comes after them.
    void feed(std::span<const std::uint8_t> samples, std::vector<float>& out);
    // The end of the sound: what still waits.
    void finish(std::vector<float>& out);

private:
    void work(std::vector<float>& out);
    [[nodiscard]] std::vector<float> weights(double cut) const;
    [[nodiscard]] float at(const std::vector<float>& weights, std::size_t channel, std::size_t first, std::size_t phase,
                           float part) const noexcept;
    [[nodiscard]] float without_hiss(std::size_t channel, float sample, float deep) noexcept;

    PcmFormat from_;
    std::size_t half_ = 0;  // the filter reaches so many samples to each side
    // Each kPhases + 1 rows of 2 * half_ weights: for the whole sound, and for what lies below the treble.
    std::vector<float> whole_;
    std::vector<float> deep_;
    std::vector<float> waiting_;  // frames, interleaved; the first one belongs to the filter's left end
    std::uint64_t place_ = 0;     // of the next finished frame after waiting_[half_ - 1], in 1/kRate of a frame

    std::array<float, 2> treble_{};  // how strong it is now, for each channel
};

// A whole sound at once.
[[nodiscard]] std::vector<float> clean_sound(std::span<const std::uint8_t> samples, const PcmFormat& from);

}  // namespace openmoo2::audio
