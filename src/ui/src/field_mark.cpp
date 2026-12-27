// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/field_mark.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>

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
    return event.type == InputEvent::Type::key_down && !event.ctrl && !event.alt && !mark_explains(event) &&
           (event.key == Key::enter || event.key == Key::space);
}

bool mark_explains(const InputEvent& event) noexcept {
    return event.type == InputEvent::Type::key_down && !event.ctrl && !event.alt && event.shift &&
           event.key == Key::enter;
}

void MarkFields::add(const render::Rect& place, std::int64_t name) {
    places.push_back(place);
    names.push_back(name);
}

void MarkFields::add_button(const render::Rect& place) {
    if (place.w <= 0 || place.h <= 0) {
        return;  // a button without a picture
    }
    add(place, button_name(place));
}

void MarkFields::add_step(const render::Rect& place) {
    add_button(place);
    steps.push_back(place);
}

bool MarkFields::in_list(std::size_t place) const noexcept {
    const render::Rect& r = places[place];
    return list && list->contains(render::Point{r.x + r.w / 2, r.y + r.h / 2});
}

std::optional<std::size_t> MarkFields::named(std::int64_t name) const noexcept {
    const auto it = std::ranges::find(names, name);
    return it == names.end() ? std::nullopt : std::optional{static_cast<std::size_t>(it - names.begin())};
}

bool MarkFields::last_line(std::size_t place, MarkStep step) const noexcept {
    for (std::size_t i = 0; i < places.size(); ++i) {
        if (i == place || !in_list(i)) {
            continue;
        }
        const bool farther = step == MarkStep::next       ? i > place
                             : step == MarkStep::previous ? i < place
                             : step == MarkStep::down     ? places[i].y >= places[place].y + places[place].h
                                                          : places[i].y + places[i].h <= places[place].y;
        if (farther) {
            return false;
        }
    }
    return true;
}

std::size_t MarkFields::end_of_list(const render::Rect& from, bool down) const noexcept {
    std::size_t best = 0;
    std::int64_t least = std::numeric_limits<std::int64_t>::max();
    for (std::size_t i = 0; i < places.size(); ++i) {
        // The column counts first, then how far down or up the line is.
        const std::int64_t cost =
            std::int64_t{gap(columns(places[i]), columns(from))} * 65536 + (down ? -places[i].y : places[i].y);
        if (in_list(i) && cost < least) {
            least = cost;
            best = i;
        }
    }
    return best;
}

std::size_t MarkFields::nearest_in_list(const render::Rect& from) const noexcept {
    std::size_t best = 0;
    std::int32_t least = std::numeric_limits<std::int32_t>::max();
    for (std::size_t i = 0; i < places.size(); ++i) {
        const std::int32_t cost = distance(columns(places[i]).twice_middle(), columns(from).twice_middle()) +
                                  distance(rows(places[i]).twice_middle(), rows(from).twice_middle());
        if (in_list(i) && cost < least) {
            least = cost;
            best = i;
        }
    }
    return best;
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

namespace {

// 6-bit colours of MarkLight.
constexpr std::array<formats::Vga6, 3> kLights{{{50, 55, 63}, {30, 63, 20}, {63, 44, 14}}};
constexpr std::int32_t kSoftEdge = 3;     // the light of a place grows over so many pixels from its edge
constexpr double kBrighter = 0.45;        // a lit pixel is so much brighter, its hue stays,
constexpr double kTint = 0.10;            // and takes so much of the light
constexpr std::int32_t kLongestArm = 13;  // of a corner

// The colour nearest to `from`, made brighter and then mixed with `part` of `to`.
std::uint8_t mixed(const formats::Vga6Palette& palette, const formats::Vga6& from, const formats::Vga6& to, double part,
                   double brighter = 0) {
    const int most = std::max({int{from.r}, int{from.g}, int{from.b}, 1});
    const double up = std::min(1 + brighter, 63.0 / most);
    const auto channel = [&](int a, int b) { return static_cast<int>(a * up * (1 - part) + b * part + 0.5); };
    return render::closest_colour(palette, channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b));
}

// The place as if its lamp were on.
void light_place(Surface& surface, const render::Rect& place, const formats::Vga6& light) {
    // The new colour of each old one, per step of the soft edge; made when it is first needed.
    std::array<std::array<std::optional<std::uint8_t>, 256>, kSoftEdge> table{};
    const render::Rect screen{0, 0, surface.pixels().size().w, surface.pixels().size().h};
    for (std::int32_t y = place.y; y < place.y + place.h; ++y) {
        for (std::int32_t x = place.x; x < place.x + place.w; ++x) {
            if (!screen.contains({x, y})) {
                continue;
            }
            const std::int32_t edge = std::min(
                {x - place.x, y - place.y, place.x + place.w - 1 - x, place.y + place.h - 1 - y, kSoftEdge - 1});
            const std::uint8_t old = surface.pixels().at({x, y});
            auto& lit = table.at(static_cast<std::size_t>(edge)).at(old);
            if (!lit) {
                const double soft = static_cast<double>(edge + 1) / kSoftEdge;
                lit = mixed(surface.palette(), surface.palette().at(old), light, kTint * soft, kBrighter * soft);
            }
            surface.pixels().put({x, y}, *lit);
        }
    }
}

// One arm of a corner: two rows of light that fade towards the end and a shadow outside. `at(along, out)` is a pixel
// of it, `out` 1 = outside, 0 the bright row, -1 the inner one.
template <typename At>
void draw_arm(Surface& surface, std::int32_t length, bool first, const formats::Vga6& light, const At& at) {
    const render::Rect screen{0, 0, surface.pixels().size().w, surface.pixels().size().h};
    const auto mix = [&](render::Point p, const formats::Vga6& to, double part) {
        if (screen.contains(p)) {
            const formats::Vga6 old = surface.palette().at(surface.pixels().at(p));
            surface.pixels().put(p, mixed(surface.palette(), old, to, part));
        }
    };
    for (std::int32_t i = first ? -1 : 0; i <= length; ++i) {
        mix(at(i, 1), {0, 0, 0}, 0.75 * (1.0 - 0.6 * std::max(i, 0) / length));
    }
    for (std::int32_t i = first ? 0 : 1; i < length; ++i) {  // the second arm begins beside the first one
        const double bright = 1.0 - 0.7 * i / length;
        mix(at(i, 0), light, bright);
        if (i > (first ? 0 : 1)) {
            mix(at(i, -1), light, 0.8 * bright);
        }
    }
}

}  // namespace

void draw_field_mark(Surface& surface, const render::Rect& place, MarkLight colour, bool own_light) {
    const formats::Vga6& light = kLights.at(static_cast<std::size_t>(colour));
    if (!own_light) {
        light_place(surface, place, light);
    }
    const std::int32_t across = std::clamp(place.w / 4, 4, kLongestArm);
    const std::int32_t upright = std::clamp(place.h / 2 - 2, 4, kLongestArm);
    for (const std::int32_t sx : {-1, 1}) {
        for (const std::int32_t sy : {-1, 1}) {
            const render::Point corner{sx < 0 ? place.x - 2 : place.x + place.w + 1,
                                       sy < 0 ? place.y - 2 : place.y + place.h + 1};
            draw_arm(surface, across, true, light, [&](std::int32_t along, std::int32_t out) {
                return render::Point{corner.x - sx * along, corner.y + sy * out};
            });
            draw_arm(surface, upright, false, light, [&](std::int32_t along, std::int32_t out) {
                return render::Point{corner.x + sx * out, corner.y - sy * along};
            });
        }
    }
}

}  // namespace openmoo2::ui
