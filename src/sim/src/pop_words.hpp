// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The words of a colony's population list as the colonist orders read them (docs/re/economy.md "Pop entries",
// docs/re/colony-jobs.md). Not part of the public interface.
#include <cstdint>

#include "economy_internal.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/record_table.hpp"

namespace openmoo2::sim::cmd {

inline constexpr std::uint32_t kPopEmployed = 0x200;
inline constexpr std::uint32_t kPopConquered = 0x400;
using econ::kPopPlaces;  // nobody gets in beyond them

// Job 0 farmer, 1 worker, 2 scientist.
inline int pop_job(std::uint32_t pop) {
    return static_cast<int>((pop >> 7) & 3U);
}
// The original's three classes: 3 = natives (they only farm), 4 = androids (they keep their job), 2 = every other.
inline int pop_state(const EmpireLayout& lay, std::uint32_t pop) {
    const int kind = EmpireLayout::kind_of(pop);
    return kind == lay.native() ? 3 : kind == lay.android() ? 4 : 2;
}
// Same job, class, race nibble and origin (the employed bit does not count): the colonists a click picks up together.
inline bool pops_identical(std::uint32_t a, std::uint32_t b) {
    return pop_job(a) == pop_job(b) && EmpireLayout::kind_of(a) == EmpireLayout::kind_of(b) &&
           (a & kPopConquered) == (b & kPopConquered);
}

// The planet a colonist under way flies to: a byte (bits 8 to 15) in the original. A game with more planet slots than
// the original (#163) keeps the rest of the number in the free bits 26 to 28 (#475).
inline constexpr int kOriginalPlanetSlots = 360;
inline int transport_planet(std::uint32_t word, int planet_slots) {
    const std::uint32_t high = planet_slots > kOriginalPlanetSlots ? (word >> 26) & 7U : 0U;
    return static_cast<int>(((word >> 8) & 0xFFU) | (high << 8));
}
inline std::uint32_t transport_planet_bits(int planet, int planet_slots) {
    const auto n = static_cast<std::uint32_t>(planet);
    return ((n & 0xFFU) << 8) | (planet_slots > kOriginalPlanetSlots ? ((n >> 8) & 7U) << 26 : 0U);
}

// Whether colonist `k` of colony `c` may start to work as `job`, another one than its own (docs/re/colony-jobs.md): the
// kinds 8 and 9, 42 colonists in a row, a farmer for every field at most.
// `at` = the colony whose fields and rows count (-1: the colonist's own), `coming` = others on their way into that row.
[[nodiscard]] CommandResult check_new_job(const EmpireLayout& lay, const RecordTable& colonies, int c, int k, int job,
                                          int at = -1, int coming = 0);

}  // namespace openmoo2::sim::cmd
