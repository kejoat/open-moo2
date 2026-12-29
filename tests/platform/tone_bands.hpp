// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How loud a sound is by the height of its tones, for the tests of places and rooms (#2293, #2294). White noise hides a
// fault in the deep tones: nearly all of it is high, and most of the strength of a battle lies below 500 Hz.
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <random>
#include <span>
#include <vector>

namespace openmoo2::test {

// Noise with the tones of a battle: the deeper, the stronger. Always the same.
inline std::vector<float> battle_noise(std::size_t samples, float loud = 0.5F) {
    std::minstd_rand random(7);
    std::vector<float> out(samples);
    float low = 0.0F;
    for (float& s : out) {
        const float white = static_cast<float>(random() % 2001U) / 1000.0F - 1.0F;
        low += 0.008F * (white - low);  // softer from 60 Hz on
        s = loud * (2.0F * low + 0.03F * white);
    }
    return out;
}

inline constexpr std::array<std::array<double, 2>, 4> kBands{{{20, 120}, {120, 500}, {500, 2000}, {2000, 8000}}};

// A low or high pass of the second order, once over all samples.
inline void pass(std::vector<double>& samples, double hertz, bool high) {
    const double turn = 2.0 * std::numbers::pi * hertz / 48000.0;
    const double c = std::cos(turn);
    const double a = std::sin(turn) / std::numbers::sqrt2;
    const double edge = (high ? 1.0 + c : 1.0 - c) / (2.0 * (1.0 + a));
    double z1 = 0.0;
    double z2 = 0.0;
    for (double& s : samples) {
        const double now = edge * s + z1;
        z1 = (high ? -2.0 : 2.0) * edge * s + 2.0 * c / (1.0 + a) * now + z2;
        z2 = edge * s - (1.0 - a) / (1.0 + a) * now;
        s = now;
    }
}

// The energy of one channel: of all tones, then of each band.
inline std::array<double, 5> energies(std::span<const float> mix, std::size_t channels, std::size_t channel) {
    std::vector<double> one;
    one.reserve(mix.size() / channels);
    for (std::size_t i = channel; i < mix.size(); i += channels) {
        one.push_back(mix[i]);
    }
    const auto sum = [](const std::vector<double>& samples) {
        double out = 0.0;
        for (const double s : samples) {
            out += s * s;
        }
        return out;
    };
    std::array<double, 5> out{sum(one)};
    for (std::size_t b = 0; b < kBands.size(); ++b) {
        std::vector<double> band = one;
        pass(band, kBands.at(b)[0], true);
        pass(band, kBands.at(b)[1], false);
        out.at(b + 1) = sum(band);
    }
    return out;
}

}  // namespace openmoo2::test
