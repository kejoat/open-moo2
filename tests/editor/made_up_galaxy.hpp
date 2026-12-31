// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A galaxy for the tests of the campaign editor's guide (#1638): no game data, no generator. The stars stand on a grid,
// and another plan (seed, size, races) gives another one.
#include <algorithm>
#include <filesystem>
#include <format>
#include <string>

#include "../test_tmp.hpp"
#include "openmoo2/editor/work.hpp"

namespace openmoo2::test {

// A folder for campaigns that no other call has: what one test has written by hand is no part of the next one's
// campaign when both run in one program (#2796).
inline std::filesystem::path own_root(const std::string& base) {
    static int number = 0;
    std::filesystem::path root = unique_root(base) / std::to_string(++number);
    std::filesystem::create_directories(root);
    return root;
}

// 5 stars in a row, 100 units (4 parsecs) apart; the player lives at the first one, the opponents at the last ones.
inline editor::GalaxyFacts made_up_galaxy(const editor::Plan& plan) {
    editor::GalaxyFacts out;
    const int columns = 5, rows = 4 + plan.size;
    out.width = columns * 100;
    out.height = rows * 100;
    out.fingerprint = std::format(
        "2-{:064x}", plan.seed * 7919ULL + static_cast<unsigned>(plan.size) * 31ULL + static_cast<unsigned>(plan.race));
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < columns; ++x) {
            const int n = y * columns + x + static_cast<int>(plan.seed % 5);
            out.stars.push_back({.x = 50 + x * 100, .y = 50 + y * 100, .bodies = n % 4, .good = n % 4 == 3 ? 2 : 0});
        }
    }
    out.stars.front().home = 0;
    out.stars.front().bodies = 3;
    for (std::size_t r = 0; r < plan.rivals.size(); ++r) {
        editor::StarFact& home = out.stars[out.stars.size() - 1 - r * 5];
        home.home = static_cast<int>(r) + 1;
        home.bodies = 3;
    }
    // Number 11 signs no treaties here.
    out.no_treaties.push_back(plan.race == 11);
    for (const editor::Rival& r : plan.rivals) {
        out.no_treaties.push_back(r.race == 11);
    }
    out.stars[7].spectral = sim::StarClass::black_hole;
    out.stars[7].bodies = 0;
    return out;
}

inline editor::Work::Look made_up_look(int* looks = nullptr) {
    return [looks](const editor::Plan& plan,
                   const std::string& /*rules*/) -> Expected<editor::GalaxyFacts, editor::Words> {
        if (looks != nullptr) {
            ++*looks;
        }
        return made_up_galaxy(plan);
    };
}

}  // namespace openmoo2::test
