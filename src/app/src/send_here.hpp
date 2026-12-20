// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A colony or outpost ship sent from the planets list to a planet of the star where it already stands (#313).
#include <cstdint>

#include "openmoo2/save/save.hpp"

namespace openmoo2::app {

// The Remake asks at once whether to settle; the original lays a course with "ETA 0 turns" and never settles
// (docs/re/planets-list.md "Sending ships", verified 2026-12-20), and Classic keeps that. True when the ship is in
// orbit at `star` (not on its way, no move order) and the game is not Classic.
[[nodiscard]] bool send_settles_here(const save::SaveFile& file, std::uint16_t ship, std::uint16_t star,
                                     bool classic) noexcept;

}  // namespace openmoo2::app
