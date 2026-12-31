// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colony screen's panel: build queue head, colonists' growth, officer and the planets of the star, from a save.
#include "openmoo2/save/colony_panel.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/sim/build_time.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::save {
namespace {

constexpr std::size_t kOutpost = 6;
constexpr std::size_t kMorale = 7;
constexpr std::size_t kFocus = 0x0B;
constexpr std::size_t kGrowthStore = 0xB4;  // s16 per kind of people
constexpr std::size_t kGrowth = 0xC8;       // s16 per kind of people
constexpr std::size_t kFarmSlots = 0xE0;
constexpr std::size_t kIndustry = 0xE9;
constexpr std::size_t kIndustryUpkeep = 0xF0;
constexpr std::size_t kQueue = 0x115;
constexpr std::size_t kProgress = 0x125;
constexpr std::size_t kAutobuild = 0x129;
constexpr std::size_t kBought = 0x12C;
constexpr std::size_t kSettled = 0x12F;
constexpr std::size_t kMarines = 0x130;
constexpr std::size_t kArmour = 0x132;
constexpr std::size_t kPlayerInfantryTech = 0x1A7;  // state 3 = known
constexpr std::size_t kPlayerVehicleTech = 0x12F;
constexpr std::uint8_t kTechKnown = 3;
constexpr std::size_t kStarBlockade = 0x2A;
constexpr std::uint32_t kPopWorks = 0x200;
constexpr int kEventPlague = 16;
constexpr int kEventBoom = 17;
constexpr int kLeaderPortrait = 0x31;
constexpr int kLeaderTurns = 0x37;
constexpr std::size_t kLeaderNameBytes = 15;
constexpr std::size_t kShipPicture = 0x5C;
constexpr std::size_t kShipMode = 0x64;
constexpr std::uint8_t kShipRefitMode = 4;
constexpr std::size_t kDesignRecordSize = 99;
constexpr int kFirstDesignCode = -50;  // queue codes -50 .. -99 are the player's designs
constexpr int kFirstShipCode = -100;   // codes <= -100 are ship records

// A signed 16-bit value of a record.
std::int16_t s16_at(std::span<const std::uint8_t> raw, std::size_t at) {
    return static_cast<std::int16_t>(raw[at] | (raw[at + 1] << 8));
}

// An event running at `colony` (record: state byte +1, target word +3).
bool event_at(const sim::EconomyState& state, int event, std::uint16_t colony) {
    const int phase = state.events.u8(event, 1);
    return (phase == 2 || phase == 4 || phase == 6) && state.events.u16(event, 3) == colony;
}

}  // namespace

std::size_t planet_place(const Star& star, std::uint16_t planet) noexcept {
    std::size_t place = 0;
    for (const std::uint16_t number : star.orbit) {
        if (number != 0xFFFFU) {
            ++place;
        }
        if (number == planet) {
            break;
        }
    }
    return place;
}

sim::QueueHead queue_item(const SaveFile& save, std::uint16_t colony, std::int16_t item) {
    const Colony& c = save.colonies[colony];
    sim::QueueHead out;
    out.item = item;
    const int q = out.item;
    if (q <= kFirstShipCode) {
        const auto ship = static_cast<std::size_t>(kFirstShipCode - q);
        if (ship < save.ships.size()) {
            const Ship& s = save.ships[ship];
            out.label = s.name;
            out.ship_picture = s.raw[kShipPicture];
            const std::uint8_t builder = s.raw[kShipBuilderOffset];  // its banner chooses the picture (#931)
            out.ship_colour = builder < save.players.size()
                                  ? sim::colour_picture(save.players[builder].raw[kPlayerColourOffset])
                                  : static_cast<std::uint8_t>(sim::kDataColours);
            out.refit = s.raw[kShipMode] == kShipRefitMode;
            out.ship_kind = s.raw[kShipKindOffset];
        }
    } else if (q <= kFirstDesignCode && c.owner < save.players.size()) {
        const Player& player = save.players[c.owner];
        const std::size_t at =
            kPlayerDesignNamesOffset + static_cast<std::size_t>(kFirstDesignCode - q) * kDesignRecordSize;
        for (std::size_t k = at; at + kDesignRecordSize <= kPlayerSize && k < at + kDesignRecordSize; ++k) {
            if (player.raw[k] == 0) {
                break;
            }
            out.label.push_back(static_cast<char>(player.raw[k]));
        }
    }
    return out;
}

