// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// E string numbers of the words the planet screens print (docs/re/colonies-list.md "Texts", docs/re/planets-list.md):
// the planet size, climate, gravity and mineral class words, and the first planet special text. The words come from the
// player's own data at run time; only their numbers are ours.
#include <array>
#include <cstddef>

namespace openmoo2::ui {

inline constexpr std::array<std::size_t, 5> kPlanetSizeWords{683, 480, 371, 360, 323};
inline constexpr std::array<std::size_t, 10> kPlanetClimateWords{539, 719, 720, 721, 722, 399, 501, 184, 723, 303};
inline constexpr std::array<std::size_t, 3> kPlanetGravityWords{687, 688, 689};
inline constexpr std::array<std::size_t, 5> kPlanetMineralWords{684, 423, 685, 450, 686};
inline constexpr std::size_t kPlanetSpecialWordBase = 697;  // + the planet special code

}  // namespace openmoo2::ui
