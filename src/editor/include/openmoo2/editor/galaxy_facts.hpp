// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the guide of the campaign editor knows about a galaxy (docs/design/campaign-editor-steps.md section 1, #1638):
// where the stars and the homes are, how far it is, how many planets are near. Whole numbers only; the program makes
// the galaxy exactly as the game will (app/campaign_editor.cpp).
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/galaxy.hpp"

namespace openmoo2::editor {

struct StarFact {
    std::int32_t x = 0, y = 0;  // galaxy units, 30 a parsec
    sim::StarClass spectral = sim::StarClass::yellow;
    std::uint8_t size = 0;  // 0 large .. 2 small
    int home = -1;          // of this empire: 0 the player, 1 the first opponent ...; -1 = nobody's
    int bodies = 0;         // planets, asteroids and gas giants: something can be built there
    int good = 0;           // planets whose people can feed themselves
    bool guarded = false;   // a monster is there
    std::string name{};     // as the game calls it, "" = not known
    [[nodiscard]] bool can_be_settled() const noexcept { return bodies > 0 && spectral != sim::StarClass::black_hole; }
};

struct GalaxyFacts {
    std::int32_t width = 1, height = 1;
    std::vector<StarFact> stars{};
    std::string fingerprint{};  // campaign::map_fingerprint
    // By empire: its people sign no treaty but peace (docs/re/diplomacy-audience.md, "The restricted menu").
    std::vector<bool> no_treaties{};
};

// Whole parsecs from star to star, rounded up; and the turns the first ships of a game need for them.
[[nodiscard]] int parsecs_between(const GalaxyFacts& galaxy, int from, int to) noexcept;
[[nodiscard]] int turns_between(const GalaxyFacts& galaxy, int from, int to) noexcept;
// The home of an empire, -1 = not in this galaxy.
[[nodiscard]] int home_of(const GalaxyFacts& galaxy, int empire) noexcept;

// The galaxy as the player of the map will find it.
struct Neighbourhood {
    int neighbour = -1;  // turns to the nearest opponent, -1 = there is none
    int good_near = 0;   // good planets that are nearer to the player than to every opponent, his own system left out
    int near = 0;        // systems of that kind in which something can be settled
    int systems = 0;     // all systems that can be settled
};
[[nodiscard]] Neighbourhood look_around(const GalaxyFacts& galaxy);

// The nearest free star with a good planet for a place that is to be settled, none of `taken`; -1 = there is none.
[[nodiscard]] int fitting_star(const GalaxyFacts& galaxy, const std::vector<int>& taken = {});

// The next star from `from` in a direction (one of the two is 0), for the arrow keys: the nearest one that lies more
// that way than beside it. `from` when there is none.
[[nodiscard]] int star_beside(const GalaxyFacts& galaxy, int from, int right, int down) noexcept;

}  // namespace openmoo2::editor
