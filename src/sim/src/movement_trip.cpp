// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Fleet movement: the trip planner, the move order and the recomputed arrival times (docs/re/fleet-movement.md).
#include <algorithm>

#include "movement_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/loop_guard.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/movement.hpp"

namespace openmoo2::sim {

using namespace mov;

// The star at a map point (the extra point counts), -1 none.
int Movement::star_at(int x, int y) const {
    for (int i = 0; i <= s_.num_stars; ++i) {
        if (s_.stars.u16(i, kStX) == (x & 0xFFFF) && s_.stars.u16(i, kStY) == (y & 0xFFFF)) {
            return i;
        }
    }
    return -1;
}

// Whether the ships can fly to `dest` and how long: range, black holes, gates and wormholes; empty = guard hit.
std::optional<std::array<std::uint8_t, kTripSize>> Movement::plan_trip(const std::vector<int>& ships, int dest) const {
    const EmpireLayout& lay = layout_of(s_.players);
    std::array<std::uint8_t, kTripSize> tr{};
    const int first = ships.front();
    const int owner = s8(s_.ships.u8(first, kShOwner));
    const int speed0 = !lay.special(owner) ? s_.players.u8(owner, kPlSpeed) : 1;
    if (dest != s_.num_stars && !lay.special(owner) && s_.players.u8(owner, kPlFastShips) == 0 &&
        (s_.restrict_mode == 2 || s_.restrict_mode == 4 || s_.restrict_mode == 6)) {
        tr[kTrRefused] = 1;
        return tr;
    }
    int nav = 0;
    int min_range = 30000;
    int x0 = 0;
    int y0 = 0;
    bool seen = false;
    // The fleet flies with its best navigator and its shortest range.
    for (const int sh : ships) {
        const int range = ship_range(sh);
        nav = std::max(nav, officer_bonus(sh));
        if (!seen) {
            x0 = s16(s_.ships.u16(sh, kShX));
            y0 = s16(s_.ships.u16(sh, kShY));
            seen = true;
        }
        if (s16(range) < min_range) {
            min_range = s16(range);
        }
    }
    const int src = star_at(x0, y0);
    const auto bit = static_cast<unsigned>(owner) & 31U;
    const auto has = [&](int star, int off) {
        return ((static_cast<unsigned>(s_.stars.mask(star, off)) >> bit) & 1U) != 0;
    };
    // From a jump star to the extra map point takes one turn.
    if (dest == s_.num_stars && src != -1 && has(src, kStJumpMask)) {
        tr[kTrEta] = 1;
        tr[kTrSpeed] = 0xFF;
        tr[kTrOk] = 1;
        return tr;
    }
    if (!lay.special(owner) && !range_ok(dest, owner, min_range)) {
        const int near = nearest_colony_star(owner, dest);
        if (near != -1) {
            tr[kTrRangeGap] =
                static_cast<std::uint8_t>(parsecs_between(s_.stars.u16(near, kStX), s_.stars.u16(near, kStY),
                                                          s_.stars.u16(dest, kStX), s_.stars.u16(dest, kStY)) &
                                          0xFF);
        }
        tr[kTrOutOfRange] = 1;
    }
    if (!lay.special(owner)) {
        if (src < 0) {
            if (path_near_black_hole(x0, y0, s_.stars.u16(dest, kStX), s_.stars.u16(dest, kStY))) {
                tr[kTrBlocked] = 1;
            }
        } else {
            if (econ::star_byte(s_.stars.u8(src, kStWormhole)) == dest) {
                tr[kTrWormhole] = 1;
            }
            if (has(src, kStGateA) && has(dest, kStGateA)) {
                tr[kTrGate] = 1;
            }
            if (has(src, kStGateB) && has(dest, kStGateB)) {
                tr[kTrLaneB] = 1;
            }
            if (lane_blocked(s_.stars, s_.num_stars, src, dest, r_.black_hole_radius) != 0 && nav == 0 &&
                tr[kTrWormhole] == 0 && tr[kTrGate] == 0 && tr[kTrLaneB] == 0) {
                tr[kTrBlocked] = 1;
            }
        }
    }
    // Flies the way step by step and counts the turns; gates and wormholes take one.
    int steps = -1;
    if (tr[kTrGate] != 0 || tr[kTrWormhole] != 0) {
        tr[kTrEta] = dest == src ? 0 : 1;
    } else if (speed0 > 0) {
        steps = speed0 + nav;
        if (tr[kTrLaneB] != 0) {
            steps += 3;
        }
        int px = x0;
        int py = y0;
        int count = 0;
        core::LoopGuard guard{"movement.trip", kTripLimit};
        while (px != s16(s_.stars.u16(dest, kStX)) || py != s16(s_.stars.u16(dest, kStY))) {
            const StepResult r = step_position(owner, px, py, dest, steps, nav == 0);
            px = s16(r.x);
            py = s16(r.y);
            ++count;
            if (!guard.step()) {
                return std::nullopt;
            }
        }
        tr[kTrEta] = static_cast<std::uint8_t>(count & 0xFF);
    } else {
        tr[kTrNoDrive] = 1;
    }
    tr[kTrNav] = nav > 0 ? 1 : 0;
    const bool fail = (tr[kTrBlocked] != 0 && tr[kTrLaneB] == 0 && tr[kTrGate] == 0 && nav <= 0) ||
                      tr[kTrOutOfRange] != 0 ||
                      (speed0 == 0 && (s16(s_.stars.u16(dest, kStX)) != x0 || s16(s_.stars.u16(dest, kStY)) != y0));
    if (fail) {
        tr[kTrEta] = 0xFF;
        tr[kTrOk] = 0;
        return tr;
    }
    tr[kTrOk] = 1;
    tr[kTrSpeed] = (tr[kTrGate] != 0 || tr[kTrWormhole] != 0) ? 0xFF : static_cast<std::uint8_t>(steps & 0xFF);
    return tr;
}

// Writes the trip into every ship; the trip word holds the star plus 500 (from a star) or 1000 (under way).
void Movement::set_destination(const std::vector<int>& ships, int dest, const std::array<std::uint8_t, kTripSize>& tr) {
    int mode = 0;
    const int at = s16(s_.ships.u16(ships.front(), kShTrip));
    if (tr[kTrEta] == 0) {
        mode = 0;
    } else if (at < star_limit(s_.stars) || at > 999) {
        mode = 2;
        dest = (dest + 1000) & 0xFFFF;
    } else {
        mode = 1;
        dest = (dest + 500) & 0xFFFF;
    }
    bool refresh = false;
    for (const int sh : ships) {
        if (ship_held(s_.ships, sh)) {  // nobody should order it; if somebody does, it stays
            OPENMOO2_LOG_WARN("sim", "movement: ship {} is held by the campaign, the order is dropped", sh);
            continue;
        }
        const int kind = s_.ships.u8(sh, kShKind);
        if (!refresh && (kind == 1 || kind == 4)) {
            refresh = true;
        }
        s_.ships.w16(sh, kShTrip, dest);
        s_.ships.w8(sh, kShLeft, tr[kTrEta]);
        s_.ships.w8(sh, kShIgnoreNebula, tr[kTrNav]);
        s_.ships.w8(sh, kShSpeed, tr[kTrSpeed]);
        s_.ships.w8(sh, kShMode, mode);
    }
    if (refresh) {
        s_.effects.push_back({MovementEffectKind::ship_refresh, {}});
    }
    OPENMOO2_LOG_DEBUG("sim", "movement: {} ships ordered to star word {} (turns {})", ships.size(), dest, tr[kTrEta]);
}

// Recounts the turns left of every ship under way; false when the guard was hit.
bool Movement::recompute_etas(int skip_owner) {
    auto& sh = s_.ships;
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        const int mode = sh.u8(i, kShMode);
        if ((mode != 1 && mode != 2) || s8(sh.u8(i, kShOwner)) == s16(skip_owner)) {
            continue;
        }
        const int dest = s16(s16(sh.u16(i, kShTrip)) - (mode == 1 ? 500 : 1000));
        const int dx = s16(s_.stars.u16(dest, kStX));
        const int dy = s16(s_.stars.u16(dest, kStY));
        int px = s16(sh.u16(i, kShX));
        int py = s16(sh.u16(i, kShY));
        int count = 0;
        core::LoopGuard guard{"movement.ship_trip", kTripLimit};
        while (px != dx || py != dy) {
            ++count;
            if (!guard.step()) {
                return false;
            }
            const StepResult r =
                step_position(s8(sh.u8(i, kShOwner)), px, py, dest, sh.u8(i, kShSpeed), sh.u8(i, kShIgnoreNebula) == 0);
            px = s16(r.x);
            py = s16(r.y);
        }
        sh.w8(i, kShLeft, count);
    }
    return true;
}

}  // namespace openmoo2::sim
