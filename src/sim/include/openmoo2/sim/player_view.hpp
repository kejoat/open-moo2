#pragma once
// What one player knows about the galaxy (ADR 0005: the UI and every non-classic AI read the game through a player
// view, never the raw state). For now every star and nebula is visible to everyone, as on the original's galaxy map
// (unexplored stars are drawn too; verified 2026-12-13). Star names, owners and fleets come with the rules that decide
// who has seen what.
#include <cstdint>
#include <vector>

#include "openmoo2/sim/galaxy.hpp"

namespace openmoo2::sim {

struct StarSight {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t size = 0;
    StarClass spectral = StarClass::blue;
};

struct GalaxyView {
    PlayerId viewer = 0;
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::vector<StarSight> stars{};  // in star-table order (the original draws them in this order)
    std::vector<Nebula> nebulae{};   // in table order
};

[[nodiscard]] GalaxyView galaxy_view(const GameState& state, PlayerId viewer);

}  // namespace openmoo2::sim
