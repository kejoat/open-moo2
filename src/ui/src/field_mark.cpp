// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/field_mark.hpp"

#include <algorithm>
#include <limits>

#include "openmoo2/render/blend.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

namespace {

// A stretch of columns or rows, both ends inside.
struct Span {
    std::int32_t low = 0;
    std::int32_t high = 0;
    [[nodiscard]] std::int32_t twice_middle() const noexcept { return low + high; }
};

Span columns(const render::Rect& r) noexcept {
    return {r.x, r.x + r.w - 1};
}
Span rows(const render::Rect& r) noexcept {
    return {r.y, r.y + r.h - 1};
}

// How far two stretches are apart; 0 when they share a pixel.
std::int32_t gap(const Span& a, const Span& b) noexcept {
    return std::max({b.low - a.high, a.low - b.high, 0});
}

std::int32_t distance(std::int32_t a, std::int32_t b) noexcept {
    return a < b ? b - a : a - b;
}

}  // namespace

std::optional<MarkStep> mark_step(const InputEvent& event) noexcept {
    if (event.type != InputEvent::Type::key_down || event.ctrl || event.alt) {
        return std::nullopt;
    }
    switch (event.key) {
        case Key::left:
            return MarkStep::left;
        case Key::right:
            return MarkStep::right;
        case Key::up:
            return MarkStep::up;
        case Key::down:
            return MarkStep::down;
        case Key::tab:
            return event.shift ? MarkStep::previous : MarkStep::next;
        default:
            return std::nullopt;
    }
}

bool mark_presses(const InputEvent& event) noexcept {
    return event.type == InputEvent::Type::key_down && !event.ctrl && !event.alt &&
           (event.key == Key::enter || event.key == Key::space);
}

std::size_t next_place(std::span<const render::Rect> places, std::size_t from, MarkStep step) noexcept {
    if (from >= places.size()) {
        return 0;
    }
    if (step == MarkStep::next || step == MarkStep::previous) {
        return (from + (step == MarkStep::next ? std::size_t{1} : places.size() - 1)) % places.size();
    }
    const bool sideways = step == MarkStep::left || step == MarkStep::right;
    const bool forward = step == MarkStep::right || step == MarkStep::down;
    const auto along = [&](std::size_t i) { return sideways ? columns(places[i]) : rows(places[i]); };
    const auto across = [&](std::size_t i) { return sideways ? rows(places[i]) : columns(places[i]); };
    // How far a place lies ahead, by the middles (doubled); negative = behind.
    const auto ahead = [&](std::size_t i) {
        const std::int32_t far = along(i).twice_middle() - along(from).twice_middle();
        return forward ? far : -far;
    };
    // The nearest place that `counts`; `from` when there is none.
    const auto nearest = [&](const auto& counts) {
        std::size_t best = from;
        std::int64_t least = std::numeric_limits<std::int64_t>::max();
        for (std::size_t i = 0; i < places.size(); ++i) {
            if (i == from || ahead(i) <= 0 || !counts(i)) {
                continue;
            }
            // Beside the way counts double; the middles only decide between equals.
            const std::int64_t way =
                std::int64_t{gap(along(from), along(i))} + 2 * std::int64_t{gap(across(from), across(i))};
            const std::int64_t cost =
                way * 65536 + ahead(i) + distance(across(from).twice_middle(), across(i).twice_middle());
            if (cost < least) {
                least = cost;
                best = i;
            }
        }
        return best;
    };
    // What lies wholly ahead, first in the same row or column: from the head of a column right goes to the next head,
    // not to the wider line below it.
    const auto beyond = [&](std::size_t i) { return gap(along(from), along(i)) > 0; };
    std::size_t next = nearest([&](std::size_t i) { return beyond(i) && gap(across(from), across(i)) == 0; });
    next = next != from ? next : nearest(beyond);
    if (next != from) {
        return next;
    }
    // Nothing there: round to the far end, but only of the same row or column.
    std::size_t end = from;
    std::int32_t farthest = 0;
    for (std::size_t i = 0; i < places.size(); ++i) {
        if (i != from && gap(across(from), across(i)) == 0 && -ahead(i) > farthest) {
            farthest = -ahead(i);
            end = i;
        }
    }
    return end != from ? end : nearest([](std::size_t) { return true; });
}

void draw_field_mark(Surface& surface, const render::Rect& place) {
    const std::uint8_t bright = render::closest_colour(surface.palette(), 63, 58, 16);
    const std::uint8_t dark = render::closest_colour(surface.palette(), 0, 0, 0);
    // One line round the place, `out` pixels outside of it.
    const auto ring = [&](std::int32_t out, std::uint8_t colour) {
        const render::Rect r{place.x - out, place.y - out, place.w + 2 * out, place.h + 2 * out};
        surface.pixels().fill_rect({r.x, r.y, r.w, 1}, colour);
        surface.pixels().fill_rect({r.x, r.y + r.h - 1, r.w, 1}, colour);
        surface.pixels().fill_rect({r.x, r.y, 1, r.h}, colour);
        surface.pixels().fill_rect({r.x + r.w - 1, r.y, 1, r.h}, colour);
    };
    ring(1, bright);
    ring(2, bright);
    ring(kMarkReach, dark);
}

}  // namespace openmoo2::ui
