// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "tactical_formations.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

#include "openmoo2/sim/tactical_fighters.hpp"

namespace openmoo2::ui {
namespace {

using render::Point;

constexpr std::array<std::array<Point, 4>, 16> kTorpedoPlaces{{
    {{{12, -12}, {12, 12}, {-12, 12}, {-12, -12}}},
    {{{4, -16}, {15, 8}, {-4, 16}, {-15, -8}}},
    {{{-1, 18}, {18, 1}, {1, 18}, {-18, -1}}},
    {{{-9, -14}, {17, -5}, {9, 14}, {-17, 5}}},
    {{{-12, -12}, {12, -12}, {12, 12}, {-12, 12}}},
    {{{-17, -5}, {9, -14}, {17, 5}, {-9, 14}}},
    {{{-18, 1}, {1, -18}, {18, 1}, {-1, 18}}},
    {{{-15, 8}, {-4, -16}, {15, -8}, {4, 16}}},
    {{{-12, 12}, {-12, -12}, {12, -12}, {12, 12}}},
    {{{-4, 16}, {-15, -8}, {4, -16}, {15, 8}}},
    {{{1, -18}, {-18, -1}, {-1, -18}, {18, 1}}},
    {{{9, 14}, {-17, 5}, {-9, -14}, {17, -5}}},
    {{{12, 12}, {-12, 12}, {-12, -12}, {12, -12}}},
    {{{17, 5}, {-9, 14}, {-17, -5}, {9, -14}}},
    {{{18, -1}, {-1, 18}, {-18, -1}, {1, -18}}},
    {{{15, -8}, {4, 16}, {-15, 8}, {-4, -16}}},
}};

constexpr int kFighter = 4, kTorpedo = 2, kMissile = 1;
constexpr int kTorpedoLikeMissile = 0x12;  // flies in the formation of the missiles
constexpr int kUnitsPerPicture = 5;

// How many units are drawn for a stack of this kind and size.
int pictures(const TacticalUnits& u) {
    switch (u.kind) {
        case kMissile:
            return std::clamp(u.count / kUnitsPerPicture + 1, 1, 9);
        case kTorpedo:
            return std::clamp(u.count / kUnitsPerPicture + 1, 1, 4);
        case kFighter:
            return sim::fighter_units(u.count);
        default:
            return 1;
    }
}

}  // namespace

// Torpedoes have their own places by facing; the others use the missiles' formation.
std::vector<Point> tactical_formation(const TacticalUnits& u) {
    const auto facing = static_cast<std::size_t>(u.facing & 15);
    const int n = pictures(u);
    const bool odd = u.stardate % 2 == 1;
    std::vector<Point> out;
    if (u.kind == kTorpedo && u.weapon != kTorpedoLikeMissile) {
        if (n % 2 == 1) {
            out.push_back({0, 0});  // one flies in the middle
        }
        const auto& places = kTorpedoPlaces.at(facing);
        for (std::size_t k = 0; k < places.size() && n > 1; ++k) {
            if (n == 4 || (k % 2 == 0) == odd) {
                out.push_back(places.at(k));
            }
        }
        return out;
    }
    for (const sim::UnitPlace& p : sim::missile_formation(n, u.facing, odd)) {
        out.push_back({p.x, p.y});
    }
    return out;
}

}  // namespace openmoo2::ui
