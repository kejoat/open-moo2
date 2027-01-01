// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Sorting the lists of weapons and special systems on the ship design screen by a column (#2988, Remake). Only the
// order of the lines changes; what a line stands for goes with it.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/core/data_language.hpp"

namespace openmoo2::ui {

// The columns of both lists; the special systems have no damage, and their description is the text.
enum class DesignColumn : std::uint8_t { name, damage, cost, space, text };
inline constexpr std::size_t kDesignColumns = 5;

// By which column a list is sorted, and whether the other way round.
struct DesignSort {
    std::optional<DesignColumn> column{};  // none = the order of the original
    bool turned = false;

    // A click on a heading: sorts by it, the second one turns the order round, the third one brings the first order
    // back.
    void press(DesignColumn on) noexcept;
    // The order goes from small to large, or from A to Z: what the arrow at the heading shows.
    [[nodiscard]] bool rises() const noexcept;
    friend bool operator==(const DesignSort&, const DesignSort&) = default;
};

// What a line has in the column: a number, or words to compare. Neither = it stands at the end, whatever the direction.
struct DesignSortKey {
    std::optional<std::int64_t> number{};
    std::string words{};
    [[nodiscard]] bool empty() const noexcept { return !number && words.empty(); }
};
// The key of a text of the player's data, in the codes of its fonts: small and capital letters and umlauts as in the
// lists of the encyclopedia.
[[nodiscard]] DesignSortKey design_words_key(std::string_view text, DataLanguage language);
// Whether the line with key `a` stands before that with key `b`. Numbers begin with the largest, words with A.
[[nodiscard]] bool design_sorts_before(const DesignSortKey& a, const DesignSortKey& b, bool turned) noexcept;

// Sorts the lines from `first` on; lines with equal keys keep their order.
template <class Rows, class Key>
void sort_design_rows(Rows& rows, std::size_t first, const DesignSort& sort, const Key& key_of) {
    if (!sort.column || first >= rows.size()) {
        return;
    }
    std::stable_sort(
        std::next(rows.begin(), static_cast<std::ptrdiff_t>(first)), rows.end(),
        [&](const auto& a, const auto& b) { return design_sorts_before(key_of(a), key_of(b), sort.turned); });
}

}  // namespace openmoo2::ui
