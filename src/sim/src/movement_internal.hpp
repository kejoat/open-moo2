// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Offsets and helpers shared by the movement sources (not part of the public interface). Own names; layouts in
// docs/re/formats/save.md.
#include <cstdint>

#include "economy_internal.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/record_table.hpp"

namespace openmoo2::sim::mov {

using econ::s16;
using econ::s8;

// Ship record.
inline constexpr int kShKind = 0x11, kShSpecials = 0x17, kShOwner = 0x63, kShMode = 0x64, kShTrip = 0x65, kShX = 0x67,
                     kShY = 0x69, kShIgnoreNebula = 0x6B, kShSpeed = 0x6C, kShLeft = 0x6D, kShOfficer = 0x74,
                     kShAiTask = 0x7F, kShBuilt = 0x61;
// fix.leaders.navigator_at_once: this bit in +0x6B says that the rest is the bonus of the pilot the ship flies with.
// The original writes 1 for any pilot and only asks whether the byte is 0.
inline constexpr int kPilotCounted = 0x80;
// Star record.
inline constexpr int kStX = 0xF, kStY = 0x11, kStColor = 0x16, kStLane = 0x1F, kStSpecial = 0x28, kStWormhole = 0x29,
                     kStVisited = 0x33, kStArrived = 0x34, kStGuard = 0x35, kStHold = 0x36, kStColonized = 0x38,
                     kStZoneMask = 0x39, kStGateA = 0x3D, kStGateB = 0x3E, kStJumpMask = 0x40, kStLeaderSlot = 0x42,
                     kStFlag66 = 0x66;
// Player record.
inline constexpr int kPlControl = 0x28, kPlRange = 0x324, kPlBestDrive = 0x59F, kPlSpeed = 0x5A0, kPlTech = 0x117,
                     kPlTreaty = 0x627, kPlFastShips = 0x8BC, kPlFamous = 0x8BD;
// Leader record.
inline constexpr int kLdExp = 0x24, kLdSpecial = 0x2A, kLdKind = 0x23, kLdLoc = 0x35, kLdTimer = 0x37, kLdState = 0x39,
                     kLdEmployer = 0x3A;
// Trip structure.
inline constexpr int kTrBlocked = 0, kTrNoDrive = 2, kTrEta = 4, kTrOk = 5, kTrOutOfRange = 6, kTrNav = 7, kTrSpeed = 8,
                     kTrRangeGap = 9, kTrWormhole = 0xA, kTrLaneB = 0xB, kTrGate = 0xC, kTrRefused = 0xD;

inline constexpr int kUnitsPerParsec = 30;
inline constexpr int kNebulaCell = 3;
inline constexpr int kBlackHoleClass = 6;
inline constexpr int kModeRetreat = 9, kModeFree = 5;
inline constexpr int kReasonNone = 0xFF, kReasonRefused = 1, kReasonLost = 2;

// Signed 32-bit cut.
[[nodiscard]] constexpr int s32(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(v)));
}
// Bit n of the bit field at record `i` offset `base` (0x1276f0).
[[nodiscard]] inline int bit_test(const RecordTable& t, int i, int base, int n) noexcept {
    return (t.u8(i, base + (n >> 3)) >> (n & 7)) & 1;
}
// Star numbers below this are stars: the shell's star table has one record more than the game's (72 in the original,
// more in a larger Remake galaxy, #163).
[[nodiscard]] inline int star_limit(const RecordTable& shell_stars) noexcept {
    return shell_stars.count() - 1;
}
// The black hole mark of the lane from star `from` to star `to` (1 = blocked): the record's bit for the original's 72
// slots; stars from 72 on have no bit, so their lane is tested with the generator's geometry (the same answer the bit
// would hold, docs/design/large-galaxies.md).
[[nodiscard]] inline int lane_blocked(const RecordTable& stars, int num_stars, int from, int to, int radius) noexcept {
    if (to < kOriginalStarSlots) {
        return bit_test(stars, from, kStLane, to);
    }
    return lane_marked(
               num_stars, from, to, radius, [&](int s) { return static_cast<std::int64_t>(s16(stars.u16(s, kStX))); },
               [&](int s) { return static_cast<std::int64_t>(s16(stars.u16(s, kStY))); },
               [&](int s) { return stars.u8(s, kStColor) == kBlackHoleClass; })
               ? 1
               : 0;
}

}  // namespace openmoo2::sim::mov
