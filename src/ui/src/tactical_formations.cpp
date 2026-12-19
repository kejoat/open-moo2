// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "tactical_formations.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace openmoo2::ui {
namespace {

using render::Point;

// Places round the middle, for each facing.
constexpr std::array<std::array<Point, 8>, 16> kMissilePlaces{{
    {{{0, -12}, {8, -6}, {15, 0}, {8, 6}, {0, 12}, {-8, 6}, {-15, 0}, {-8, -6}}},
    {{{-9, -10}, {1, -8}, {13, -8}, {11, 1}, {9, 10}, {-1, 8}, {-13, 8}, {-11, -1}}},
    {{{13, -8}, {11, 1}, {9, 10}, {-1, 8}, {-13, 8}, {-11, -1}, {-9, -10}, {1, -8}}},
    {{{-11, -7}, {-3, -8}, {6, -11}, {10, -4}, {12, 6}, {3, 8}, {-6, 11}, {-10, 4}}},
    {{{0, -12}, {8, -6}, {15, 0}, {8, 6}, {0, 12}, {-8, 6}, {-15, 0}, {-8, -6}}},
    {{{-12, 7}, {-9, -3}, {-6, -11}, {3, -8}, {12, -7}, {9, 3}, {6, 11}, {-3, 8}}},
    {{{13, -8}, {11, 1}, {9, 10}, {-1, 8}, {-13, 8}, {-11, -1}, {-9, -10}, {1, -8}}},
    {{{-9, -10}, {1, -8}, {13, -8}, {11, 1}, {9, 10}, {-1, 8}, {-13, 8}, {-11, -1}}},
    {{{0, -12}, {8, -6}, {15, 0}, {8, 6}, {0, 12}, {-8, 6}, {-15, 0}, {-8, -6}}},
    {{{-9, -10}, {1, -8}, {13, -8}, {11, 1}, {9, 10}, {-1, 8}, {-13, 8}, {-11, -1}}},
    {{{13, -8}, {11, 1}, {9, 10}, {-1, 8}, {-13, 8}, {-11, -1}, {-9, -10}, {1, -8}}},
    {{{11, 7}, {3, 8}, {-6, 11}, {-10, 4}, {-12, -6}, {-3, -8}, {6, -11}, {10, -4}}},
    {{{0, -12}, {8, -6}, {15, 0}, {8, 6}, {0, 12}, {-8, 6}, {-15, 0}, {-8, -6}}},
    {{{-12, 7}, {-9, -3}, {-6, -11}, {3, -8}, {12, -7}, {9, 3}, {6, 11}, {-3, 8}}},
    {{{13, -8}, {11, 1}, {9, 10}, {-1, 8}, {-13, 8}, {-11, -1}, {-9, -10}, {1, -8}}},
    {{{-9, -10}, {1, -8}, {13, -8}, {11, 1}, {9, 10}, {-1, 8}, {-13, 8}, {-11, -1}}},
}};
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

int pictures(const TacticalUnits& u) {
    switch (u.kind) {
        case kMissile:
            return std::clamp(u.count / kUnitsPerPicture + 1, 1, 9);
        case kTorpedo:
            return std::clamp(u.count / kUnitsPerPicture + 1, 1, 4);
        case kFighter:
            return std::clamp(u.count / 4, 1, 9);
        default:
            return 1;
    }
}

}  // namespace

std::vector<Point> tactical_formation(const TacticalUnits& u) {
    const auto facing = static_cast<std::size_t>(u.facing & 15);
    const int n = pictures(u);
    const bool odd = u.stardate % 2 == 1;
    std::vector<Point> out;
    if (n % 2 == 1) {
        out.push_back({0, 0});  // one flies in the middle
    }
    if (u.kind == kTorpedo && u.weapon != kTorpedoLikeMissile) {
        const auto& places = kTorpedoPlaces.at(facing);
        for (std::size_t k = 0; k < places.size() && n > 1; ++k) {
            if (n == 4 || (k % 2 == 0) == odd) {
                out.push_back(places.at(k));
            }
        }
        return out;
    }
    const auto& places = kMissilePlaces.at(facing);
    const auto add = [&](std::initializer_list<std::size_t> which) {
        for (const std::size_t k : which) {
            out.push_back(places.at(k));
        }
    };
    switch (n) {
        case 2:
            out.push_back({places[1].x / 2, places[1].y / 2});
            out.push_back({places[5].x / 2, places[5].y / 2});
            break;
        case 3:
            if (odd) {
                add({3, 7});
            } else {
                add({1, 5});
            }
            break;
        case 4:
        case 5:
            add({1, 3, 5, 7});
            break;
        case 6:
        case 7:
            add({1, 2, 3, 5, 6, 7});
            break;
        case 8:
        case 9:
            add({0, 1, 2, 3, 4, 5, 6, 7});
            break;
        default:
            break;
    }
    return out;
}

}  // namespace openmoo2::ui
