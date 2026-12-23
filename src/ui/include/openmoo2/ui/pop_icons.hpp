// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The colonists of a colony as the population rows show them (docs/re/colonies-list.md "Colonists"): which picture,
// in which order, and which one is under the pointer. Shared by the colonies list and the colony screen.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/sim/colony_view.hpp"

namespace openmoo2::ui {

// E strings that name the special inhabitants: androids and natives.
inline constexpr std::size_t kAndroidWord = 0xB3;
inline constexpr std::size_t kNativeWord = 0x255;

// Entry of RACEICON.LBX: 13 pictures per race (two per job, the second one for an ordinary colonist, the last one for
// conquered colonists), then one picture each for the two required kinds.
[[nodiscard]] std::size_t pop_icon_entry(const sim::PopSight& pop) noexcept;

// The working colonists of a job in drawing order, as indices into `pops`: ordinary ones, then kind 9, then kind 8; in
// each group the conquered ones last, then by the empire they came from, then the list's order.
[[nodiscard]] std::vector<std::uint8_t> pops_in_row(const std::vector<sim::PopSight>& pops, std::uint8_t job);

// The colonist under column `x` of a row that starts at `left` with `pitch` pixels per picture: the first one whose
// slot ends at or right of it, the last one when the pointer is right of all.
[[nodiscard]] std::optional<std::uint8_t> pop_under(const std::vector<std::uint8_t>& row, std::int32_t left,
                                                    std::int32_t pitch, std::int32_t x) noexcept;

// The colonists a click on `pop` picks up: it and every identical one after it (docs/re/colony-jobs.md).
[[nodiscard]] std::vector<std::uint8_t> pops_picked_up(const std::vector<sim::PopSight>& pops, std::uint8_t pop);

}  // namespace openmoo2::ui
