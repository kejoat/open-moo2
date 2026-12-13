#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::sim {

GalaxyView galaxy_view(const GameState& state, PlayerId viewer) {
    GalaxyView v;
    v.viewer = viewer;
    v.width = state.galaxy.width;
    v.height = state.galaxy.height;
    v.stars.reserve(state.galaxy.stars.size());
    for (const Star& s : state.galaxy.stars) {
        v.stars.push_back({.x = s.x, .y = s.y, .size = s.size, .spectral = s.spectral});
    }
    v.nebulae = state.galaxy.nebulae;
    return v;
}

}  // namespace openmoo2::sim
