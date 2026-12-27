// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How many turns a ship needs to a star, and why it cannot go: the original's trip rules on a save (addresses below).
#include "openmoo2/save/trip_planner.hpp"

#include <algorithm>
#include <cmath>

#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"

namespace openmoo2::save {
namespace {

constexpr std::size_t kStarLaneBitsOffset = 0x1F;
constexpr std::size_t kStarWormholeOffset = 0x29;
constexpr std::size_t kStarVisitedOffset = 0x33;
constexpr std::size_t kStarColonizedOffset = 0x38;
constexpr std::size_t kStarGateAOffset = 0x3D;
constexpr std::size_t kStarGateBOffset = 0x3E;
constexpr std::int32_t kUnitsPerParsec = 30;
constexpr std::size_t kMaxSteps = 4096;

// A stored word as a signed 16-bit value, and one bit of a byte.
std::int32_t s16(std::uint32_t v) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(v));
}

bool bit(std::uint8_t byte, std::size_t n) {
    return ((byte >> n) & 1U) != 0;
}

constexpr std::int64_t kLaneBlockRadius = 45;  // galaxy.lane_block_radius / movement.black_hole_radius of 1.31
constexpr std::uint8_t kBlackHoleClass = 6;

// An own colony star lies within `range` parsecs of `star` and the lane between them is not blocked (0xff4e9).
bool near_supply(const SaveFile& save, std::size_t star, std::size_t empire, std::int32_t range) {
    const std::int64_t limit = static_cast<std::int64_t>(range) * 900 * range;
    for (std::size_t s = save.star_count; s-- > 0;) {
        if (!sim::empire_mask_has(save.stars[s].raw, kStarColonizedOffset, empire)) {
            continue;
        }
        const std::int64_t dx = s16(save.stars[star].x) - s16(save.stars[s].x);
        const std::int64_t dy = s16(save.stars[star].y) - s16(save.stars[s].y);
        // The distance first: from star 72 on the lane test asks every star of the galaxy (#1516).
        if (dx * dx + dy * dy <= limit && !star_lane_blocked(save, s, star)) {
            return true;
        }
    }
    return false;
}

// 0xff593: the star is the empire's own, near one of its stars, or the far end of its explored wormhole is.
bool star_supplied(const SaveFile& save, std::size_t star, std::size_t empire, std::int32_t range) {
    if (sim::empire_mask_has(save.stars[star].raw, kStarColonizedOffset, empire) ||
        near_supply(save, star, empire, range)) {
        return true;
    }
    const std::uint8_t partner = save.stars[star].raw[kStarWormholeOffset];
    return partner != 0xFF && partner < save.star_count &&
           sim::empire_mask_has(save.stars[partner].raw, kStarVisitedOffset, empire) &&
           near_supply(save, partner, empire, range);
}

// 0xff5f8: in the supply of the empire or of an ally (treaty state 2).
bool range_ok(const SaveFile& save, std::size_t star, std::size_t empire, std::int32_t range) {
    if (star_supplied(save, star, empire, range)) {
        return true;
    }
    for (std::size_t other = save.player_count; other-- > 0;) {
        if (other != empire && sim::empire_u8(save.players[empire].raw, kPlayerTreatyOffset, other) == 2 &&
            star_supplied(save, star, other, range)) {
            return true;
        }
    }
    return false;
}

// The position after one turn of `steps` parsecs towards the star at (dx, dy) (0xebb0c without the nebula and zone
// stops).
void step_position(std::int32_t& px, std::int32_t& py, std::int32_t dest_x, std::int32_t dest_y, std::int32_t steps) {
    const std::int32_t dx = dest_x - px;
    const std::int32_t dy = dest_y - py;
    const std::int64_t d2 = static_cast<std::int64_t>(dx) * dx + static_cast<std::int64_t>(dy) * dy;
    // the original's integer square root is the floor (0xFFFF at most)
    std::int64_t root = static_cast<std::int64_t>(std::sqrt(static_cast<double>(d2)));
    while (root * root > d2) {
        --root;
    }
    while ((root + 1) * (root + 1) <= d2) {
        ++root;
    }
    root = std::min<std::int64_t>(root, 0xFFFF);
    const std::int32_t limit = steps > 0 ? steps : 1;
    std::int32_t nx = px;
    std::int32_t ny = py;
    for (std::int32_t i = 1; i <= limit; ++i) {
        if (static_cast<std::int64_t>(900) * i * i >= d2) {
            nx = dest_x;
            ny = dest_y;
            break;
        }
        const std::int64_t ax = (static_cast<std::int64_t>(i) * kUnitsPerParsec * std::abs(dx) + root - 1) / root;
        const std::int64_t ay = (static_cast<std::int64_t>(i) * kUnitsPerParsec * std::abs(dy) + root - 1) / root;
        nx = s16(static_cast<std::uint32_t>(px + (dx < 0 ? -ax : ax)));
        ny = s16(static_cast<std::uint32_t>(py + (dy < 0 ? -ay : ay)));
    }
    px = nx;
    py = ny;
}

}  // namespace

