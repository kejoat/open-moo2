// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Keeps many sounds at once from being cut off (#1876). It looks five milliseconds ahead: before a peak above full
// scale the whole mix gets softly quieter, afterwards it comes back within a moment. As long as nothing is too loud,
// every sample passes unchanged, only those five milliseconds later.
//
// It belongs to the thread of the sound card: process() neither allocates nor waits nor logs.
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace openmoo2::audio {

class Limiter {
public:
    static constexpr std::size_t kMostChannels = 8;
    static constexpr std::size_t kMostAhead = 1024;  // frames: 5 ms of 192,000 Hz

    Limiter();

    // Samples between -1 and 1 in which louder ones may stand, channels interleaved; changed in place. Another number
    // of channels or another rate begins anew. More than kMostChannels are only cut off at full scale.
    void process(std::span<float> samples, std::size_t channels, std::uint32_t rate) noexcept;

    // Frames between a sample and its way out.
    [[nodiscard]] std::size_t delay() const noexcept { return ahead_ == 0 ? 0 : ahead_ - 1; }

private:
    void begin(std::size_t channels, std::uint32_t rate) noexcept;
    [[nodiscard]] float gain_for(float needed) noexcept;

    std::size_t channels_ = 0;
    std::uint32_t rate_ = 0;
    std::size_t ahead_ = 0;  // frames
    float back_ = 0.0F;      // how much of the way back a frame takes
    std::uint64_t now_ = 0;  // frames so far

    std::vector<float> line_;  // the frames on their way
    // The smallest gain that a frame on its way needs: candidates in rising order, a ring.
    struct Need {
        std::uint64_t frame = 0;
        float gain = 1.0F;
    };
    std::vector<Need> needs_;
    std::size_t first_ = 0;
    std::size_t count_ = 0;
    // That gain with the way back, and its mean over the time ahead.
    float held_ = 1.0F;
    std::vector<float> past_;
    double sum_ = 0.0;
    std::size_t at_rest_ = 0;  // so many of past_ are 1
};

}  // namespace openmoo2::audio
