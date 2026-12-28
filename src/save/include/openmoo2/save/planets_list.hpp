// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the planets list view (docs/re/planets-list.md): the planets the viewer has explored and could
// still settle, with the facts of their rows and the flags of the five display restrictions, plus the star map. Only
// reads.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/planet_prospects.hpp"
#include "openmoo2/sim/planets_list_view.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/sees_all.hpp"

namespace openmoo2::save {

// Offsets inside the player record that the list reads.
inline constexpr std::size_t kPlayerShipRangeOffset = 0x324;  // s16 parsecs; the "extended range" is 3/2 of it
inline constexpr std::size_t kPlayerFoodPickOffset = 0x8A1;   // the race's bonus per colonist: then industry, research
inline constexpr std::size_t kPlayerLightGravityOffset = 0x8A9;                  // race pick: light gravity world
inline constexpr std::size_t kPlayerHeavyGravityOffset = 0x8AA;                  // race pick: heavy gravity world
inline constexpr std::size_t kPlayerGalacticLoreOffset = sim::kSeesAllLoreByte;  // a hired officer has the lore skill
inline constexpr std::size_t kPlayerTreatyOffset = 0x627;                        // + other empire: 2 = alliance

// The production penalty in percent a planet of `gravity` (0 low, 1 normal, 2 heavy) costs a race, as the list shows
// it.
// The facts box of a planet (sim::planet_prospects) with the planet's maximum population for the viewer.
struct PlanetFactsBox {
    sim::PlanetProspects prospects{};
    std::int32_t max_population = 0;
};
// The info box of one planet.
[[nodiscard]] Expected<PlanetFactsBox, SaveError> to_planet_facts(const SaveFile& save, sim::PlayerId viewer,
                                                                  std::uint16_t planet, const sim::EconomyRules& rules,
                                                                  std::string_view name,
                                                                  const sim::ViewOptions& options);

// The owner number of the monster at a star that the viewer is told of: he sees it on his map, or he knows the galaxy
// and fix.ui.unseen_guard is on. The list, its question and the relocations of the fleets screen say the same.
[[nodiscard]] std::optional<int> known_guard(const SaveFile& save, sim::PlayerId viewer, int star,
                                             std::string_view name, const sim::ViewOptions& options);
// fix.ui.unseen_guard: the galaxy as who knows all of it sees it, to take the monsters and invaders at a star from;
// nullopt without the switch (options.name_unseen_guards) or without that knowledge.
[[nodiscard]] std::optional<sim::GalaxyView> known_guards_view(const SaveFile& save, sim::PlayerId viewer,
                                                               std::string_view name, const sim::ViewOptions& options);
// fix.ui.unseen_guard: adds those guards to the fleets of the star's box, and the guard of a black hole to its panel.
void add_known_guard(sim::StarSystemView& view, const SaveFile& save, sim::PlayerId viewer, std::string_view name,
                     const sim::ViewOptions& options);

// Production lost by a race on a planet of this gravity. The original's list doubles it for a heavy gravity race on a
// planet with little gravity; `fixed` gives what the economy takes.
[[nodiscard]] int gravity_penalty(bool light_gravity_race, bool heavy_gravity_race, int gravity, bool fixed) noexcept;

// Whether the list works out the trips of the viewer's colony and outpost ships to every star. Left out, every star is
// refused to them (PlanetsListShip::eta 255): for who asks only about planets, guards or free ships, or brings the
// trips himself (#1957).
enum class ListTrips : std::uint8_t { planned, left_out };
// Fails like to_economy_state for a bad table count and like read_galaxy_block for a damaged galaxy block.
[[nodiscard]] Expected<sim::PlanetsListView, SaveError> to_planets_list_view(const SaveFile& save, sim::PlayerId viewer,
                                                                             const sim::EconomyRules& rules,
                                                                             std::string_view name,
                                                                             const sim::ViewOptions& options,
                                                                             ListTrips trips = ListTrips::planned);
// The trip of one of those ships to one star as the list plans it: by the rules a save alone can answer.
void plan_list_trip(const SaveFile& save, const sim::PlanetsListView& view, sim::PlanetsListShip& ship,
                    std::size_t star);

}  // namespace openmoo2::save
