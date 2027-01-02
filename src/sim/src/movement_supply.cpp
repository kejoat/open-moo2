// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Fleet movement: supply range, the black hole path test, the nearest colony star, officers and the speed and range
// of an empire (docs/re/fleet-movement.md).
#include <algorithm>

#include "movement_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/movement.hpp"

namespace openmoo2::sim {

using namespace mov;

// Distance in parsecs of 30 map units, rounded up.
int Movement::parsecs_between(int x1, int y1, int x2, int y2) noexcept {
    const std::int64_t dx = s16(x1) - s16(x2);
    const std::int64_t dy = s16(y1) - s16(y2);
    const std::int64_t d2 = (dx * dx + dy * dy) & 0xFFFFFFFFLL;
    std::int64_t q = isqrt32(d2 / 900);
    while (((q * q * 900) & 0xFFFFFFFFLL) < d2) {
        ++q;
    }
    return static_cast<int>(q);
}

// A ship's range; special 11 adds half; non-players reach everywhere.
int Movement::ship_range(int ship) const {
    const int owner = s8(s_.ships.u8(ship, kShOwner));
    if (layout_of(s_.players).special(owner)) {
        return 0xFF;
    }
    int r = s16(s_.players.u16(owner, kPlRange));
    if (bit_test(s_.ships, ship, kShSpecials, 11) != 0) {
        r = (r * 3 + 1) / 2;
    }
    return r;
}

// Whether a colony of the player is within range with no black hole in the way.
bool Movement::near_supply(int star, int player, int range) const {
    const std::int64_t limit = s32(static_cast<std::int64_t>(s16(range)) * 900 * s16(range));
    for (int s = s_.num_stars - 1; s >= 0; --s) {
        if (((static_cast<unsigned>(s_.stars.mask(s, kStColonized)) >> (static_cast<unsigned>(player) & 31U)) & 1U) ==
            0) {
            continue;
        }
        const std::int64_t dx = s16(s_.stars.u16(star, kStX)) - s16(s_.stars.u16(s, kStX));
        const std::int64_t dy = s16(s_.stars.u16(star, kStY)) - s16(s_.stars.u16(s, kStY));
        // The distance first: from star 72 on the lane test asks every star of the galaxy (#1516).
        if (s32(dx * dx + dy * dy) <= limit &&
            lane_blocked(s_.stars, s_.num_stars, s, star, r_.black_hole_radius) == 0) {
            return true;
        }
    }
    return false;
}

// Supplied at the star, from a near colony or through a visited wormhole.
bool Movement::star_supplied(int star, int player, int range) const {
    const auto bit = static_cast<unsigned>(player) & 31U;
    if (((static_cast<unsigned>(s_.stars.mask(star, kStColonized)) >> bit) & 1U) != 0) {
        return true;
    }
    if (near_supply(star, player, range)) {
        return true;
    }
    const int partner = econ::star_byte(s_.stars.u8(star, kStWormhole));
    if (partner == -1) {
        return false;
    }
    if (((static_cast<unsigned>(s_.stars.mask(partner, kStVisited)) >> bit) & 1U) == 0) {
        return false;
    }
    return near_supply(partner, player, range);
}

// Supplied by the own colonies or those of an ally (treaty 2).
bool Movement::range_ok(int star, int player, int range) const {
    if (star_supplied(star, player, range)) {
        return true;
    }
    for (int j = s_.num_players - 1; j >= 0; --j) {
        if (j == player) {
            continue;
        }
        if (s_.players.u8_of(player, kPlTreaty, j) != 2) {
            continue;
        }
        if (star_supplied(star, j, range)) {
            return true;
        }
    }
    return false;
}

// Whether the straight way passes too close to a black hole.
bool Movement::path_near_black_hole(int x0, int y0, int x1, int y1) const {
    if (x0 == x1 && y0 == y1) {
        return false;
    }
    for (int s = s_.num_stars - 1; s >= 0; --s) {
        if (s_.stars.u8(s, kStColor) == kBlackHoleClass &&
            lane_near_circle(s_.stars.u16(s, kStX), s_.stars.u16(s, kStY), r_.black_hole_radius, s16(x0), s16(y0),
                             s16(x1), s16(y1))) {
            return true;
        }
    }
    return false;
}

// The closest colony star a ship at `dest` can fly to, -1 none.
int Movement::nearest_colony_star(int player, int dest) const {
    std::int64_t best_d = 0xFFFFFFFFLL;
    int best = 0xFFFF;
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (s8(s_.colonies.u8(c, 0)) != s16(player)) {
            continue;
        }
        const int planet = s16(s_.colonies.u16(c, 2));
        const int star = s_.planets.u8(planet, 2);
        if (star == dest || star == best) {
            continue;
        }
        const int dx = s_.stars.u16(star, kStX) - s_.stars.u16(dest, kStX);
        const int dy = s_.stars.u16(star, kStY) - s_.stars.u16(dest, kStY);
        const std::int64_t d2 =
            (static_cast<std::int64_t>(s16(dy)) * s16(dy) + static_cast<std::int64_t>(s16(dx)) * s16(dx)) &
            0xFFFFFFFFLL;
        if (d2 < best_d && lane_blocked(s_.stars, s_.num_stars, dest, star, r_.black_hole_radius) == 0) {
            best_d = d2;
            best = star;
        }
    }
    return s16(best);
}

