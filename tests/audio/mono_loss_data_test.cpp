// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a stereo effect of the game loses when it becomes one point (#1878): the mean of its two sides is quieter where
// the sides differ. Runs when MOO2_LBX_DIR names the player's data; only numbers are printed.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/audio/audio.hpp"
#include "openmoo2/audio/placed_sound.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"

using namespace openmoo2;

namespace {
double power(const std::vector<float>& samples) {
    double mean = 0.0;
    double sum = 0.0;
    for (const float s : samples) {
        mean += s;
        sum += double{s} * s;
    }
    const double count = static_cast<double>(std::max<std::size_t>(samples.size(), 1));
    return sum / count - mean / count * (mean / count);
}
}  // namespace

TEST_CASE("placed sound: the game's stereo effects stay loud as one point (needs MOO2_LBX_DIR)", "[audio][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    struct Loss {
        int entry = 0;
        double decibels = 0.0;
    };
    std::vector<Loss> losses;
    int all = 0;
    for (std::uint8_t entry = 1; entry <= 68; ++entry) {
        const auto data = files.entry("SOUND.LBX", entry);
        if (!data) {
            continue;
        }
        const auto clip = audio::pcm_from_wav(*data, "effect");
        if (!clip || clip->bits != 8) {
            continue;
        }
        ++all;
        if (clip->channels != 2) {
            continue;
        }
        const audio::PcmFormat format{clip->rate, 2};
        std::vector<float> left;
        std::vector<float> right;
        for (std::size_t i = 0; i + 1 < clip->data.size(); i += 2) {
            left.push_back((static_cast<float>(clip->data[i]) - 128.0F) / 128.0F);
            right.push_back((static_cast<float>(clip->data[i + 1]) - 128.0F) / 128.0F);
        }
        const double before = (power(left) + power(right)) / 2.0;
        const double after = power(audio::point_sound(clip->data, format));
        losses.push_back({entry, 10.0 * std::log10(std::max(after, 1e-12) / std::max(before, 1e-12))});
    }
    REQUIRE_FALSE(losses.empty());
    std::ranges::sort(losses, {}, &Loss::decibels);
    std::string worst;
    for (const Loss& loss : std::span{losses}.first(std::min<std::size_t>(losses.size(), 12))) {
        worst += std::format(" {}: {:.2f}", loss.entry, loss.decibels);
    }
    UNSCOPED_INFO(all << " effects, " << losses.size() << " in stereo; middle one "
                      << losses[losses.size() / 2].decibels << " dB; most by entry:" << worst);
    CHECK(losses.front().decibels > -6.0);  // none becomes less than half as loud
}