sim::QueueHead queue_head(const SaveFile& save, const sim::Economy& economy, std::uint16_t colony,
                          const sim::ViewOptions& options) {
    const bool left_over_counts = options.left_over_production;
    const Colony& c = save.colonies[colony];
    sim::QueueHead out = queue_item(save, colony, s16_at(c.raw, kQueue));
    const int q = out.item;
    // Turns until the item is done (the original's turn count: 1 once bought, "never" without industry).
    out.cost = static_cast<std::int16_t>(economy.item_cost(colony, q));
    out.progress = s16_at(c.raw, kProgress);
    out.bought = s16_at(c.raw, kBought) != 0;
    if (left_over_counts && out.bought && !economy.first_item_bought(colony)) {
        out.bought = false;
        out.progress += economy.left_over_production(colony);
    }
    if (out.bought) {
        // 1.31 counts a bought item as paid in full: one turn. With the rule it is what stands stored and paid: a
        // building whose older one was sold since costs more again (#2022).
        out.progress = left_over_counts ? out.progress + s16_at(c.raw, kBought) : std::max(out.progress, out.cost);
    }
    const int net = static_cast<std::int16_t>(s16_at(c.raw, kIndustry) - c.raw[kIndustryUpkeep]);
    const std::int32_t turns = sim::turns_to_build(out.cost, out.progress, net);
    // A count never reaches the mark of a stalled colony (#2205).
    out.turns = static_cast<std::int16_t>(std::min<std::int32_t>(turns, sim::kStalledTurns - 1));
    const bool stopped = options.blackout_stops_turns && out.cost > 0 && economy.production_blackout(colony);
    if (stopped || (net < 1 && out.cost > out.progress)) {
        out.turns = options.long_turns ? sim::kStalledTurns : sim::kNoTurns;
    }
    return out;
}

