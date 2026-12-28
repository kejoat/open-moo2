// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/audio/clean_sound.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace openmoo2::audio {
namespace {

constexpr std::size_t kPhases = 256;    // places between two samples; between two of them the weights are mixed
constexpr std::size_t kReach = 24;      // samples to each side at the old rate
constexpr double kPassed = 0.46;        // of the lower rate: what is above falls off
constexpr float kSilence = 128.0F;      // of 8 bit samples
constexpr float kStep = 1.0F / 128.0F;  // one step of 8 bits
constexpr double kTrebleFrom = 3500.0;  // Hz
constexpr float kHiss = 0.35F * kStep;  // the treble of the rounding alone is about this strong
constexpr float kMusic = 1.6F * kStep;  // from here on it is all music
constexpr float kLeft = 0.25F;          // of the treble while it is only hiss
constexpr float kUpSeconds = 0.001F;
constexpr float kDownSeconds = 0.06F;

// The share of the way to a new value that a time constant takes in one sample.
float share_of(float seconds) {
    return 1.0F - std::exp(-1.0F / (seconds * static_cast<float>(CleanSound::kRate)));
}
}  // namespace

CleanSound::CleanSound(const PcmFormat& from) : from_(from) {
    from_.channels = std::clamp(from_.channels, 1U, 2U);
    from_.rate = std::max(from_.rate, 1U);
    // Of a rate above the new one only what the new one can hold passes.
    const double narrower = std::min(1.0, static_cast<double>(kRate) / from_.rate);
    half_ = static_cast<std::size_t>(std::ceil(static_cast<double>(kReach) / std::max(narrower, 0.05)));
    const double cut = 2.0 * kPassed * narrower;
    whole_ = weights(cut);
    deep_ = weights(std::min(cut, 2.0 * kTrebleFrom / from_.rate));
    waiting_.assign((half_ - 1) * from_.channels, 0.0F);  // silence before the first sample
}

// The rows of a filter that passes what lies below `cut`, 1 = half the old rate.
std::vector<float> CleanSound::weights(double cut) const {
    std::vector<float> out((kPhases + 1) * 2 * half_);
    for (std::size_t phase = 0; phase <= kPhases; ++phase) {
        const std::span<float> row = std::span{out}.subspan(phase * 2 * half_, 2 * half_);
        double sum = 0.0;
        for (std::size_t i = 0; i < row.size(); ++i) {
            // From the sample to the place between sample half_ - 1 and half_.
            const double x = static_cast<double>(i) - static_cast<double>(half_ - 1) -
                             static_cast<double>(phase) / static_cast<double>(kPhases);
            const double turn = std::numbers::pi * x * cut;
            const double wave = std::abs(turn) < 1e-9 ? 1.0 : std::sin(turn) / turn;
            const double edge = std::numbers::pi * std::clamp(x / static_cast<double>(half_), -1.0, 1.0);
            const double weight = wave * (0.42 + 0.5 * std::cos(edge) + 0.08 * std::cos(2.0 * edge));
            row[i] = static_cast<float>(weight);
            sum += weight;
        }
        for (float& weight : row) {  // silence stays silence, and a level its level
            weight = static_cast<float>(weight / sum);
        }
    }
    return out;
}

float CleanSound::at(const std::vector<float>& weights, std::size_t channel, std::size_t first, std::size_t phase,
                     float part) const noexcept {
    const float* const a = &weights[phase * 2 * half_];
    const float* const b = a + 2 * half_;
    const float* sample = &waiting_[first * from_.channels + channel];
    float sum_a = 0.0F;
    float sum_b = 0.0F;
    for (std::size_t i = 0; i < 2 * half_; ++i, sample += from_.channels) {
        sum_a += a[i] * *sample;
        sum_b += b[i] * *sample;
    }
    return sum_a + (sum_b - sum_a) * part;
}

// Takes away a part of the treble while it is no stronger than hiss. Else the sample stays as it is.
float CleanSound::without_hiss(std::size_t channel, float sample, float deep) noexcept {
    static const float kUp = share_of(kUpSeconds);
    static const float kDown = share_of(kDownSeconds);
    const float high = sample - deep;
    const float now = std::abs(high);
    float& strength = treble_[channel];
    strength += (now - strength) * (now > strength ? kUp : kDown);
    const float way = std::clamp((strength - kHiss) / (kMusic - kHiss), 0.0F, 1.0F);
    const float open = way * way * (3.0F - 2.0F * way);
    return open >= 1.0F ? sample : deep + high * (kLeft + (1.0F - kLeft) * open);
}

void CleanSound::work(std::vector<float>& out) {
    const std::size_t frames = waiting_.size() / from_.channels;
    std::uint64_t whole = place_ / kRate;
    while (whole + 2 * half_ <= frames) {
        const float between =
            static_cast<float>(place_ % kRate) * static_cast<float>(kPhases) / static_cast<float>(kRate);
        const auto phase = std::min(static_cast<std::size_t>(between), kPhases - 1);
        const float part = between - static_cast<float>(phase);
        const auto first = static_cast<std::size_t>(whole);
        for (std::size_t c = 0; c < from_.channels; ++c) {
            out.push_back(without_hiss(c, at(whole_, c, first, phase, part), at(deep_, c, first, phase, part)));
        }
        place_ += from_.rate;
        whole = place_ / kRate;
    }
    const std::size_t over = std::min<std::size_t>(static_cast<std::size_t>(whole), frames);
    waiting_.erase(waiting_.begin(), waiting_.begin() + static_cast<std::ptrdiff_t>(over * from_.channels));
    place_ -= std::uint64_t{over} * kRate;
}

void CleanSound::feed(std::span<const std::uint8_t> samples, std::vector<float>& out) {
    waiting_.reserve(waiting_.size() + samples.size());
    for (const std::uint8_t s : samples) {
        waiting_.push_back((static_cast<float>(s) - kSilence) * kStep);
    }
    out.reserve(out.size() + samples.size() * kRate / from_.rate + 2);
    work(out);
}

void CleanSound::finish(std::vector<float>& out) {
    waiting_.insert(waiting_.end(), half_ * from_.channels, 0.0F);
    work(out);
}

std::vector<float> clean_sound(std::span<const std::uint8_t> samples, const PcmFormat& from) {
    CleanSound cleaner(from);
    std::vector<float> out;
    cleaner.feed(samples, out);
    cleaner.finish(out);
    return out;
}

}  // namespace openmoo2::audio
