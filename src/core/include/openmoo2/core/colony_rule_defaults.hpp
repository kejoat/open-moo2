// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a colony gets stood in the program until 0.172.0 (#2943). These are its values of then: a table of the rules
// that holds them says nothing new, so it does not count in the number of the rules (rule_set_hash), and saves and
// recordings of before go on. Never change them: another value in the shipped tables is another rule.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace openmoo2::colony_rule_defaults {

// A place of a row and its value; the places that are not named hold 0.
struct Cell {
    std::uint32_t col = 0;
    std::int32_t value = 0;
};
struct Row {
    std::string_view name{};
    std::uint32_t cols = 0;
    std::array<Cell, 8> cells{};

    [[nodiscard]] constexpr std::int32_t at(std::uint32_t col) const noexcept {
        const auto cell = std::ranges::find_if(cells, [col](const Cell& c) { return c.col == col && c.value != 0; });
        return cell != cells.end() ? cell->value : 0;
    }
};

inline constexpr std::uint32_t kBuildings = 49, kGovernments = 8, kSpecials = 12;

inline constexpr std::array<Row, 33> rows{{
    {"economy.building_farmer_food", kBuildings, {{{4, 2}, {46, 4}}}},
    {"economy.building_worker_industry", kBuildings, {{{4, 1}, {7, 1}, {12, 3}, {36, 2}}}},
    {"economy.building_scientist_research", kBuildings, {{{4, 1}, {19, 3}, {30, 2}, {35, 1}}}},
    {"economy.building_food", kBuildings, {{{21, 2}, {43, 4}}}},
    {"economy.building_industry", kBuildings, {{{7, 5}, {12, 15}, {36, 10}}}},
    {"economy.building_industry_per_person", kBuildings, {{{33, 1}}}},
    {"economy.building_research", kBuildings, {{{6, 30}, {19, 15}, {30, 10}, {35, 5}}}},
    {"economy.building_money_percent", kBuildings, {{{29, 100}, {39, 50}}}},
    {"economy.building_morale", kBuildings, {{{20, 4}, {31, 6}}}},
    {"economy.building_clean_percent", kBuildings, {{{5, 75}, {13, 100}, {32, 50}}}},
    {"economy.building_replicator", 2, {{{0, 2}, {1, 1}}}},
    {"economy.building_integration", 1, {{{0, 120}}}},
    {"economy.tech_barren_food", 1, {{{0, 2}}}},
    {"economy.tech_worker_industry", 1, {{{0, 1}}}},
    {"economy.tech_scientist_research", 1, {{{0, 1}}}},
    {"economy.tech_tolerance_percent", 1, {{{0, 100}}}},
    {"economy.tech_money_percent", 1, {{{0, 50}}}},
    {"economy.tech_low_government_morale", 1, {{{0, 2}}}},
    {"economy.tech_morale", 1, {{{0, 4}}}},
    {"economy.government_food", kGovernments, {{{6, 10}, {7, 20}}}},
    {"economy.government_industry", kGovernments, {{{6, 10}, {7, 20}}}},
    {"economy.government_research", kGovernments, {{{0, -10}, {1, -5}, {4, 10}, {5, 15}}}},
    {"economy.government_money_percent", kGovernments, {{{4, 50}, {5, 75}}}},
    {"economy.government_ship_price",
     kGovernments,
     {{{0, 8}, {1, 4}, {2, 12}, {3, 12}, {4, 12}, {5, 12}, {6, 12}, {7, 12}}}},
    {"economy.scientist_research", 1, {{{0, 3}}}},
    {"economy.android_work", 3, {{{0, 6}, {1, 3}, {2, 3}}}},
    {"economy.native_food", 1, {{{0, 4}}}},
    {"economy.mixed_races_morale", 1, {{{0, -4}}}},
    {"economy.head_tax", 1, {{{0, 4}}}},
    {"economy.special_money", kSpecials, {{{4, 5}, {5, 10}}}},
    {"economy.special_research", kSpecials, {{{10, 2}, {11, 5}}}},
    {"economy.pollution_loss_percent", 1, {{{0, 50}}}},
    {"economy.trade_goods_percent", 2, {{{0, 50}, {1, 100}}}},
}};

// Whether a table of the rules holds what the program of then did without it.
template <class Table>
[[nodiscard]] bool same_as_before(std::string_view name, const Table& table) {
    const auto row = std::ranges::find(rows, name, &Row::name);
    if (row == rows.end() || table.rows != 1 || table.cols != row->cols || table.values.size() != row->cols) {
        return false;
    }
    for (std::uint32_t col = 0; col < row->cols; ++col) {
        if (table.values[col] != row->at(col)) {
            return false;
        }
    }
    return true;
}

}  // namespace openmoo2::colony_rule_defaults