Expected<sim::ColonyPanelView, SaveError> to_colony_panel_view(const SaveFile& save, const sim::EconomyRules& rules,
                                                               std::uint16_t colony, sim::PlayerId viewer,
                                                               std::string_view name, const sim::ViewOptions& options) {
    // The same checks of the record (owner, planet, population) as for the rest of the screen.
    if (auto base = to_colony_view(save, colony, viewer, options, name); !base) {
        return Unexpected{base.error()};
    }
    if (viewer >= save.player_count || viewer >= save.players.size()) {
        return Unexpected{
            SaveError{.code = SaveErrorCode::count_out_of_range,
                      .file = std::string{name},
                      .offset = kPlayerCountOffset,
                      .message = std::format("{}: viewer {} outside the {} players", name, viewer, save.player_count)}};
    }
    auto state = to_economy_state_for(save, viewer, options, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    const sim::Economy economy(*state, rules);
    const Colony& c = save.colonies[colony];
    const Planet& planet = save.planets[c.planet];
    if (planet.star >= save.star_count || planet.star >= save.stars.size()) {
        return Unexpected{SaveError{
            .code = SaveErrorCode::count_out_of_range,
            .file = std::string{name},
            .offset = kPlanetOffset + c.planet * kPlanetSize + 2,
            .message = std::format("{}: planet {} names star {} of {}", name, c.planet, planet.star, save.star_count)}};
    }
    const Star& star = save.stars[planet.star];

    // The colony's own values, then the officer, the queue and the planets of the system.
    sim::ColonyPanelView v;
    v.colony = colony;
    v.star_name = star.name;
    v.planet_numeral = roman_planet_number(planet_place(star, c.planet));
    v.focus = c.raw[kFocus];
    v.settled = c.raw[kSettled] != 0;
    v.blockaded = sim::empire_mask_has(star.raw, kStarBlockade, viewer);
    v.plague = event_at(*state, kEventPlague, colony);
    v.boom = event_at(*state, kEventBoom, colony);
    const auto kinds = static_cast<std::size_t>(sim::layout_for_slots(save.players.size()).people_kinds());
    for (std::size_t r = 0; r < kinds; ++r) {
        v.growth_store += static_cast<std::int16_t>(sim::empire_u16(c.raw, kGrowthStore, r));
        v.growth += static_cast<std::int16_t>(sim::empire_u16(c.raw, kGrowth, r));
    }
    const std::size_t pops = c.raw[kColonyPopulationOffset];
    for (std::size_t k = 0; k < pops; ++k) {
        v.employed +=
            (state->colonies.u32(colony, static_cast<int>(kColonyPopOffset + 4 * k)) & kPopWorks) != 0 ? 1 : 0;
    }
    v.morale = static_cast<std::int8_t>(c.raw[kMorale]);
    v.grows_food = c.raw[kFarmSlots] != 0;
    v.marines = s16_at(c.raw, kMarines);
    v.armour = s16_at(c.raw, kArmour);
    const Player& player = save.players[viewer];
    v.marines_improved = player.raw[kPlayerInfantryTech] == kTechKnown;
    v.armour_improved = player.raw[kPlayerVehicleTech] == kTechKnown;
    const std::uint8_t officer = sim::empire_u8(star.raw, kStarOfficerOffset, viewer);
    if (officer < sim::kLeaderSlotCount) {
        v.officer = officer;
        v.officer_portrait = static_cast<std::uint8_t>(state->leaders.u8(officer, kLeaderPortrait));
        for (std::size_t k = 0; k < kLeaderNameBytes; ++k) {
            const int ch = state->leaders.u8(officer, static_cast<int>(k));
            if (ch == 0) {
                break;
            }
            v.officer_name.push_back(static_cast<char>(ch));
        }
        // Signed in the original: a value above 127 counts as "at work".
        const int turns = state->leaders.u8(officer, kLeaderTurns);
        v.officer_turns = static_cast<std::uint8_t>(turns < 128 ? turns : 0);
    }
    v.autobuild = c.raw[kAutobuild] != 0;
    v.head = queue_head(save, economy, colony, options);
    const int to_buy = economy.cost_to_buy(colony, v.head.item, v.head.progress);
    const int treasury = static_cast<std::int32_t>(state->players.u32(viewer, static_cast<int>(kPlayerReserveOffset)));
    v.buyable = !v.head.bought && !v.blockaded && to_buy > 0 && to_buy <= treasury;

    for (const Player& p : save.players) {
        v.races.push_back(p.race);
    }
    for (std::size_t s = 0; s < sim::kOrbitSlots; ++s) {
        const std::uint16_t number = star.orbit[s];
        if (number >= save.planet_count || number >= save.planets.size()) {
            continue;
        }
        if (number == c.planet) {
            v.own_slot = static_cast<std::uint8_t>(s);
        }
        const Planet& p = save.planets[number];
        sim::PanelPlanet& line = v.planets[s];
        line.present = true;
        line.planet = number;
        line.kind = p.kind;
        line.planet_type = p.type;
        line.size = p.size;
        line.gravity = p.gravity;
        line.richness = p.richness;
        line.max_population = static_cast<std::int16_t>(economy.max_population(number, viewer));
        if (p.colony < save.colonies.size() && save.colonies[p.colony].used()) {
            const Colony& other = save.colonies[p.colony];
            line.colony = p.colony;
            // An outpost keeps the climate of the day it was founded, also when its body has become a planet since;
            // 1.31 shows that one (fix.ui.star_and_planet_icons: the planet's own, #2256).
            if (other.raw[kOutpost] == 0 || !options.owners_at_brown_stars) {
                line.planet_type = shown_planet_type(save, p.colony, viewer, options);
            }
            line.owner = other.owner;
            line.own = other.owner == viewer;
            line.outpost = other.raw[kOutpost] != 0;
            line.population = shown_population(save, p.colony, viewer, options);
            if (other.owner < save.players.size()) {
                line.owner_race = save.players[other.owner].race;
                line.owner_colour = save.players[other.owner].raw[kPlayerColourOffset];
            }
        }
    }
    OPENMOO2_LOG_TRACE("save", "colony panel of colony {} for empire {}: queue item {}, {} turns, buyable {}", colony,
                       viewer, v.head.item, v.head.turns, v.buyable);
    return v;
}

}  // namespace openmoo2::save
