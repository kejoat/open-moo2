// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The words of a colony's population list as the colonist orders read them (docs/re/economy.md "Pop entries",
// docs/re/colony-jobs.md). Not part of the public interface.
#include <cstdint>

#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/record_table.hpp"

namespace openmoo2::sim::cmd {

inline constexpr std::uint32_t kPopEmployed = 0x200;
inline constexpr std::uint32_t kPopConquered = 0x400;
inline constexpr int kPopKindRequiredFarmer = 9;  // kinds 8 / 9: required colonists
inline constexpr int kPopKindRequiredFixed = 8;

// Job 0 farmer, 1 worker, 2 scientist.
inline int pop_job(std::uint32_t pop) {
    return static_cast<int>((pop >> 7) & 3U);
}
inline int pop_state(std::uint32_t pop) {  // the original's three classes: 3 = kind 9, 4 = kind 8, 2 = every other
    const std::uint32_t kind = pop & 0xFU;
    return kind == kPopKindRequiredFarmer ? 3 : kind == kPopKindRequiredFixed ? 4 : 2;
}
// Same job, class, race nibble and origin (the employed bit does not count): the colonists a click picks up together.
inline bool pops_identical(std::uint32_t a, std::uint32_t b) {
    return pop_job(a) == pop_job(b) && pop_state(a) == pop_state(b) && (a & 0xFU) == (b & 0xFU) &&
           (a & kPopConquered) == (b & kPopConquered);
}

// Whether colonist `k` of colony `c` may start to work as `job`, another one than its own (docs/re/colony-jobs.md): the
// kinds 8 and 9, 42 colonists in a row, a farmer for every field at most.
[[nodiscard]] CommandResult check_new_job(const RecordTable& colonies, int c, int k, int job);

}  // namespace openmoo2::sim::cmd
