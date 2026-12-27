// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The scroll position that the colonies list and the colony screen's box with the colonies share (issue #264,
// docs/re/colonies-list.md "Scroll position"): the rows below the window. Both open where the other was left, at the
// end of the list in the beginning; the original keeps it as long as the program runs.
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace openmoo2::ui {

// Scroll place of the colony list, kept as rows below the window.
struct ColonyScroll {
    std::size_t below = 0;
    std::uint8_t list_sort = 0;  // the order chosen last in the colonies list (ColoniesSort), kept the same way
    std::size_t top = 0;         // the first row of the window drawn last, of either list

    // The first row in a window of `rows` rows; a list that does not fill the window goes back to the end.
    std::size_t first(std::size_t count, std::size_t rows) noexcept {
        below = count < rows ? 0 : std::min(below, count - rows);
        top = count < rows ? 0 : count - rows - below;
        return top;
    }
    void keep(std::size_t count, std::size_t rows, std::size_t first) noexcept {
        below = count < rows + first ? 0 : count - rows - first;
        top = first;
    }
};

}  // namespace openmoo2::ui
