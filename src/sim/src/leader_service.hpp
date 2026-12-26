// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// fix.leaders.gone_stays_gone (#1386): the routines that free a ship's officer never ask whether he is still in
// somebody's service. These helpers do.
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/record_table.hpp"

namespace openmoo2::sim {

// Whether the leader is in the service of an empire: idle, at a post, on the way or just taken off one. Who is only
// offered, waits at a star, went back among the free leaders or is dead does not serve.
[[nodiscard]] inline bool leader_serves(const RecordTable& leaders, int lid) noexcept {
    constexpr int kStatus = 0x39, kEmployer = 0x3A, kLastServing = 3;
    return leaders.i8(lid, kEmployer) >= 0 && leaders.u8(lid, kStatus) <= kLastServing;
}

// No ship names the leader as its officer any more, whoever owns it.
inline void leave_every_ship(RecordTable& ships, int lid) noexcept {
    constexpr int kOfficer = 0x74;
    for (int ship = 0; ship < ships.count(); ++ship) {
        if (ships.i16(ship, kOfficer) == lid) {
            ships.w16(ship, kOfficer, 0xFFFF);
        }
    }
}

// For a leader who does not serve: his old ship forgets him, and he stays what he is instead of coming back into
// service. False = he serves, and nothing has changed.
inline bool stays_gone(RecordTable& leaders, RecordTable& ships, int lid) {
    constexpr int kPost = 0x35, kTimer = 0x37, kStatus = 0x39, kFree = 0xFF, kDead = 0xFE, kLastServing = 3;
    if (leader_serves(leaders, lid)) {
        return false;
    }
    leave_every_ship(ships, lid);
    const int status = leaders.u8(lid, kStatus);
    if (status == kFree || status == kDead || status <= kLastServing) {
        leaders.w16(lid, kPost, 0xFFFF);  // the rest of an old post
        leaders.w8(lid, kTimer, 0);
    }
    if (status <= kLastServing) {
        leaders.w8(lid, kStatus, kFree);  // in service without an employer: from a game before this repair
    }
    OPENMOO2_LOG_DEBUG("sim", "leader {} serves nobody (status {}): he does not come back into service", lid, status);
    return true;
}

}  // namespace openmoo2::sim
