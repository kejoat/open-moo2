#pragma once
// What one player knows about the galaxy (ADR 0005: the UI and every non-classic AI read the game through a player
// view, never the raw state). Every star and nebula is visible to everyone, as on the original's galaxy map
// (unexplored stars are drawn too; verified 2026-12-13). Star names, owners and fleets come with the rules that decide
// who has seen what.
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/galaxy.hpp"

namespace openmoo2::sim {

// How the galaxy map labels a star (docs/re/galaxy-map.md "Star names"): not at all, in the plain colour (explored),
// or in the colour of the empire that owns a colony there and is known to the viewer.
enum class NameTone : std::uint8_t { hidden, plain, owner };

struct StarSight {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t size = 0;
    StarClass spectral = StarClass::blue;
    std::string name{};
    NameTone name_tone = NameTone::hidden;
    std::uint8_t owner_colour = 0;  // empire colour number for NameTone::owner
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
