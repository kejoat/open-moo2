// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colonies screen's view of a save (rows, the small map, the totals) and the previews that move colonists on a
// copy.
#include "openmoo2/save/colonies_list.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::save {
namespace {

constexpr std::size_t kColonyOutpostByte = 6;
constexpr std::size_t kColonyGrowthOffset = 0xC8;  // s16 x 10
constexpr std::size_t kColonyQueueOffset = 0x115;
constexpr std::size_t kColonyAutobuildOffset = 0x129;
constexpr std::size_t kColonyIndustryOffset = 0xE9;
constexpr std::size_t kColonyFoodOffset = 0xE7;
constexpr std::size_t kColonyScienceOffset = 0xEB;
constexpr std::size_t kColonyBcOffset = 0xED;
constexpr std::size_t kStarBlockadeOffset = 0x2A;
constexpr std::size_t kColonyFoodPerFarmerOffset = 0xDD;  // halves; +1 industry, +2 research
constexpr std::size_t kColonyFarmOffset = 0xE0;
constexpr std::size_t kPlanetSpecialOffset = 0x0F;
constexpr std::size_t kStarGoToOffset = 0x17;  // per empire: the orbit of the colony opened last (player_marks.hpp)
constexpr std::size_t kShipSortByteOffset = 0x10;
constexpr int kFirstShipCode = -100;          // codes <= -100 are ship records
constexpr std::size_t kCapitalOffset = 0x29;  // player: planet number of the capital (s16)

// Little-endian values of a colony or player record.
std::int32_t s32_at(std::span<const std::uint8_t> raw, std::size_t at) {
    return static_cast<std::int32_t>(
        static_cast<std::uint32_t>(raw[at]) | (static_cast<std::uint32_t>(raw[at + 1]) << 8) |
        (static_cast<std::uint32_t>(raw[at + 2]) << 16) | (static_cast<std::uint32_t>(raw[at + 3]) << 24));
}

std::int16_t s16_at(std::span<const std::uint8_t> raw, std::size_t at) {
    return static_cast<std::int16_t>(raw[at] | (raw[at + 1] << 8));
}

// The producing sort's kind of a queue code.
std::int16_t item_sort_type(int q, const SaveFile& save, const sim::EconomyRules& rules) {
    if (q <= kFirstShipCode) {
        const std::size_t ship = static_cast<std::size_t>(-(q - kFirstShipCode));
        const int byte = ship < save.ships.size() ? save.ships[ship].raw[kShipSortByteOffset] : 0;
        return static_cast<std::int16_t>(10000 + byte);
    }
    if (q == -15) {
        return 9999;
    }
    if (q >= 1 && q <= 0x30) {
        // The original compares the low 16 bits of the building's base cost, plus 10.
        return static_cast<std::int16_t>(static_cast<std::int16_t>(rules.building_cost[static_cast<std::size_t>(q)]) +
                                         10);
    }
    if (q == -1 || (q >= -7 && q <= -4)) {
        return -1;
    }
    if (q == -2 || q == -3 || q == -10) {
        return -2;
    }
    return 0;
}

// The event the list shows with the name: the running one at the colony or its star, in the original's order.
std::int16_t colony_event(const sim::EconomyState& state, int colony, int star) {
    struct Kind {
        std::int16_t event;
        bool at_star;
    };
    static constexpr Kind kKinds[] = {{2, false}, {16, false}, {17, false}, {25, true}, {14, true}, {24, true}};
    for (const Kind& k : kKinds) {
        const int phase = state.events.u8(k.event, 1);
        if ((phase == 2 || phase == 4 || phase == 6) && state.events.i16(k.event, 3) == (k.at_star ? star : colony)) {
            return k.event;
        }
    }
    return -1;
}

// The colony a star of the small map leads to: the one the viewer opened last there, else his last one in the order of
// the orbits. An outpost has no line in the list and counts for nothing (#1478).
std::int32_t map_star_colony(const SaveFile& save, const Star& star, sim::PlayerId viewer) {
    const auto listed = [&](std::size_t orbit) -> std::int32_t {
        if (orbit >= star.orbit.size() || star.orbit[orbit] >= save.planets.size()) {
            return sim::kMapStarKeepsColony;
        }
        const std::uint16_t c = save.planets[star.orbit[orbit]].colony;
        return c < save.colonies.size() && save.colonies[c].used() && save.colonies[c].owner == viewer &&
                       save.colonies[c].raw[kColonyOutpostByte] == 0
                   ? std::int32_t{c}
                   : sim::kMapStarKeepsColony;
    };
    std::int32_t colony = sim::layout_for_slots(save.players.size()).empire(viewer)
                              ? listed(sim::empire_u8(star.raw, kStarGoToOffset, viewer))
                              : sim::kMapStarKeepsColony;
    for (std::size_t orbit = star.orbit.size(); orbit > 0 && colony == sim::kMapStarKeepsColony; --orbit) {
        colony = listed(orbit - 1);
    }
    return colony;
}

}  // namespace

