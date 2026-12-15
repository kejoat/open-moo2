#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::sim {
namespace {

// The empire a star shows as its owner to `viewer` (docs/re/galaxy-map.md "Star names"): the viewer itself when it has
// a colony there, else the empire with the most colonies among those it has met (lowest number on a tie), else none.
// The original recomputes the star's owner byte this way before drawing; the byte in the save is not used.
std::uint8_t visible_owner(const Star& star, const Empire& viewer_empire, PlayerId viewer) noexcept {
    const auto counted = [&](std::size_t empire) {
        return empire == viewer || ((viewer_empire.known >> empire) & 1U) != 0;
    };
    if (viewer < kMaxPlayers && star.colonies[viewer] > 0) {
        return static_cast<std::uint8_t>(viewer);
    }
    std::uint8_t best = kNoOwner;
    std::uint8_t best_count = 0;
    for (std::size_t empire = 0; empire < kMaxPlayers; ++empire) {
        if (counted(empire) && star.colonies[empire] > best_count) {
            best = static_cast<std::uint8_t>(empire);
            best_count = star.colonies[empire];
        }
    }
    return best;
}

}  // namespace

GalaxyView galaxy_view(const GameState& state, PlayerId viewer) {
    GalaxyView v;
    v.viewer = viewer;
    v.width = state.galaxy.width;
    v.height = state.galaxy.height;
    v.stars.reserve(state.galaxy.stars.size());
    const Empire none{};
    const Empire& me = viewer < state.empires.size() ? state.empires[viewer] : none;
    for (const Star& s : state.galaxy.stars) {
        StarSight sight{.x = s.x, .y = s.y, .size = s.size, .spectral = s.spectral, .name = s.name};
        // An owner's colour needs a colony of the viewer or of an empire it has met; otherwise an explored star shows
        // its name in the plain colour (verified with save variants 2026-12-15, issues #74 and #91).
        const std::uint8_t owner = visible_owner(s, me, viewer);
        if (owner < state.empires.size()) {
            sight.name_tone = NameTone::owner;
            sight.owner_colour = state.empires[owner].colour;
        } else if (viewer < kMaxPlayers && ((s.explored_by >> viewer) & 1U) != 0) {
            sight.name_tone = NameTone::plain;
        }
        v.stars.push_back(std::move(sight));
    }
    v.nebulae = state.galaxy.nebulae;
    return v;
}

}  // namespace openmoo2::sim
