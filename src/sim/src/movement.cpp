// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/movement.hpp"

#include <algorithm>
#include <atomic>

#include "movement_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

namespace {
std::atomic<void (*)()> g_missing_nebulae{nullptr};  // see on_missing_nebulae
}

void on_missing_nebulae(void (*call)()) noexcept {
    g_missing_nebulae = call;
}

// Copies the game's stars into the movement table (one record more for the extra map point) and back.
void MovementState::take_stars(const RecordTable& game_stars, bool clear_rest) {
    if (stars.count() != game_stars.count() + 1 || stars.record_size() != game_stars.record_size()) {
        stars = RecordTable(game_stars.record_size(), game_stars.count() + 1);
    }
    auto& to = stars.bytes();
    if (clear_rest) {
        std::fill(to.begin(), to.end(), std::uint8_t{0});
    }
    std::copy(game_stars.bytes().begin(), game_stars.bytes().end(), to.begin());
}

void MovementState::give_back_stars(RecordTable& game_stars) const {
    const auto& from = stars.bytes();
    const std::size_t n = std::min(from.size(), game_stars.bytes().size());
    std::copy(from.begin(), from.begin() + static_cast<std::ptrdiff_t>(n), game_stars.bytes().begin());
}

using namespace mov;

// The integer square root, rounded down.
int Movement::isqrt32(std::int64_t v) noexcept {
    const std::uint64_t u = static_cast<std::uint64_t>(v) & 0xFFFFFFFFULL;
    if (u >= 0xFFFE0001ULL) {
        return 0xFFFF;
    }
    std::uint64_t lo = 0;
    std::uint64_t hi = 0xFFFF;
    while (lo < hi) {  // largest r with r * r <= u
        const std::uint64_t mid = (lo + hi + 1) / 2;
        if (mid * mid <= u) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    return static_cast<int>(lo);
}

// Whether a map point lies in a dense cell of a nebula.
bool Movement::in_nebula(int x, int y) const {
    for (const MovementNebula& neb : s_.nebulae) {
        const int cx = (s16(x) - s16(neb.x)) / kNebulaCell;
        if (cx < 0) {
            continue;
        }
        const int cy = (s16(y) - s16(neb.y)) / kNebulaCell;
        if (cy < 0) {
            continue;
        }
        if (cx < neb.w && cy < neb.h) {
            const std::size_t at =
                static_cast<std::size_t>(neb.w) * static_cast<std::size_t>(cy) + static_cast<std::size_t>(cx);
            if (at < neb.cells.size() && neb.cells[at] > r_.nebula_solid) {
                return true;
            }
        }
    }
    return false;
}

// Whether a ship near the destination star enters a zone other empires hold there.
bool Movement::in_zone(int owner, int x, int y, int star) const {
    const std::uint32_t mask = static_cast<std::uint32_t>(s_.stars.mask(star, kStZoneMask));
    if ((mask & ~(1U << (static_cast<unsigned>(owner) & 31U))) == 0) {
        return false;
    }
    const std::int64_t dx = s16(x) - s16(s_.stars.u16(star, kStX));
    const std::int64_t dy = s16(y) - s16(s_.stars.u16(star, kStY));
    return dx * dx + dy * dy < r_.zone_radius_sq;
}

// Whether a nebula can be met between two points: the rectangle around them and that of a nebula's cells overlap. A
// quotient below zero counts as cell 0 in in_nebula(), so a nebula begins a cell earlier.
bool Movement::nebula_between(int x0, int y0, int x1, int y1) const {
    return std::ranges::any_of(s_.nebulae, [&](const MovementNebula& neb) {
        const int nx = s16(neb.x), ny = s16(neb.y);
        return std::max(x0, x1) > nx - kNebulaCell && std::min(x0, x1) < nx + neb.w * kNebulaCell &&
               std::max(y0, y1) > ny - kNebulaCell && std::min(y0, y1) < ny + neb.h * kNebulaCell;
    });
}

// Flies `steps` parsecs towards the star; stops at arrival, in a nebula or in a zone.
StepResult Movement::step_position(int owner, int x, int y, int dest, int steps, bool check_nebula) const {
    const std::int64_t x0 = s16(x);
    const std::int64_t y0 = s16(y);
    const std::int64_t dxs = s16(s_.stars.u16(dest, kStX));
    const std::int64_t dys = s16(s_.stars.u16(dest, kStY));
    const std::int64_t dx = dxs - x0;
    const std::int64_t dy = dys - y0;
    const std::int64_t d2 = s32(dx * dx + dy * dy);
    const std::int64_t dist = isqrt32(d2);
    const int steps16 = s16(steps);
    const int lim = (steps16 & 0xFFFF) != 0 ? steps16 : 1;
    if (check_nebula && !s_.nebulae_asked) {
        s_.nebulae_asked = true;  // said once
        OPENMOO2_LOG_ERROR("sim", "movement: a trip to star {} is counted without the nebulae of the game", dest);
        if (auto* call = g_missing_nebulae.load()) {
            call();
        }
    }
    // With nothing on the way that could stop the ship only the last parsec counts (#1382: the computer players' tables
    // ask for a trip between all stars, every turn).
    const std::uint32_t held = static_cast<std::uint32_t>(s_.stars.mask(dest, kStZoneMask));
    constexpr int kFewSteps = 1000;  // the squares below stay within 32 bits
    if (lim >= 1 && lim <= kFewSteps && (held & ~(1U << (static_cast<unsigned>(owner) & 31U))) == 0 &&
        (!check_nebula ||
         !nebula_between(static_cast<int>(x0), static_cast<int>(y0), static_cast<int>(dxs), static_cast<int>(dys)))) {
        const std::int64_t way = std::int64_t{lim} * 30;
        if (way * way >= d2) {
            return {static_cast<int>(dxs & 0xFFFF), static_cast<int>(dys & 0xFFFF), false, false};
        }
        const auto part = [way, dist](std::int64_t from, std::int64_t d) {
            return static_cast<int>((d < 0 ? from - (way * -d + dist - 1) / dist : from + (way * d + dist - 1) / dist) &
                                    0xFFFF);
        };
        return {part(x0, dx), part(y0, dy), false, false};
    }
    std::int64_t i = 1;
    bool hit = false;
    bool zone = false;
    bool arrived = false;
    std::int64_t nx = x & 0xFFFF;
    std::int64_t ny = y & 0xFFFF;
    for (;;) {
        if ((check_nebula && hit) || zone || arrived || s16(static_cast<int>(i)) > lim) {
            break;
        }
        if (s32(900 * i * i) >= d2) {
            nx = dxs & 0xFFFF;
            ny = dys & 0xFFFF;
            arrived = true;
        } else {
            nx = (dx < 0 ? x0 - (i * 30 * -dx + dist - 1) / dist : x0 + (i * 30 * dx + dist - 1) / dist) & 0xFFFF;
            ny = (dy < 0 ? y0 - (-dy * (i * 30) + dist - 1) / dist : y0 + (i * 30 * dy + dist - 1) / dist) & 0xFFFF;
        }
        if (check_nebula && in_nebula(static_cast<int>(nx), static_cast<int>(ny))) {
            hit = true;
        } else if (in_zone(owner, static_cast<int>(nx), static_cast<int>(ny), dest)) {
            zone = true;
        }
        ++i;
    }
    return {static_cast<int>(nx), static_cast<int>(ny), hit, zone};
}

// Puts a ship in orbit and marks the star as visited and reached.
void Movement::arrive(int ship, int dest) {
    const EmpireLayout& lay = layout_of(s_.players);
    auto& sh = s_.ships;
    auto& st = s_.stars;
    sh.w8(ship, kShMode, 0);
    sh.w16(ship, kShTrip, dest);
    sh.w16(ship, kShX, st.u16(dest, kStX));
    sh.w16(ship, kShY, st.u16(dest, kStY));
    sh.w8(ship, kShAiTask, 0);
    const int star = s16(sh.u16(ship, kShTrip));
    st.set_mask(star, kStHold, 0);
    const int owner = s8(sh.u8(ship, kShOwner));
    if (!lay.special(owner)) {
        const auto bit = static_cast<unsigned>(owner) & 31U;
        if (st.u8(dest, kStSpecial) == 11 && st.mask(dest, kStVisited) == 0) {
            s_.effects.push_back({MovementEffectKind::special_star, {owner}});
        }
        const int kind = sh.u8(ship, kShKind);
        if (kind == 1 || kind == 4) {
            const int at = s16(sh.u16(ship, kShTrip));
            st.remove_from_mask(at, kStGuard, lay.bit(owner));
        }
        const int at = s16(sh.u16(ship, kShTrip));
        if (((static_cast<unsigned>(st.mask(at, kStVisited)) >> bit) & 1U) == 0) {
            st.add_to_mask(at, kStVisited, lay.bit(owner));
            st.add_to_mask(at, kStArrived, lay.bit(owner));
        }
    } else if (lay.is(SpecialOwner::monster_4, owner)) {
        sh.w16(ship, kShBuilt, 0);
    }
    if (!lay.special(owner)) {
        if (lay.empire(owner)) {
            s_.moved[static_cast<std::size_t>(owner)] = 1;
        }
        if (s_.players.u8(owner, kPlControl) == 0x64) {
            st.w8(dest, kStFlag66, 0);
        }
    }
    OPENMOO2_LOG_TRACE("sim", "movement: ship {} of empire {} arrived at star {}", ship, owner, dest);
}

// The turn's movement of all ships under way.
void Movement::movement_pass() {
    auto& sh = s_.ships;
    if (s_.game_mode >= 2 && s_.game_mode <= 3) {
        for (int s = 0; s < s_.num_stars; ++s) {
            s_.stars.set_mask(s, kStArrived, 0);
        }
    }
    if (lr_.fix_navigator_at_once) {
        follow_pilots();
    }
    for (int i = 0; i < s_.num_ships; ++i) {
        const int mode = sh.u8(i, kShMode);
        if (mode != 1 && mode != 2) {
            sh.w8(i, kShAiTask, 0);
            continue;
        }
        if (s16(sh.u16(i, kShTrip)) >= 1000) {
            sh.w16(i, kShTrip, sh.u16(i, kShTrip) - 500);
        }
        const int dest = s16(sh.u16(i, kShTrip)) - 500;
        const int dx = s_.stars.u16(dest, kStX);
        const int dy = s_.stars.u16(dest, kStY);
        if (sh.u8(i, kShSpeed) == 0xFF) {
            sh.w16(i, kShX, dx);
            sh.w16(i, kShY, dy);
        } else {
            const StepResult r = step_position(s8(sh.u8(i, kShOwner)), sh.u16(i, kShX), sh.u16(i, kShY), dest,
                                               sh.u8(i, kShSpeed), sh.u8(i, kShIgnoreNebula) == 0);
            sh.w16(i, kShX, r.x);
            sh.w16(i, kShY, r.y);
        }
        sh.w8(i, kShLeft, sh.u8(i, kShLeft) - 1);
        if (sh.u16(i, kShX) == dx && sh.u16(i, kShY) == dy) {
            arrive(i, dest);
        } else {
            sh.w8(i, kShMode, 1);
        }
    }
    OPENMOO2_LOG_TRACE("sim", "movement: pass done for {} ships", s_.num_ships);
}

}  // namespace openmoo2::sim
