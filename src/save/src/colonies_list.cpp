// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/colonies_list.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/sim/building_rules.hpp"

namespace openmoo2::save {
namespace {

constexpr std::size_t kColonyOutpostByte = 6;
constexpr std::size_t kColonyGrowthOffset = 0xC8;  // s16 x 10
constexpr std::size_t kColonyQueueOffset = 0x115;
constexpr std::size_t kColonyProgressOffset = 0x125;  // s16
constexpr std::size_t kColonyAutobuildOffset = 0x129;
constexpr std::size_t kColonyBoughtOffset = 0x12C;  // u16: BC already paid this turn
constexpr std::size_t kColonyIndustryOffset = 0xE9;
constexpr std::size_t kColonyIndustryUpkeepOffset = 0xF0;
constexpr std::size_t kColonyFoodOffset = 0xE7;
constexpr std::size_t kColonyScienceOffset = 0xEB;
constexpr std::size_t kColonyBcOffset = 0xED;
constexpr std::size_t kStarBlockadeOffset = 0x2A;
constexpr std::size_t kShipSortByteOffset = 0x10;
constexpr std::size_t kDesignRecordSize = 99;
constexpr int kFirstDesignCode = -50;  // queue codes -50 .. -99 are the player's designs
constexpr int kFirstShipCode = -100;   // codes <= -100 are ship records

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

// BC to buy the rest of an item: 2 per BC up to half the cost, 5 up to a tenth, 10 below (docs/re/colonies-list.md).
int cost_to_buy(int cost, int progress, int q) {
    if (q == -38 || q == -37 || (q >= -3 && q <= -1)) {
        return 0;
    }
    if (progress >= cost) {
        return 0;
    }
    const int half = cost / 2;
    const int tenth = cost / 10;
    if (progress >= half) {
        return (cost - progress) * 2;
    }
    int total = (cost - half) * 2;
    if (progress < tenth) {
        total += (half - tenth) * 5 + (tenth - progress) * 10;
    } else {
        total += (half - progress) * 5;
    }
    return total;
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
        // The planet's place among the star's planets: the occupied orbit slots up to and including its own.
        std::size_t place = 0;
        for (const std::uint16_t number : star.orbit) {
            if (number != 0xFFFFU) {
                ++place;
            }
            if (number == colony.planet) {
                break;
            }
        }
        row.planet_name = std::format("{} {}", star.name, roman_planet_number(place));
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

        const int q = row.item;
        if (q <= kFirstShipCode) {
            const std::size_t ship = static_cast<std::size_t>(-(q - kFirstShipCode));
            if (ship < save.ships.size()) {
                row.item_label = save.ships[ship].name;
            }
        } else if (q <= kFirstDesignCode && q > kFirstShipCode) {
            const std::size_t at =
                kPlayerDesignNamesOffset + static_cast<std::size_t>(kFirstDesignCode - q) * kDesignRecordSize;
            if (at + kDesignRecordSize <= kPlayerSize) {
                const auto* begin = player.raw.data() + at;
                const auto length =
                    static_cast<std::size_t>(std::find(begin, begin + kDesignRecordSize, std::uint8_t{0}) - begin);
                row.item_label.assign(
                    reinterpret_cast<const char*>(begin),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
                    length);
            }
        }
        // Turns until the item is done (the original's turn count: 1 once bought, "never" without industry).
        const int cost = static_cast<std::int16_t>(economy.item_cost(static_cast<int>(slot), q));
        const int progress = s16_at(colony.raw, kColonyProgressOffset);
        const int net_industry = static_cast<std::int16_t>(row.industry - colony.raw[kColonyIndustryUpkeepOffset]);
        const bool bought = (colony.raw[kColonyBoughtOffset] | colony.raw[kColonyBoughtOffset + 1]) != 0;
        int turns = 1;
        if (progress < cost) {
            turns = net_industry < 1 ? -1 : (cost - progress + net_industry - 1) / net_industry;
            if (net_industry >= 1 && turns < 1) {
                turns = 1;
            }
        }
        if (bought) {
            turns = 1;
        } else if (turns == -1) {
            turns = sim::kNoTurns;
        }
        row.turns = static_cast<std::int16_t>(turns);
        const int to_buy = cost_to_buy(cost, progress, q);
        row.bought = bought;
        row.buyable = !bought && to_buy > 0 && to_buy <= out.empire.reserve && !row.blockaded;
        out.rows.push_back(std::move(row));
    }
    return out;
}

}  // namespace openmoo2::save