// An officer's level from the experience; famous leaders reach one higher.
int Movement::officer_level(int lid) const {
    bool famous = false;
    if (lid != lr_.no_famous_leader) {
        const int e = s8(s_.leaders.u8(lid, kLdEmployer));
        famous = s_.players.u8(e & 0xFF, kPlFamous) != 0;
    }
    const int exp = s16(s_.leaders.u16(lid, kLdExp));
    int level = 4;
    for (int lvl = 0; lvl < 4; ++lvl) {
        if (exp < lr_.level_start[static_cast<std::size_t>(lvl + 1)]) {
            level = lvl;
            break;
        }
    }
    if (level == 4 && exp >= lr_.level_start[5] && famous) {
        level = 5;
    }
    return std::min(level, 5);
}

// The navigator bonus of the officer on board.
int Movement::officer_bonus(int ship) const {
    const int lid = s16(s_.ships.u16(ship, kShOfficer));
    if (lid == -1) {
        return 0;
    }
    if (s_.leaders.u8(lid, kLdTimer) != 0) {
        return 0;
    }
    const int skills = s_.leaders.u8(lid, kLdSpecial + 1);
    const int level = officer_level(lid);
    if ((skills & 2) != 0) {
        return level / 3 + 1;
    }
    if ((skills & 1) != 0) {
        return (level >> 2) + 1;
    }
    return 0;
}

// The technologies behind drive, range and speed.
bool Movement::known(int player, int tech) const {
    return s_.players.u8(player, kPlTech + tech) == 3;
}

int Movement::best_drive(int player) const {
    int best = 0;
    for (int k = 1; k <= kMovementDrives; ++k) {
        if (known(player, r_.drive_tech[static_cast<std::size_t>(k - 1)])) {
            best = k;
        }
    }
    return best;
}

void Movement::update_range(int player) {
    int range = 0;
    for (int k = kMovementFuelCells; k >= 1; --k) {
        if (known(player, r_.fuel_tech[static_cast<std::size_t>(k - 1)])) {
            range = r_.fuel_range[static_cast<std::size_t>(k - 1)];
            break;
        }
    }
    OPENMOO2_LOG_TRACE("sim", "movement: empire {} has range {}", player, range);
    s_.players.w16(player, kPlRange, range);
}

int Movement::empire_speed(int player) const {
    if (layout_of(s_.players).special(player)) {
        return 1;
    }
    const int drive = best_drive(player);
    int v = drive == 0 ? 0 : r_.drive_parsecs[static_cast<std::size_t>(drive - 1)];
    if (s_.players.u8(player, kPlFastShips) != 0) {
        v = std::min(v + r_.fast_ships_bonus, 254);  // the all-ones speed byte denotes a jump
    }
    return v;
}

// Writes every empire's range, drive and speed into its record.
void Movement::update_empires() {
    for (int p = s_.num_players - 1; p >= 0; --p) {
        update_range(p);
        s_.players.w8(p, kPlBestDrive, best_drive(p));
        s_.players.w8(p, kPlSpeed, empire_speed(p) & 0xFF);
        OPENMOO2_LOG_TRACE("sim", "movement: empire {}: drive {}, speed {}", p, s_.players.u8(p, kPlBestDrive),
                           s_.players.u8(p, kPlSpeed));
    }
}

}  // namespace openmoo2::sim
