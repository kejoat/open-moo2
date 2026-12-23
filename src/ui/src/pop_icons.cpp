// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/pop_icons.hpp"

#include <algorithm>
#include <tuple>

namespace openmoo2::ui {
namespace {

// Picture numbers: one set per race, and two special kinds.
constexpr std::size_t kRaceStride = 13;
constexpr std::size_t kConqueredPicture = 12;
constexpr std::uint8_t kFarmerKind = 9, kFixedKind = 8;
constexpr std::size_t kFarmerKindEntry = 170, kFixedKindEntry = 169;

int group_of(const sim::PopSight& p) noexcept {
    return p.empire == kFarmerKind ? 1 : p.empire == kFixedKind ? 2 : 0;
}

}  // namespace

// The picture of one population unit.
std::size_t pop_icon_entry(const sim::PopSight& pop) noexcept {
    if (pop.conquered) {
        return pop.race * kRaceStride + kConqueredPicture;
    }
    if (pop.empire == kFarmerKind) {
        return kFarmerKindEntry;
    }
    if (pop.empire == kFixedKind) {
        return kFixedKindEntry;
    }
    return pop.race * kRaceStride + static_cast<std::size_t>(2 * pop.job + 1);
}

// The units of one job, grouped, in drawing order.
std::vector<std::uint8_t> pops_in_row(const std::vector<sim::PopSight>& pops, std::uint8_t job) {
    std::vector<std::uint8_t> row;
    for (std::size_t k = 0; k < pops.size(); ++k) {
        if (pops[k].job == job && pops[k].employed) {
            row.push_back(static_cast<std::uint8_t>(k));
        }
    }
    std::ranges::stable_sort(
        row, {}, [&](std::uint8_t k) { return std::tuple{group_of(pops[k]), pops[k].conquered, pops[k].empire}; });
    return row;
}

// The unit at a column of a row.
std::optional<std::uint8_t> pop_under(const std::vector<std::uint8_t>& row, std::int32_t left, std::int32_t pitch,
                                      std::int32_t x) noexcept {
    for (std::size_t i = 0; i < row.size(); ++i) {
        if (left + pitch * static_cast<std::int32_t>(i + 1) >= x) {
            return row[i];
        }
    }
    return row.empty() ? std::nullopt : std::optional{row.back()};
}

// The unit and all like it after it.
std::vector<std::uint8_t> pops_picked_up(const std::vector<sim::PopSight>& pops, std::uint8_t pop) {
    std::vector<std::uint8_t> out;
    for (std::size_t k = pop; k < pops.size(); ++k) {
        if (pops[k].job == pops[pop].job && pops[k].empire == pops[pop].empire &&
            pops[k].conquered == pops[pop].conquered) {
            out.push_back(static_cast<std::uint8_t>(k));
        }
    }
    return out;
}

}  // namespace openmoo2::ui
