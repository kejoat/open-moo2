// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The planets screen's view of a save: the planets an empire may settle, its colony ships and the small star map.
#include "openmoo2/save/planets_list.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/trip_planner.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/sees_all.hpp"

namespace openmoo2::save {
namespace {

constexpr std::size_t kStarSpecialOffset = 0x28;   // star special code
constexpr std::size_t kStarWormholeOffset = 0x29;  // partner star, 0xFF none

constexpr std::size_t kPlayerWaterDwellerOffset = 0x8AB;
constexpr std::size_t kPlayerTolerantOffset = 0x8B6;
constexpr std::size_t kPlayerTechOffset = 0x117;
constexpr std::size_t kPlayerFastShipsOffset = 0x8BC;  // the hyperspace flux does not stop its ships
constexpr std::size_t kStarVisitedOffset = 0x33;       // bit n = empire n explored the star
constexpr std::size_t kStarColonizedOffset = 0x38;     // bit n = empire n has a colony or outpost there
constexpr std::size_t kColonyOutpostByte = 6;
// The ship kind byte offset (kShipKindOffset) comes from game_state.hpp.
constexpr std::size_t kShipOrderWordOffset = 0x1C;
constexpr std::size_t kShipOrderFlagOffset = 0x24;
constexpr std::uint8_t kBlackHole = 6;
constexpr std::uint8_t kGuardSpecial = 9;  // star special: a monster guards the star
constexpr std::uint8_t kBrownStar = 5;
constexpr std::uint16_t kOrbitLimit = 500;
constexpr std::uint16_t kOrderedBase = 1000;
constexpr std::uint16_t kOrderedEnd = 1500;
constexpr std::uint8_t kColonyShipKind = 1;
constexpr std::uint8_t kOutpostShipKind = 4;

// A signed 16-bit value of a player record.
std::int16_t s16_at(std::span<const std::uint8_t> raw, std::size_t at) {
    return static_cast<std::int16_t>(raw[at] | (raw[at + 1] << 8));
}

// What the tests of a planet's row need about the viewer.
struct Context {
    const SaveFile& save;
    const sim::GalaxyView& view;  // the fleets the viewer sees (the original's ship stacks)
    sim::PlayerId viewer;
    const Player& me;
    bool all_seeing;
    int range;  // the extended range in parsecs
    std::int64_t range_sq;
};

bool visited_by(const Star& star, std::size_t empire) {
    return sim::empire_mask_has(star.raw, kStarVisitedOffset, empire);
}

// Some star T where `empire` has a colony within the range and whose lane to `s` is not blocked (the lane test is the
// original's: bit s of T's lane bits).
bool near_colony_of(const Context& c, std::size_t s, std::size_t empire) {
    const Star& from = c.save.stars[s];
    for (std::size_t t = 0; t < c.save.star_count && t < c.save.stars.size(); ++t) {
        const Star& other = c.save.stars[t];
        if (!sim::empire_mask_has(other.raw, kStarColonizedOffset, empire)) {
            continue;
        }
        const std::int64_t dx = static_cast<std::int64_t>(from.x) - other.x;
        const std::int64_t dy = static_cast<std::int64_t>(from.y) - other.y;
        // The distance first: from star 72 on the lane test asks every star of the galaxy (#1516).
        if (dx * dx + dy * dy <= c.range_sq && !star_lane_blocked(c.save, t, s)) {
            return true;
        }
    }
    return false;
}

// The star is the empire's own, in range of its colonies, or the other end of a wormhole it has explored is.
bool star_in_range_of(const Context& c, std::size_t s, std::size_t empire) {
    const Star& star = c.save.stars[s];
    if (sim::empire_mask_has(star.raw, kStarColonizedOffset, empire) || near_colony_of(c, s, empire)) {
        return true;
    }
    const std::uint8_t partner = star.raw[kStarWormholeOffset];
    return partner != 0xFF && partner < c.save.stars.size() && visited_by(c.save.stars[partner], empire) &&
           near_colony_of(c, partner, empire);
}

// The viewer's range, or that of an ally (treaty state 2 in the viewer's record).
bool star_in_range(const Context& c, std::size_t s) {
    if (star_in_range_of(c, s, c.viewer)) {
        return true;
    }
    for (std::size_t other = c.save.player_count; other-- > 0;) {
        if (other == c.viewer) {
            continue;
        }
        if (sim::empire_u8(c.me.raw, kPlayerTreatyOffset, other) == 2 && star_in_range_of(c, s, other)) {
            return true;
        }
    }
    return false;
}

// A colony of another empire on the star, or ships of another owner the viewer sees in orbit there.
bool enemy_at(const Context& c, std::size_t s) {
    const Star& star = c.save.stars[s];
    for (const std::uint16_t number : star.orbit) {
        if (number == 0xFFFFU || number >= c.save.planets.size()) {
            continue;
        }
        const std::uint16_t colony = c.save.planets[number].colony;
        if (colony != 0xFFFFU && colony < c.save.colonies.size() && c.save.colonies[colony].owner != c.viewer) {
            return true;
        }
    }
    // Ships count when the viewer sees them (the original walks its list of ship stacks, which holds what the viewer's
    // scanners show) and sit in orbit at the star (not ordered away: their word is 1000 + the destination).
    return std::any_of(c.view.fleets.begin(), c.view.fleets.end(), [&](const sim::FleetSight& f) {
        return f.star == s && f.spot != sim::FleetSpot::star_ordered && f.spot != sim::FleetSpot::in_transit &&
               f.owner != c.viewer;
    });
}

// The monster in orbit at the star that the viewer may be told of, the first such one of the ship table. Monsters are
// seen only at visited stars or by scanners; with fix.ui.unseen_guard whoever knows the planets of an unvisited star is
// told of any monster there. Otherwise one has to be in sight: in the Remake the one that is named
// (guard_in_sight_only), in Classic any of them.
const Ship* monster_at(const SaveFile& save, const sim::GalaxyView& view, bool all_seeing, std::size_t s,
                       const sim::ViewOptions& options) {
    const auto in_sight = [&](int owner) {
        return std::ranges::any_of(view.fleets, [&](const sim::FleetSight& f) {
            return f.star == s && f.spot != sim::FleetSpot::star_ordered && f.spot != sim::FleetSpot::in_transit &&
                   (options.guard_in_sight_only ? f.owner == owner : view.layout.special(f.owner));
        });
    };
    for (const Ship& ship : save.ships) {
        if (ship.used() && ship.mode == 0 && view.layout.special(ship.owner) && ship.star_or_trip == s &&
            ((options.name_unseen_guards && all_seeing) || in_sight(ship.owner))) {
            return &ship;
        }
    }
    return nullptr;
}

// The viewer's ships that can still move, in the order of the original's ship stacks (0x5D41E, 0x5DDE0): a stack is the
// ships at one place with the same star word, the stacks stand in the order of their first ship in the table; inside a
// stack the warships, the colony ships, the transports, the outpost ships.
std::vector<std::size_t> ships_by_stack(const SaveFile& save, sim::PlayerId viewer) {
    std::vector<std::vector<sim::FleetsShip>> stacks;
    for (std::size_t slot = 0; slot < save.ships.size(); ++slot) {
        const Ship& ship = save.ships[slot];
        if (!ship.used() || ship.owner != viewer || ship.mode >= 3) {
            continue;
        }
        const auto here = std::ranges::find_if(stacks, [&](const std::vector<sim::FleetsShip>& stack) {
            const Ship& first = save.ships[stack.front().slot];
            return first.star_or_trip == ship.star_or_trip && first.x == ship.x && first.y == ship.y;
        });
        auto& stack = here != stacks.end() ? *here : stacks.emplace_back();
        sim::FleetsShip entry;
        entry.slot = static_cast<std::uint16_t>(slot);
        entry.picture = ship.raw[kShipPictureOffset];
        entry.hull = ship.raw[kShipHullOffset];
        entry.kind = ship.raw[kShipKindOffset];
        stack.push_back(std::move(entry));
    }
    std::vector<std::size_t> slots;
    for (auto& stack : stacks) {
        sim::sort_fleet_ships(stack);
        for (const sim::FleetsShip& ship : stack) {
            slots.push_back(ship.slot);
        }
    }
    return slots;
}

// The ship is in orbit, or ordered to a star without an order to settle a planet there.
bool not_colonizing(const Ship& ship) {
    const bool in_orbit = ship.star_or_trip < kOrbitLimit;
    const bool ordered = ship.star_or_trip >= kOrderedBase && ship.star_or_trip < kOrderedEnd;
    const std::uint16_t flag =
        static_cast<std::uint16_t>(ship.raw[kShipOrderFlagOffset] | (ship.raw[kShipOrderFlagOffset + 1] << 8));
    const std::uint16_t word =
        static_cast<std::uint16_t>(ship.raw[kShipOrderWordOffset] | (ship.raw[kShipOrderWordOffset + 1] << 8));
    return in_orbit || (ordered && !(flag == 1 && word != 0xFFFFU));
}

}  // namespace

std::optional<int> known_guard(const SaveFile& save, sim::PlayerId viewer, int star, std::string_view name,
                               const sim::ViewOptions& options) {
    const auto game = to_game_state(save, name);
    if (!game || star < 0 || viewer >= save.players.size()) {
        return std::nullopt;
    }
    const Ship* guard =
        monster_at(save, sim::galaxy_view(*game, viewer, options), sim::empire_sees_all(save.players[viewer].raw),
                   static_cast<std::size_t>(star), options);
    return guard != nullptr ? std::optional{int{guard->owner}} : std::nullopt;
}

std::optional<sim::GalaxyView> known_guards_view(const SaveFile& save, sim::PlayerId viewer, std::string_view name,
                                                 const sim::ViewOptions& options) {
    if (!options.name_unseen_guards || viewer >= save.players.size() ||
        !sim::empire_sees_all(save.players[viewer].raw)) {
        return std::nullopt;
    }
    auto game = to_game_state(save, name);
    if (!game || viewer >= game->empires.size()) {
        return std::nullopt;
    }
    game->empires[viewer].all_seeing = true;
    return sim::galaxy_view(*game, viewer, options);
}

void add_known_guard(sim::StarSystemView& view, const SaveFile& save, sim::PlayerId viewer, std::string_view name,
                     const sim::ViewOptions& options) {
    const auto all = known_guards_view(save, viewer, name, options);
    if (!all || view.star >= save.stars.size()) {
        return;
    }
    sim::StarSystemView seen_by_all;
    seen_by_all.star = view.star;
    sim::fill_system_fleets(seen_by_all, *all);
    // Every monster or invader fleet at the star that the box lacks, also beside one the viewer sees.
    for (sim::SystemFleet& f : seen_by_all.fleets) {
        if (all->layout.special(f.owner) &&
            std::ranges::none_of(view.fleets, [&](const sim::SystemFleet& g) { return g.owner == f.owner; })) {
            OPENMOO2_LOG_DEBUG("save", "star {}: the box of empire {} shows the guard of owner {}", view.star, viewer,
                               f.owner);
            view.fleets.push_back(std::move(f));
        }
    }
    // A black hole has no planets: its guard has a panel of its own.
    const Star& star = save.stars[view.star];
    if (star.color == kBlackHole && star.raw[kStarSpecialOffset] == kGuardSpecial) {
        view.monster_guard = true;
    }
}

int gravity_penalty(bool light_gravity_race, bool heavy_gravity_race, int gravity, bool fixed) noexcept {
    if (fixed && heavy_gravity_race && gravity == 0) {
        return 25;
    }
    const bool normal_race = !light_gravity_race && !heavy_gravity_race;
    if ((light_gravity_race && gravity == 2) || (normal_race && gravity == 2) || (heavy_gravity_race && gravity == 0)) {
        return 50;
    }
    if ((light_gravity_race && gravity == 1) || (normal_race && gravity == 0)) {
        return 25;
    }
    return 0;
}

Expected<PlanetFactsBox, SaveError> to_planet_facts(const SaveFile& save, sim::PlayerId viewer, std::uint16_t planet,
                                                    const sim::EconomyRules& rules, std::string_view name,
                                                    const sim::ViewOptions& options) {
    auto state = to_economy_state_for(save, viewer, options, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    if (viewer >= save.players.size() || planet >= save.planets.size()) {
        return Unexpected{SaveError{.code = SaveErrorCode::value_out_of_range,
                                    .file = std::string{name},
                                    .message = std::format("{}: no facts for planet {} of {} and empire {} of {}", name,
                                                           planet, save.planets.size(), viewer, save.players.size())}};
    }
    constexpr std::uint8_t kKnown = 3;
    const Planet& p = save.planets[planet];
    const auto& raw = save.players[viewer].raw;
    const sim::PlanetProspectInput in{.climate = p.type,
                                      .gravity = p.gravity,
                                      .mineral = p.richness,
                                      .food = p.base_food,
                                      .special = p.special,
                                      .food_pick = static_cast<std::int8_t>(raw[kPlayerFoodPickOffset]),
                                      .industry_pick = static_cast<std::int8_t>(raw[kPlayerFoodPickOffset + 1]),
                                      .research_pick = static_cast<std::int8_t>(raw[kPlayerFoodPickOffset + 2]),
                                      .light_gravity = raw[kPlayerLightGravityOffset] != 0,
                                      .heavy_gravity = raw[kPlayerHeavyGravityOffset] != 0,
                                      .water_dweller = raw[kPlayerWaterDwellerOffset] != 0,
                                      .no_climate_upkeep = raw[kPlayerTolerantOffset] != 0 && !options.planet_numbers,
                                      .food_anywhere = raw[kPlayerTechOffset + 0x1D] == kKnown,
                                      .industry_plus_one = raw[kPlayerTechOffset + 0x6C] == kKnown,
                                      .research_plus_one = raw[kPlayerTechOffset + 0x54] == kKnown};
    const sim::Economy economy(*state, rules);
    return PlanetFactsBox{.prospects = sim::planet_prospects(rules, in),
                          .max_population = economy.max_population(planet, viewer)};
}

void plan_list_trip(const SaveFile& save, const sim::PlanetsListView& view, sim::PlanetsListShip& ship,
                    std::size_t star) {
    if (view.hyperspace_flux && !view.flies_through_flux) {  // the trip planner refuses every trip
        ship.eta[star] = kNoEta;
        ship.blocked[star] = 0;
        return;
    }
    const TripPlan plan = plan_trip(save, ship.slot, star);
    ship.eta[star] = plan.ok ? plan.eta : kNoEta;
    ship.blocked[star] = plan.blocked ? 1 : 0;
}

Expected<sim::PlanetsListView, SaveError> to_planets_list_view(const SaveFile& save, sim::PlayerId viewer,
                                                               const sim::EconomyRules& rules, std::string_view name,
                                                               const sim::ViewOptions& options, ListTrips trips) {
    auto state = to_economy_state_for(save, viewer, options, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    auto galaxy = read_galaxy_block(save, name);
    if (!galaxy) {
        return Unexpected{galaxy.error()};
    }
    if (viewer >= save.player_count || viewer >= save.players.size()) {
        return Unexpected{
            SaveError{.code = SaveErrorCode::count_out_of_range,
                      .file = std::string{name},
                      .offset = kPlayerCountOffset,
                      .message = std::format("{}: viewer {} outside the {} players", name, viewer, save.player_count)}};
    }
    auto game = to_game_state(save, name);
    if (!game) {
        return Unexpected{game.error()};
    }
    const sim::GalaxyView seen = sim::galaxy_view(*game, viewer, options);
    const sim::Economy economy(*state, rules);
    const Player& me = save.players[viewer];
    const bool all_seeing = sim::empire_sees_all(me.raw);
    const int range = (3 * s16_at(me.raw, kPlayerShipRangeOffset)) / 2;
    const Context ctx{save, seen, viewer, me, all_seeing, range, static_cast<std::int64_t>(range) * range * 900};
    const bool light_gravity = me.raw[kPlayerLightGravityOffset] != 0;
    const bool heavy_gravity = me.raw[kPlayerHeavyGravityOffset] != 0;

    sim::PlanetsListView out;
    out.viewer = viewer;
    out.viewer_colour = me.raw[kPlayerColourOffset];
    out.map_scale = galaxy->whole_galaxy_scale;
    out.hyperspace_flux = game->hyperspace_flux;
    out.flies_through_flux = me.raw[kPlayerFastShipsOffset] != 0;
    const MapShift shift = small_map_shift(*galaxy);

    // The small map's stars.
    const std::size_t star_count = std::min<std::size_t>(save.star_count, save.stars.size());
    for (std::size_t s = 0; s < star_count; ++s) {
        const Star& star = save.stars[s];
        sim::PlanetsMapStar mark;
        mark.x = static_cast<std::uint16_t>(star.x + shift.x);
        mark.y = static_cast<std::uint16_t>(star.y + shift.y);
        mark.name = star.name;
        mark.explored = visited_by(star, viewer) || all_seeing;
        mark.black_hole = star.color == kBlackHole;
        // Recomputed from the colonies, not the stored byte (verified: a save with stale marks shows the same map).
        const int home = star_mark(save, star, viewer, all_seeing);
        const std::uint8_t owner = static_cast<std::uint8_t>(home);
        const bool has_home = home >= 0 && owner < save.players.size();
        if (has_home) {
            mark.home_colour = static_cast<std::int8_t>(save.players[owner].raw[kPlayerColourOffset]);
        }
        if (star.color == kBlackHole) {
            mark.marker = 10;
        } else if (star.color == kBrownStar && !(has_home && options.owners_at_brown_stars)) {
            mark.marker = 8;
        } else if (has_home) {
            mark.marker = sim::colour_picture(save.players[owner].raw[kPlayerColourOffset]);
        }
        out.stars.push_back(mark);
    }

    // A row per planet of an explored star without a colony of the viewer.
    const std::size_t planet_count = std::min<std::size_t>(save.planet_count, save.planets.size());
    for (std::size_t p = 0; p < planet_count; ++p) {
        const Planet& planet = save.planets[p];
        if (planet.kind != 3 || planet.star >= star_count) {
            continue;
        }
        const Star& star = save.stars[planet.star];
        const bool has_colony = planet.colony != 0xFFFFU && planet.colony < save.colonies.size();
        const Colony* colony = has_colony ? &save.colonies[planet.colony] : nullptr;
        if (colony != nullptr && (colony->owner == viewer || colony->raw[kColonyOutpostByte] != 0)) {
            continue;  // the viewer's own colony, or any outpost
        }
        if (star.color == kBlackHole || !(visited_by(star, viewer) || all_seeing)) {
            continue;
        }
        sim::PlanetsListPlanet row;
        row.planet = static_cast<std::uint16_t>(p);
        row.star = planet.star;
        std::size_t place = 0;
        for (const std::uint16_t number : star.orbit) {
            if (number != 0xFFFFU) {
                ++place;
            }
            if (number == p) {
                break;
            }
        }
        row.name = std::format("{} {}", star.name, roman_planet_number(place));
        row.climate = planet.type;
        row.size = planet.size;
        row.gravity = planet.gravity;
        row.richness = planet.richness;
        row.food = planet.base_food;
        row.max_population = static_cast<std::int16_t>(economy.max_population(static_cast<int>(p), viewer));
        row.minerals = static_cast<std::int16_t>(rules.mineral_industry[std::min<std::size_t>(planet.richness, 4)]);
        row.gravity_penalty = static_cast<std::int16_t>(
            gravity_penalty(light_gravity, heavy_gravity, planet.gravity, options.planet_numbers));
        const std::uint8_t special = star.raw[kStarSpecialOffset];
        const bool special_kind = special == 4 || special == 5 || special == 6 || special == 7 || special == 10;
        if (special_kind && planet.special == special) {
            row.special = special;
        }
        if (colony != nullptr) {
            row.colony_owner = static_cast<std::int8_t>(colony->owner);
            if (colony->owner < save.players.size()) {
                row.colony_colour = save.players[colony->owner].raw[kPlayerColourOffset];
                row.colony_label = save.players[colony->owner].race;
            }
        } else if (const Ship* monster = monster_at(save, seen, all_seeing, planet.star, options)) {
            row.guarded = true;
            row.guard_owner = monster->owner;
            row.colony_label = monster->name;
        }
        // A guard the list names is an enemy, also where the viewer has not been (fix.ui.unseen_guard).
        row.enemy_present = enemy_at(ctx, planet.star) || (options.name_unseen_guards && row.guarded);
        row.in_range = star_in_range(ctx, planet.star);
        out.planets.push_back(std::move(row));
    }

    // The viewer's colony and outpost ships with their travel time to every star.
    for (const std::size_t slot : ships_by_stack(save, viewer)) {
        const Ship& ship = save.ships[slot];
        const std::uint8_t kind = ship.raw[kShipKindOffset];
        if (kind != kColonyShipKind && kind != kOutpostShipKind) {
            continue;
        }
        // The summary of the original holds every such ship; the free ones light the SEND buttons.
        const bool free_ship = ship.mode != 1 && not_colonizing(ship);
        out.colony_ship = out.colony_ship || (free_ship && kind == kColonyShipKind);
        out.outpost_ship = out.outpost_ship || (free_ship && kind == kOutpostShipKind);
        sim::PlanetsListShip entry;
        entry.slot = static_cast<std::uint16_t>(slot);
        entry.kind = kind;
        entry.free = free_ship;
        entry.name = ship.name;
        entry.x = static_cast<decltype(entry.x)>(ship.x + shift.x);
        entry.y = static_cast<decltype(entry.y)>(ship.y + shift.y);
        if (ship.star_or_trip < kOrbitLimit) {
            entry.star = static_cast<std::int16_t>(ship.star_or_trip);
            entry.weight = 0;
        } else if (ship.star_or_trip < kOrderedBase) {
            entry.weight = 2000;
        } else {
            entry.weight = 1000;
        }
        const std::uint16_t flag =
            static_cast<std::uint16_t>(ship.raw[kShipOrderFlagOffset] | (ship.raw[kShipOrderFlagOffset + 1] << 8));
        if (flag == 1) {
            entry.colonise_planet =
                static_cast<std::int16_t>(ship.raw[kShipOrderWordOffset] | (ship.raw[kShipOrderWordOffset + 1] << 8));
        }
        entry.eta.assign(star_count, 255);
        entry.blocked.assign(star_count, 0);
        for (std::size_t s = 0; s < star_count && trips == ListTrips::planned; ++s) {
            plan_list_trip(save, out, entry, s);
        }
        out.ships.push_back(std::move(entry));
    }
    OPENMOO2_LOG_TRACE("save", "planets list of empire {}: {} planets, {} colony and outpost ships, range {}", viewer,
                       out.planets.size(), out.ships.size(), range);
    return out;
}

}  // namespace openmoo2::save
