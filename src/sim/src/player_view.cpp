#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::sim {

GalaxyView galaxy_view(const GameState& state, PlayerId viewer) {
    GalaxyView v;
    v.viewer = viewer;
    v.width = state.galaxy.width;
    v.height = state.galaxy.height;
    v.stars.reserve(state.galaxy.stars.size());
    const Empire* me = viewer < state.empires.size() ? &state.empires[viewer] : nullptr;
    const std::uint8_t known = me != nullptr ? me->known : 0;
    for (const Star& s : state.galaxy.stars) {
        StarSight sight{.x = s.x, .y = s.y, .size = s.size, .spectral = s.spectral, .name = s.name};
        // An owner's colour needs a colony of an empire the viewer knows; otherwise an explored star shows its name
        // in the plain colour (docs/re/galaxy-map.md, verified with save variants 2026-12-15).
        if (s.owner < kMaxPlayers && (s.colony_owners & known) != 0 && s.owner < state.empires.size()) {
            sight.name_tone = NameTone::owner;
            sight.owner_colour = state.empires[s.owner].colour;
        } else if (viewer < kMaxPlayers && ((s.explored_by >> viewer) & 1U) != 0) {
            sight.name_tone = NameTone::plain;
        }
        v.stars.push_back(std::move(sight));
    }
    v.nebulae = state.galaxy.nebulae;
    return v;
}

}  // namespace openmoo2::sim
