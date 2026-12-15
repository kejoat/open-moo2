// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the colony screen puts its buildings (docs/re/colony-screen.md "The building grid", verified pixel for pixel on
// two saves): a 6 x 6 grid filled by random placement with the game's generator seeded with the colony index. The
// original runs this every time the screen opens and restores the game's generator afterwards; here the layout uses a
// generator of its own (sim::Rng), so the simulation's stream is never touched.
#include <array>
#include <cstdint>
#include <vector>

#include "openmoo2/sim/colony_view.hpp"

namespace openmoo2::ui {

inline constexpr int kGridSide = 6;
// Houses drawn by the grid: the four house pictures (building ids), chosen in turn.
inline constexpr std::array<std::uint8_t, 4> kHouseIds{3, 0x0E, 0x28, 0x29};
inline constexpr std::uint8_t kGridFiller = 8;  // the picture the original's id -1 stands for

struct ColonyLayout {
    // cell[a][b]: 0 = empty, else a picture id (building id 1..48; houses are the ids of kHouseIds).
    std::array<std::array<std::uint8_t, kGridSide>, kGridSide> cell{};
    std::vector<std::uint8_t> satellites{};  // building ids of the satellite pictures, in drawing order
};

[[nodiscard]] ColonyLayout build_colony_layout(const sim::ColonyView& view);

// The fixed back-to-front order in which the cells are drawn (36 pairs (a, b)).
[[nodiscard]] const std::array<std::array<std::uint8_t, 2>, 36>& cell_draw_order() noexcept;

}  // namespace openmoo2::ui