bool star_lane_blocked(const SaveFile& save, std::size_t from, std::size_t to) {
    if (to < static_cast<std::size_t>(sim::kOriginalStarSlots)) {
        return from < save.stars.size() && bit(save.stars[from].raw[kStarLaneBitsOffset + (to >> 3)], to & 7U);
    }
    const auto count = static_cast<int>(std::min<std::size_t>(save.star_count, save.stars.size()));
    return sim::lane_marked(
        count, static_cast<int>(from), static_cast<int>(to), kLaneBlockRadius,
        [&](int i) { return static_cast<std::int64_t>(s16(save.stars[static_cast<std::size_t>(i)].x)); },
        [&](int i) { return static_cast<std::int64_t>(s16(save.stars[static_cast<std::size_t>(i)].y)); },
        [&](int i) { return save.stars[static_cast<std::size_t>(i)].color == kBlackHoleClass; });
}

TripPlan plan_trip(const SaveFile& save, std::size_t ship_slot, std::size_t dest) {
    TripPlan plan;
    const Ship& ship = save.ships[ship_slot];
    const std::size_t owner = ship.owner;
    const std::int32_t x0 = s16(ship.x);
    const std::int32_t y0 = s16(ship.y);
    const std::int32_t dest_x = s16(save.stars[dest].x);
    const std::int32_t dest_y = s16(save.stars[dest].y);
    // The star the ship stands on (first record at its position).
    std::int64_t src = -1;
    for (std::size_t s = 0; s < save.star_count; ++s) {
        if (s16(save.stars[s].x) == x0 && s16(save.stars[s].y) == y0) {
            src = static_cast<std::int64_t>(s);
            break;
        }
    }
    const bool empire = sim::layout_for_slots(save.players.size()).empire(ship.owner) && owner < save.players.size();
    std::int32_t speed = empire ? save.players[owner].raw[kPlayerSpeedOffset] : 1;
    if (empire) {
        std::int32_t range = static_cast<std::int16_t>(save.players[owner].raw[kPlayerShipRangeOffset] |
                                                       (save.players[owner].raw[kPlayerShipRangeOffset + 1] << 8));
        if (bit(ship.raw[kShipSpecialsOffset + 1], 3)) {
            range = (range * 3 + 1) / 2;  // design special bit 11
        }
        if (!range_ok(save, dest, owner, range)) {
            plan.out_of_range = true;
        }
    }
    // A wormhole or gate takes one turn; a lane that is blocked stops the trip without one of them.
    bool wormhole = false;
    bool gate = false;
    bool lane_b = false;
    if (empire && src >= 0) {
        const auto from = static_cast<std::size_t>(src);
        wormhole = save.stars[from].raw[kStarWormholeOffset] == dest;
        gate = sim::empire_mask_has(save.stars[from].raw, kStarGateAOffset, owner) &&
               sim::empire_mask_has(save.stars[dest].raw, kStarGateAOffset, owner);
        lane_b = sim::empire_mask_has(save.stars[from].raw, kStarGateBOffset, owner) &&
                 sim::empire_mask_has(save.stars[dest].raw, kStarGateBOffset, owner);
        if (star_lane_blocked(save, from, dest) && !wormhole && !gate && !lane_b) {
            plan.blocked = true;
        }
    }
    // Otherwise the turns are counted by flying the trip step by step.
    std::int32_t steps = -1;
    std::uint8_t eta = 0;
    if (gate || wormhole) {
        eta = (src >= 0 && static_cast<std::size_t>(src) == dest) ? 0 : 1;
    } else if (speed > 0) {
        steps = speed + (lane_b ? 3 : 0);
        std::int32_t px = x0;
        std::int32_t py = y0;
        std::size_t count = 0;
        while ((px != dest_x || py != dest_y) && count < kMaxSteps) {
            step_position(px, py, dest_x, dest_y, steps);
            ++count;
        }
        eta = static_cast<std::uint8_t>(count);
    } else {
        plan.no_drive = true;
    }
    const bool fail =
        (plan.blocked && !lane_b && !gate) || plan.out_of_range || (speed == 0 && (dest_x != x0 || dest_y != y0));
    plan.ok = !fail;
    plan.eta = fail ? kNoEta : eta;
    return plan;
}

}  // namespace openmoo2::save
