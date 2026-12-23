// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/tactical_fighters.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <initializer_list>

namespace openmoo2::sim {
namespace {

// Places round the middle, for each facing.
constexpr std::array<std::array<UnitPlace, 8>, 16> kMissilePlaces{{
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

constexpr int kFighterMargin = 2;  // the beam leaves its fighter this far up and to the left

}  // namespace

// Fighters drawn for a stack of `count`: a quarter, 1..9.
int fighter_units(int count) noexcept {
    return std::clamp(count / 4, 1, 9);
}

// Places of the drawn units round the middle of the stack.
std::vector<UnitPlace> missile_formation(int n, int facing, bool odd_date) {
    std::vector<UnitPlace> out;
    if (n % 2 == 1) {
        out.push_back({0, 0});  // one flies in the middle
    }
    const auto& places = kMissilePlaces.at(static_cast<std::size_t>(facing & 15));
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
            if (odd_date) {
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

// Length and speed of a fighter's beam by weapon; nullopt = the weapon draws no beam.
std::optional<FighterBeam> fighter_beam_look(int weapon) noexcept {
    switch (weapon) {
        case 1:
            return FighterBeam{4, 20};
        case 2:
            return FighterBeam{6, 20};
        case 3:
        case 4:
        case 6:
        case 7:
        case 8:
        case 9:
        case 11:
        case 41:
        case 42:
            return FighterBeam{200, 50};
        case 5:
            return FighterBeam{120, 30};
        case 10:
            return FighterBeam{40, 30};
        case 12:
            return FighterBeam{100, 30};
        case 27:
        case 40:
        case 43:
        case 46:
            return FighterBeam{20, 5};  // shorter and slower than from a ship
        default:
            return std::nullopt;
    }
}

// Pictures the beam takes over this range and the one on which it hits.
FighterBeamTime fighter_beam_time(const FighterBeam& beam, int range) noexcept {
    constexpr int kFewest = 2;
    constexpr int kSlow = 6;  // a beam of more pictures flies twice as fast
    constexpr int kShortest = 60;
    const int way = range + std::min(std::max(beam.length, kShortest), range);
    int speed = beam.speed;
    if (std::max(kFewest, way / speed) > kSlow) {
        speed *= 2;
    }
    const int frames = std::max(kFewest, way / speed);
    return {frames, std::min((range + speed - 1) / speed, frames - 2)};
}

// Random numbers drawing the attack would take (two per beam and picture from the hit on), so an attack that is not
// drawn can draw the same.
int fighter_attack_draws(const FighterAttack& a) {
    const auto look = fighter_beam_look(a.weapon);
    if (!look) {
        return 0;
    }
    std::vector<FighterBeamTime> beams;
    for (const UnitPlace& u : missile_formation(fighter_units(a.count), a.facing, a.odd_date)) {
        const int dx = a.target_x - (a.x - kFighterMargin + u.x);
        const int dy = a.target_y - (a.y - kFighterMargin + u.y);
        beams.push_back(fighter_beam_time(*look, std::max(std::abs(dx), std::abs(dy))));
    }
    int frames = 0;  // of the beam drawn last
    int frame = 0;
    do {
        int draws = 0;
        for (const FighterBeamTime& b : beams) {
            if (frames < frame) {
                return draws;
            }
            frames = b.frames;
            if (frame < b.frames && frame >= b.hit) {
                draws += 2;
            }
        }
    } while (frames > frame++);
    return 0;
}

}  // namespace openmoo2::sim
