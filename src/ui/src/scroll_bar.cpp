// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The arithmetic of the original's generic vertical scroll bar (scroll_bar.hpp).
#include "openmoo2/ui/scroll_bar.hpp"

#include <cstdlib>

namespace openmoo2::ui {

namespace {

// The row that belongs to the bar's position: the free track above it, in tenths of the per-row step.
std::int32_t row_of(const ScrollBar& bar) noexcept {
    if (bar.total <= 0) {
        return 0;
    }
    const std::int32_t h = bar.height();
    const std::int32_t above = bar.track - (h / 2 + bar.position);
    const std::int32_t step = std::max<std::int32_t>(static_cast<std::int16_t>(bar.track * 10 / bar.total), 1);
    std::int32_t row = above * 10 / step;
    if (bar.total < bar.visible + row || (bar.visible < bar.total && bar.track <= h + above)) {
        row = bar.total - bar.visible;
    }
    return std::max(row, 0);
}

// Keeps the bar inside its track.
// Pulls the bar back into its track; true when it was outside.
bool clamp(ScrollBar& bar) noexcept {
    const std::int32_t half = bar.height() / 2;
    if (bar.track < bar.position + half) {
        bar.position = bar.track - half;
        return true;
    }
    if (bar.position < half) {
        bar.position = half;
        return true;
    }
    return false;
}

}  // namespace

// Bar height and top from the list's length.
std::int32_t ScrollBar::height() const noexcept {
    return total < visible ? track : (visible * track + visible - 1) / std::max(total, 1);
}

std::int32_t ScrollBar::top() const noexcept {
    const std::int32_t half = height() / 2;
    return track - (std::clamp(position, half, std::max(track - half, half)) + half);
}

// One pass while held: the list follows a move of more than half the bar.
void ScrollBar::pass() noexcept {
    bool commit = true;
    if (previous != -1) {
        if (previous == position || std::abs(position - committed) <= height() / 2) {
            commit = false;
        } else {
            static_cast<void>(clamp(*this));
            first = row_of(*this);
        }
    }
    if (commit) {
        previous = committed = position;
    }
    if (clamp(*this)) {
        first = row_of(*this);
        previous = committed = position;
    }
}

// Scrolls by rows and moves the bar with them.
void ScrollBar::scroll(std::int32_t rows) noexcept {
    if (total <= visible) {
        return;
    }
    const std::int32_t half = height() / 2;
    position = std::clamp(position, half, track - half);
    const std::int32_t step = track / total;
    for (std::int32_t i = 0; i < std::abs(rows); ++i) {
        if (rows > 0) {
            ++first;
            if (first > total - visible) {
                first = total - visible;
                position = half;
            } else {
                position -= step;
            }
        } else {
            --first;
            if (first <= 0) {
                first = 0;
                position = track - half;
            } else {
                position += step;
            }
        }
    }
    if (loose && clamp(*this)) {  // the original pulls it back in the next pass, and the list goes with it
        first = row_of(*this);
    }
    previous = committed = position;
}

// The bar held at a height.
void ScrollBar::hold(std::int32_t y) noexcept {
    position = std::clamp(track - y, 0, track);
    pass();
}

// The original's way after a change of the fleet.
void ScrollBar::misplace(std::int32_t rows, std::int32_t first_row, std::int32_t bar_height) noexcept {
    total = rows;
    first = first_row + visible <= rows ? first_row : 0;
    position = track - bar_height / 2;
    if (clamp(*this)) {
        first = row_of(*this);
    }
    previous = committed = position;
    loose = true;
}

// Sets the bar to a list moved by other means.
void ScrollBar::follow(std::int32_t rows, std::int32_t first_row) noexcept {
    if (previous != -1 && rows == total && first_row == first) {
        return;
    }
    total = rows;
    first = first_row;
    loose = false;
    const std::int32_t half = height() / 2;
    position = std::clamp(track - half - first * (track / std::max(total, 1)), half, std::max(track - half, half));
    previous = committed = position;
}

}  // namespace openmoo2::ui
