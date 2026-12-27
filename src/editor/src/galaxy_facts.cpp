// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/galaxy_facts.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace openmoo2::editor {
namespace {

constexpr std::int64_t kUnitsPerParsec = 30;
constexpr int kFirstDrive = 2;  // parsecs a turn of the ships every empire begins with

bool is_star(const GalaxyFacts& galaxy, int star) noexcept {
    return star >= 0 && static_cast<std::size_t>(star) < galaxy.stars.size();
}
const StarFact& at(const GalaxyFacts& galaxy, int star) noexcept {
    return galaxy.stars[static_cast<std::size_t>(star)];
}
std::int64_t square(const GalaxyFacts& galaxy, int a, int b) noexcept {
    const std::int64_t dx = at(galaxy, a).x - at(galaxy, b).x, dy = at(galaxy, a).y - at(galaxy, b).y;
    return dx * dx + dy * dy;
}

}  // namespace

int parsecs_between(const GalaxyFacts& galaxy, int from, int to) noexcept {
    if (!is_star(galaxy, from) || !is_star(galaxy, to)) {
        return 0;
    }
    const std::int64_t apart = square(galaxy, from, to);
    std::int64_t parsecs = 0;
    while (parsecs * parsecs * kUnitsPerParsec * kUnitsPerParsec < apart) {
        ++parsecs;
    }
    return static_cast<int>(parsecs);
}

int turns_between(const GalaxyFacts& galaxy, int from, int to) noexcept {
    return (parsecs_between(galaxy, from, to) + kFirstDrive - 1) / kFirstDrive;
}

int home_of(const GalaxyFacts& galaxy, int empire) noexcept {
    const auto found = std::ranges::find(galaxy.stars, empire, &StarFact::home);
    return empire < 0 || found == galaxy.stars.end() ? -1 : static_cast<int>(found - galaxy.stars.begin());
}

Neighbourhood look_around(const GalaxyFacts& galaxy) {
    Neighbourhood out;
    const int own = home_of(galaxy, 0);
    std::vector<int> others;
    for (int s = 0; s < static_cast<int>(galaxy.stars.size()); ++s) {
        if (at(galaxy, s).home > 0) {
            others.push_back(s);
        }
    }
    if (own < 0) {
        return out;
    }
    for (const int other : others) {
        const int turns = turns_between(galaxy, own, other);
        out.neighbour = out.neighbour < 0 ? turns : std::min(out.neighbour, turns);
    }
    for (int s = 0; s < static_cast<int>(galaxy.stars.size()); ++s) {
        const StarFact& star = at(galaxy, s);
        if (!star.can_be_settled()) {
            continue;
        }
        ++out.systems;
        const bool nearer =
            std::ranges::all_of(others, [&](int other) { return square(galaxy, own, s) < square(galaxy, other, s); });
        if (s != own && star.home < 0 && !star.guarded && nearer) {
            ++out.near;
            out.good_near += star.good;
        }
    }
    return out;
}

int fitting_star(const GalaxyFacts& galaxy, const std::vector<int>& taken) {
    const int own = home_of(galaxy, 0);
    int best = -1;
    // A star with a good planet before any other, then the nearest one.
    const auto worth = [&](int s) {
        return std::pair{at(galaxy, s).good > 0 ? 0 : 1, own < 0 ? 0 : square(galaxy, own, s)};
    };
    for (int s = 0; s < static_cast<int>(galaxy.stars.size()); ++s) {
        const StarFact& star = at(galaxy, s);
        if (!star.can_be_settled() || star.home >= 0 || star.guarded || std::ranges::find(taken, s) != taken.end()) {
            continue;
        }
        if (best < 0 || worth(s) < worth(best)) {
            best = s;
        }
    }
    return best;
}

int star_beside(const GalaxyFacts& galaxy, int from, int right, int down) noexcept {
    if (!is_star(galaxy, from)) {
        return galaxy.stars.empty() ? from : 0;
    }
    int best = from;
    std::int64_t least = std::numeric_limits<std::int64_t>::max();
    for (int s = 0; s < static_cast<int>(galaxy.stars.size()); ++s) {
        const std::int64_t dx = at(galaxy, s).x - at(galaxy, from).x, dy = at(galaxy, s).y - at(galaxy, from).y;
        const std::int64_t along = dx * right + dy * down;
        const std::int64_t beside = std::abs(dx * down) + std::abs(dy * right);
        if (s == from || along <= 0 || beside > along) {
            continue;
        }
        if (const std::int64_t far = along + 2 * beside; far < least) {
            least = far;
            best = s;
        }
    }
    return best;
}

}  // namespace openmoo2::editor