std::string roman_planet_number(std::size_t place) {
    static constexpr std::string_view kNumerals[] = {"I", "II", "III", "IV", "V"};
    if (place >= 1 && place <= std::size(kNumerals)) {
        return std::string{kNumerals[place - 1]};
    }
    return std::to_string(place);
}

Expected<sim::ColoniesListView, SaveError> to_colonies_list_view(const SaveFile& save, sim::PlayerId viewer,
                                                                 const sim::EconomyRules& rules, std::string_view name,
                                                                 const sim::ViewOptions& options) {
    auto state = to_economy_state(save, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    // The empire's totals, then the small map, then one row per colony.
    const sim::Economy economy(*state, rules);
    sim::ColoniesListView out;
    out.viewer = viewer;
    if (viewer >= save.player_count || viewer >= save.players.size()) {
        return Unexpected{
            SaveError{.code = SaveErrorCode::count_out_of_range,
                      .file = std::string{name},
                      .offset = kPlayerCountOffset,
                      .message = std::format("{}: viewer {} outside the {} players", name, viewer, save.player_count)}};
    }
    const Player& player = save.players[viewer];
    out.empire = {.reserve = s32_at(player.raw, kPlayerReserveOffset),
                  .income = s16_at(player.raw, kPlayerIncomeOffset),
                  .population = s16_at(player.raw, kPlayerPopulationOffset),
                  .freighters = s16_at(player.raw, kPlayerFreightersOffset),
                  .food = s16_at(player.raw, kPlayerFoodOffset),
                  .research = s16_at(player.raw, kPlayerResearchOffset)};

    out.race_name = player.race;
    for (const Player& p : save.players) {
        out.races.push_back(p.race);
    }
    out.government = player.raw[kPlayerGovernmentOffset];
    out.half_food = options.planet_numbers;
    if (auto game = to_game_state(save, name)) {
        const sim::GalaxyView map = sim::galaxy_view(*game, viewer, options);
        MapShift shift;
        if (auto block = read_galaxy_block(save, name)) {
            out.map_scale = static_cast<std::int16_t>(block->whole_galaxy_scale);
            shift = small_map_shift(*block);
        }
        for (std::size_t i = 0; i < map.stars.size() && i < save.stars.size(); ++i) {
            const sim::StarSight& s = map.stars[i];
            const bool known = s.explored || s.name_tone != sim::NameTone::hidden;  // as the galaxy map (#1475)
            out.stars.push_back({.name = known ? save.stars[i].name : std::string{},
                                 .known = known,
                                 .x = static_cast<std::int16_t>(s.x + shift.x),
                                 .y = static_cast<std::int16_t>(s.y + shift.y),
                                 .picture = s.spectral == sim::StarClass::black_hole ? sim::kMapStarBlackHole
                                            : (s.spectral == sim::StarClass::brown && !options.owners_at_brown_stars) ||
                                                    s.name_tone != sim::NameTone::owner
                                                ? sim::kMapStarNoOwner
                                                : sim::colour_picture(s.owner_colour),
                                 .colony = map_star_colony(save, save.stars[i], viewer)});
        }
    }

    // The star of the capital, for the distance of every colony from it.
    const auto capital = static_cast<std::uint16_t>(s16_at(player.raw, kCapitalOffset));
    const Star* home = capital < save.planets.size() && save.planets[capital].star < save.stars.size()
                           ? &save.stars[save.planets[capital].star]
                           : nullptr;

    for (std::size_t slot = 0; slot < save.colonies.size(); ++slot) {
        const Colony& colony = save.colonies[slot];
        if (!colony.used() || colony.owner != viewer || colony.raw[kColonyOutpostByte] != 0) {
            continue;
        }
        auto view = to_colony_view(save, static_cast<std::uint16_t>(slot), viewer, options, name);
        if (!view) {
            return Unexpected{view.error()};
        }
        const Planet& planet = save.planets[colony.planet];
        if (planet.star >= save.stars.size()) {
            return Unexpected{SaveError{.code = SaveErrorCode::count_out_of_range,
                                        .file = std::string{name},
                                        .offset = kPlanetOffset + colony.planet * kPlanetSize + 2,
                                        .message = std::format("{}: planet {} names star {} of {}", name, colony.planet,
                                                               planet.star, save.stars.size())}};
        }
        const Star& star = save.stars[planet.star];
        sim::ColoniesListRow row;
        row.colony = static_cast<std::uint16_t>(slot);
        row.star = planet.star;
        row.planet_name = std::format("{} {}", star.name, roman_planet_number(planet_place(star, colony.planet)));
        row.view = std::move(*view);
        row.planet = {.size = planet.size,
                      .climate = colony.raw[kColonyPlanetTypeOffset],
                      .gravity = planet.gravity,
                      .mineral = planet.richness};
        row.max_population = static_cast<std::int16_t>(economy.max_population(colony.planet, viewer));
        const auto kinds = static_cast<std::size_t>(sim::layout_for_slots(save.players.size()).people_kinds());
        for (std::size_t r = 0; r < kinds; ++r) {
            row.growth = static_cast<std::int16_t>(row.growth + sim::empire_u16(colony.raw, kColonyGrowthOffset, r));
        }
        row.blockaded = sim::empire_mask_has(star.raw, kStarBlockadeOffset, viewer);
        row.item = s16_at(colony.raw, kColonyQueueOffset);
        row.autobuild = colony.raw[kColonyAutobuildOffset] != 0;
        row.population = colony.raw[kColonyPopulationOffset];
        row.food = s16_at(colony.raw, kColonyFoodOffset);
        row.industry = s16_at(colony.raw, kColonyIndustryOffset);
        row.science = s16_at(colony.raw, kColonyScienceOffset);
        row.bc = s16_at(colony.raw, kColonyBcOffset);
        row.morale = static_cast<std::int8_t>(colony.raw[kColonyMoraleOffset]);
        row.grows_food = colony.raw[kColonyFarmOffset] != 0;
        row.event = colony_event(*state, static_cast<int>(slot), planet.star);
        row.distance = home != nullptr ? sim::Movement::parsecs_between(home->x, home->y, star.x, star.y) : 0;
        // What one colonist of the viewer's race brings (#1705); without the switch the bytes that know no race.
        const auto each = [&](int job) {
            const std::uint8_t plain = colony.raw[kColonyFoodPerFarmerOffset + static_cast<std::size_t>(job)];
            if (!options.planet_numbers || (job == 0 && plain == 0)) {  // nothing grows there for any race
                return plain;
            }
            return static_cast<std::uint8_t>(std::max(economy.race_base(static_cast<int>(slot), job, viewer), 1));
        };
        row.summary = {
            .food_x2 = each(0), .industry = each(1), .research = each(2), .special = planet.raw[kPlanetSpecialOffset]};
        row.item_sort_type = item_sort_type(row.item, save, rules);

        const sim::QueueHead head = queue_head(save, economy, static_cast<std::uint16_t>(slot), options);
        row.item_label = head.label;
        row.refit = head.refit;
        row.ship_kind = head.ship_kind;
        row.turns = head.turns;
        row.long_turns = options.long_turns;
        row.bought = head.bought;
        const int to_buy = economy.cost_to_buy(static_cast<int>(slot), head.item, head.progress);
        row.buyable = !row.bought && to_buy > 0 && to_buy <= out.empire.reserve && !row.blockaded;
        out.rows.push_back(std::move(row));
    }
    OPENMOO2_LOG_TRACE("save", "colonies list of empire {}: {} colonies, {} stars", viewer, out.rows.size(),
                       out.stars.size());
    return out;
}

namespace {

// The game after the colonists were picked up; `put_back`: with everybody at work again, but the sums as they are.
Expected<SaveFile, SaveError> lifted_game(const SaveFile& save, const sim::TurnRules& rules, sim::PlayerId viewer,
                                          std::uint16_t colony, std::uint8_t pop, bool put_back,
                                          std::string_view name) {
    auto state = to_turn_state(save, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    // Lift by the rule on a turn state and write it into a copy of the save.
    const auto before = state->colonies;
    if (const sim::CommandResult r = sim::lift_colonists(*state, rules, viewer, colony, pop); !r.ok()) {
        return Unexpected{
            SaveError{.code = SaveErrorCode::value_out_of_range, .file = std::string{name}, .message = r.message}};
    }
    for (int k = 0; put_back && k < before.u8(colony, static_cast<int>(kColonyPopulationOffset)); ++k) {
        const int at = static_cast<int>(kColonyPopOffset) + 4 * k;
        state->colonies.w32(colony, at, before.u32(colony, at));
    }
    SaveFile lifted = save;
    if (auto error = apply_turn_state(lifted, *state, name)) {
        return Unexpected{std::move(*error)};
    }
    OPENMOO2_LOG_TRACE("save", "colony {}: colonists from {} {} for empire {} (a preview)", colony, pop,
                       put_back ? "put back" : "lifted", viewer);
    return lifted;
}

}  // namespace

Expected<SaveFile, SaveError> with_colony_calculated(const SaveFile& save, const sim::TurnRules& rules,
                                                     sim::PlayerId viewer, std::uint16_t colony, std::string_view name,
                                                     sim::JobMemory* memory) {
    auto state = to_turn_state(save, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    if (memory != nullptr) {
        state->economy_shell.job_memory = *memory;
    }
    if (const sim::CommandResult r = sim::calculate_colony(*state, rules, viewer, colony); !r.ok()) {
        return Unexpected{
            SaveError{.code = SaveErrorCode::value_out_of_range, .file = std::string{name}, .message = r.message}};
    }
    SaveFile calculated = save;
    if (auto error = apply_turn_state(calculated, *state, name)) {
        return Unexpected{std::move(*error)};
    }
    if (memory != nullptr) {
        *memory = state->economy_shell.job_memory;
    }
    return calculated;
}

Expected<SaveFile, SaveError> with_colonists_lifted(const SaveFile& save, const sim::TurnRules& rules,
                                                    sim::PlayerId viewer, std::uint16_t colony, std::uint8_t pop,
                                                    std::string_view name) {
    return lifted_game(save, rules, viewer, colony, pop, false, name);
}

Expected<SaveFile, SaveError> with_colonists_put_back(const SaveFile& save, const sim::TurnRules& rules,
                                                      sim::PlayerId viewer, std::uint16_t colony, std::uint8_t pop,
                                                      std::string_view name) {
    return lifted_game(save, rules, viewer, colony, pop, true, name);
}

Expected<sim::SettlePlan, SaveError> plan_send_colonists(const SaveFile& save, const sim::TurnRules& rules,
                                                         sim::PlayerId viewer, const sim::SendColonists& order,
                                                         std::string_view name) {
    auto state = to_turn_state(save, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    return sim::plan_send_colonists(*state, rules, viewer, order);
}

std::optional<std::uint8_t> same_colonist_from(const SaveFile& save, std::uint16_t colony, std::uint8_t pop,
                                               std::uint32_t like) noexcept {
    constexpr std::uint32_t kSameBits = 0xFU | (3U << 7) | 0x400U;  // race or kind, job, conquered
    if (colony >= save.colonies.size()) {
        return std::nullopt;
    }
    const auto& raw = save.colonies[colony].raw;
    for (std::size_t k = pop; k < raw[kColonyPopulationOffset] && kColonyPopOffset + 4 * k + 3 < raw.size(); ++k) {
        const std::size_t at = kColonyPopOffset + 4 * k;
        const std::uint32_t word = raw[at] | (static_cast<std::uint32_t>(raw[at + 1]) << 8);
        if (((word ^ like) & kSameBits) == 0) {
            return static_cast<std::uint8_t>(k);
        }
    }
    return std::nullopt;
}

std::size_t colonists_like(const SaveFile& save, std::uint16_t colony, std::uint8_t pop, std::uint32_t like) noexcept {
    std::size_t count = 0;
    for (auto at = same_colonist_from(save, colony, pop, like); at;
         at = same_colonist_from(save, colony, static_cast<std::uint8_t>(*at + 1), like)) {
        ++count;
    }
    return count;
}

std::optional<std::uint8_t> last_colonists_like(const SaveFile& save, std::uint16_t colony, std::uint32_t like,
                                                std::size_t count) noexcept {
    if (count == 0) {
        return std::nullopt;
    }
    auto at = same_colonist_from(save, colony, 0, like);
    for (std::size_t here = colonists_like(save, colony, 0, like); at && here > count; --here) {
        at = same_colonist_from(save, colony, static_cast<std::uint8_t>(*at + 1), like);
    }
    return at;
}

}  // namespace openmoo2::save
