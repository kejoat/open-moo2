// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the colony screen puts its buildings (docs/re/colony-screen.md "The building grid", verified pixel for pixel on
// two saves): a 6 x 6 grid filled by random placement with the game's generator seeded with the colony index. The
// original runs this every time the screen opens and restores the game's generator afterwards; here the layout uses a
// generator of its own (sim::Rng), so the simulation's stream is never touched.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "openmoo2/sim/colony_view.hpp"

namespace openmoo2::ui {

inline constexpr int kGridSide = 6;
// Houses drawn by the grid: the four house pictures (building ids), chosen in turn.
inline constexpr std::array<std::uint8_t, 4> kHouseIds{3, 0x0E, 0x28, 0x29};
inline constexpr std::uint8_t kGridFiller = 8;  // the picture the original's id -1 stands for

// A plant of the landscape: the COLVEGGI.LBX entry and the point its picture is drawn bottom-centred at.
struct Plant {
    std::uint16_t entry = 0;
    std::int16_t x = 0;
    std::int16_t y = 0;
};

// Width and height of a COLVEGGI.LBX picture (the original draws its random plant offsets from them); without it no
// plants are placed.
using PlantSizeFn = std::function<std::pair<int, int>(std::size_t entry)>;

// What is drawn on the colony's ground.
struct ColonyLayout {
    // cell[a][b]: 0 = empty, else a picture id (building id 1..48; houses are the ids of kHouseIds).
    std::array<std::array<std::uint8_t, kGridSide>, kGridSide> cell{};
    std::vector<std::uint8_t> satellites{};  // building ids of the satellite pictures, in drawing order
    std::vector<std::uint16_t> roads{};      // COLROADS.LBX entries of the road segments, in drawing order
    // Up to two plants per cell, drawn right before the cell's building (docs/re/colony-screen.md "Decoration").
    std::array<std::array<std::vector<Plant>, kGridSide>, kGridSide> plants{};
};

[[nodiscard]] ColonyLayout build_colony_layout(const sim::ColonyView& view, const PlantSizeFn& plant_size = {});

// The grid as the ground combat screen fills it (docs/re/ground-combat-screen.md section 4): at most 18 buildings and
// houses, one after the other from the farthest cell forwards instead of at random. Only `cell` is filled.
inline constexpr int kBattlefieldBuildings = 18;
[[nodiscard]] ColonyLayout build_battlefield_layout(const sim::ColonyView& view);

// The troops of a ground combat stay below this row when the front cells are empty. The colony of that screen itself
// leaves them so: its buildings begin at the back.
inline constexpr std::int32_t kGroundHorizon = 381;
// The row the troops of a ground combat stay below when this is the colony that was shown last (0xB77A6): 430 with
// something in one of the four front cells, 404 in the next row, else 381.
[[nodiscard]] std::int32_t ground_horizon(const ColonyLayout& shown) noexcept;

// Whether a building stands now that was missing before: its sale was taken back while the screen is open. The placing
// that is kept has a ruin there or no place at all.
[[nodiscard]] bool building_came_back(const sim::ColonyView& before, const sim::ColonyView& now) noexcept;

// The cell (a, b) with a building under the pointer: the mouse fields are boxes round the middle of each cell (from 20
// left and 30 above to 20 right and 10 below), front cells first; a pointer in no box takes the cell whose ground it is
// over. nullopt over empty ground.
[[nodiscard]] std::optional<std::pair<std::uint8_t, std::uint8_t>> building_cell_at(const ColonyLayout& layout, int x,
                                                                                    int y) noexcept;

// The original's pictures end at the edges of its 640 columns, and with them the roads round the outermost corners and
// the buildings of the cells (0, 5) and (5, 0). On a wide canvas the missing end is taken from the same thing one place
// further along the ground's front edge: a picture moved by (x, y), shown only beside the 640 columns.
struct EdgeRoad {
    std::uint16_t entry = 0;  // COLROADS.LBX
    std::int16_t x = 0;
    std::int16_t y = 0;
    bool right = false;  // beyond the right edge
};
[[nodiscard]] std::vector<EdgeRoad> colony_edge_roads(const ColonyLayout& layout);
// One of the two buildings cut off at the edges of the 640 columns, and where its rest is taken from.
struct EdgeCell {
    std::uint8_t a = 0;  // the cell whose building is cut off
    std::uint8_t b = 0;
    std::uint8_t from_a = 0;  // the cell whose picture has the rest
    std::uint8_t from_b = 0;
    std::int16_t x = 0;
    std::int16_t y = 0;
};
[[nodiscard]] std::array<EdgeCell, 2> colony_edge_cells() noexcept;  // the left and the right one

// The fixed back-to-front order in which the cells are drawn (36 pairs (a, b)).
[[nodiscard]] const std::array<std::array<std::uint8_t, 2>, 36>& cell_draw_order() noexcept;

}  // namespace openmoo2::ui
