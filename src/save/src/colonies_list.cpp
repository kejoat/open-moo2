// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/colonies_list.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/sim/building_rules.hpp"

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
constexpr std::size_t kShipSortByteOffset = 0x10;
constexpr int kFirstShipCode = -100;  // codes <= -100 are ship records

std::int16_t s16_at(const std::array<std::uint8_t, kColonySize>& raw, std::size_t at) {
    return static_cast<std::int16_t>(raw[at] | (raw[at + 1] << 8));
}

std::int32_t s32_at(const std::array<std::uint8_t, kPlayerSize>& raw, std::size_t at) {
    return static_cast<std::int32_t>(
        static_cast<std::uint32_t>(raw[at]) | (static_cast<std::uint32_t>(raw[at + 1]) << 8) |
        (static_cast<std::uint32_t>(raw[at + 2]) << 16) | (static_cast<std::uint32_t>(raw[at + 3]) << 24));
}

std::int16_t s16_at(const std::array<std::uint8_t, kPlayerSize>& raw, std::size_t at) {
    return static_cast<std::int16_t>(raw[at] | (raw[at + 1] << 8));
}

// The producing sort's kind of a queue code.
std::int16_t item_sort_type(int q, const SaveFile& save) {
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
        return static_cast<std::int16_t>(
            static_cast<std::int16_t>(sim::kBuildingRules[static_cast<std::size_t>(q)].cost) + 10);
    }
    if (q == -1 || (q >= -7 && q <= -4)) {
        return -1;
    }
    if (q == -2 || q == -3 || q == -10) {
        return -2;
    }
    return 0;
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
                                                                 const sim::EconomyRules& rules,
                                                                 std::string_view name) {
    auto state = to_economy_state(save, name);
    if (!state) {
        return Unexpected{state.error()};
    }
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

    for (std::size_t slot = 0; slot < save.colonies.size() && slot < kColonySlots; ++slot) {
        const Colony& colony = save.colonies[slot];
        if (!colony.used() || colony.owner != viewer || colony.raw[kColonyOutpostByte] != 0) {
            continue;
        }
        auto view = to_colony_view(save, static_cast<std::uint16_t>(slot), viewer, name);
        if (!view) {
            return Unexpected{view.error()};
        }
        const Planet& planet = save.planets[colony.planet];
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
        for (std::size_t r = 0; r < 10; ++r) {
            row.growth = static_cast<std::int16_t>(row.growth + s16_at(colony.raw, kColonyGrowthOffset + 2 * r));
        }
        row.blockaded = ((star.raw[kStarBlockadeOffset] >> viewer) & 1U) != 0;
        row.item = s16_at(colony.raw, kColonyQueueOffset);
        row.autobuild = colony.raw[kColonyAutobuildOffset] != 0;
        row.population = colony.raw[kColonyPopulationOffset];
        row.food = s16_at(colony.raw, kColonyFoodOffset);
        row.industry = s16_at(colony.raw, kColonyIndustryOffset);
        row.science = s16_at(colony.raw, kColonyScienceOffset);
        row.bc = s16_at(colony.raw, kColonyBcOffset);
        row.item_sort_type = item_sort_type(row.item, save);

        const sim::QueueHead head = queue_head(save, economy, static_cast<std::uint16_t>(slot));
        row.item_label = head.label;
        row.turns = head.turns;
        row.bought = head.bought;
        const int to_buy = economy.cost_to_buy(static_cast<int>(slot), head.item, head.progress);
        row.buyable = !row.bought && to_buy > 0 && to_buy <= out.empire.reserve && !row.blockaded;
        out.rows.push_back(std::move(row));
    }
    return out;
}

}  // namespace openmoo2::save
