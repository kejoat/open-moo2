// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/field_mark.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>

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

void MarkFields::add_line(const render::Rect& field, std::int64_t name, std::int32_t up, std::int32_t left) {
    add(field, name);
    lit_rows.push_back({field.x - left, field.y - up, field.w + left, field.h});
}

void MarkFields::add_step(const render::Rect& place) {
    add_button(place);
    steps.push_back(place);
}

std::size_t MarkFields::area_of(std::size_t place) const noexcept {
    std::size_t out = 0;
    for (std::size_t a = 0; a < areas.size() && areas[a].begin <= place; ++a) {
        out = a;
    }
    return out;
}

MarkFields MarkFields::inside(std::size_t area) const {
    MarkFields out;
    const auto from = static_cast<std::ptrdiff_t>(areas.at(area).begin);
    const auto to = static_cast<std::ptrdiff_t>(area + 1 < areas.size() ? areas[area + 1].begin : places.size());
    out.places.assign(places.begin() + from, places.begin() + to);
    out.names.assign(names.begin() + from, names.begin() + to);
    out.first = areas[area].first - areas[area].begin;
    out.lit_rows = lit_rows;
    out.list = list;
    out.lines = lines;
    out.steps = steps;
    return out;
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
constexpr std::int32_t kSoftEdge = 3;  // the light of a single place grows over so many pixels from its edge
constexpr double kBrighter = 0.75;     // a lit pixel is so much brighter, its hue stays,
constexpr double kTint = 0.16;         // and takes so much of the light;
constexpr double kLeast = 8;           // at least so much brighter dark ground must be, of 63: black too;
constexpr double kGround = 15;         // so bright is dark ground at most, and from twice that on there is no least:
                                       // letters keep their hue where the palette has no brighter one
constexpr double kStrongTint = 0.35;   // more of it for a strong colour of a single place that cannot get brighter
constexpr std::int32_t kTiny = 16;     // a place so small (a star) gets twice the light

// How bright an eye sees a colour, 0 to 63.
double brightness(double r, double g, double b) noexcept {
    return 0.30 * r + 0.59 * g + 0.11 * b;
}

// The colour a pixel of colour `from` gets under `strong` (1 = all) of the light, `single`: not in a line of a list.
// The nearest colour of the palette alone could be the old one again, so only brighter ones count; the brightest of all
// when none is bright enough.
std::uint8_t lit_colour(const formats::Vga6Palette& palette, std::uint8_t from, const formats::Vga6& light,
                        double strong, bool single, bool map_plate) {
    const formats::Vga6& old = palette.at(from);
    const double up = std::min(1 + kBrighter * strong, 63.0 / std::max({int{old.r}, int{old.g}, int{old.b}, 1}));
    double part = kTint * strong;
    if (single) {  // full red or blue is as bright as it can be: it gets paler
        const int high = std::max({int{old.r}, int{old.g}, int{old.b}, 1});
        const double pure = static_cast<double>(high - std::min({int{old.r}, int{old.g}, int{old.b}})) / high;
        part += kStrongTint * pure * (1 - (up - 1) / (kBrighter * strong));
    }
    part = std::min(part, 0.6);
    std::array<double, 3> wanted{old.r * up * (1 - part) + light.r * part, old.g * up * (1 - part) + light.g * part,
                                 old.b * up * (1 - part) + light.b * part};
    const double had = brightness(old.r, old.g, old.b);
    const double least = std::min(had + kLeast * strong * std::clamp(2 - had / kGround, 0.0, 1.0), 63.0);
    const double more =
        std::max(least - brightness(wanted[0], wanted[1], wanted[2]), 0.0) / brightness(light.r, light.g, light.b);
    wanted = {std::min(wanted[0] + light.r * more, 63.0), std::min(wanted[1] + light.g * more, 63.0),
              std::min(wanted[2] + light.b * more, 63.0)};
    std::optional<std::uint8_t> best;
    std::uint8_t brightest = from;
    double nearest = 0;
    double most = had;
    // The map's first 32 colours are the metal ramp. A closer match elsewhere can turn a whole rib blue.
    constexpr std::size_t kMetal = 32;
    const auto end = map_plate && from < kMetal ? kMetal : palette.size() - 1;
    for (std::size_t i = 1; i < end; ++i) {
        const formats::Vga6& c = palette.at(i);
        const double bright = brightness(c.r, c.g, c.b);
        if (bright > most) {
            most = bright;
            brightest = static_cast<std::uint8_t>(i);
        }
        const double dr = c.r - wanted[0];
        const double dg = c.g - wanted[1];
        const double db = c.b - wanted[2];
        const double far = dr * dr + dg * dg + db * db;
        if (bright >= least && (!best || far < nearest)) {
            best = static_cast<std::uint8_t>(i);
            nearest = far;
        }
    }
    return best.value_or(brightest);
}

// The place as if its lamp were on. `line`: a line of a list or a tiny place, which is lit alike up to its edges.
// `kept`: pixels of a picture that stay as they are, from the place's corner on; with `only` they alone are lit.
void light_place(Surface& surface, const render::Rect& place, const formats::Vga6& light, bool line, double strong = 1,
                 const render::Framebuffer8* kept = nullptr, bool only = false, bool graded = false) {
    // The new colour of each old one, per step of the soft edge; made when it is first needed.
    std::array<std::array<std::optional<std::uint8_t>, 256>, kSoftEdge> table{};
    const render::Rect seen = render::intersect(place, {0, 0, surface.width(), surface.height()});
    for (std::int32_t y = seen.y; y < seen.y + seen.h; ++y) {
        for (std::int32_t x = seen.x; x < seen.x + seen.w; ++x) {
            const std::int32_t edge = std::min(
                {x - place.x, y - place.y, place.x + place.w - 1 - x, place.y + place.h - 1 - y, kSoftEdge - 1});
            std::int32_t step = line || only ? kSoftEdge - 1 : edge;
            if (kept != nullptr) {
                const int mask = kept->at({x - place.x, y - place.y});
                if ((mask != 0) != only) {
                    continue;
                }
                if (only && graded) {
                    step = std::min(mask, kSoftEdge) - 1;
                }
            }
            const std::uint8_t old = surface.pixels().at({x, y});
            auto& lit = table.at(static_cast<std::size_t>(step)).at(old);
            if (!lit) {
                lit = lit_colour(surface.palette(), old, light, strong * (step + 1) / kSoftEdge, !line, graded);
            }
            surface.pixels().put({x, y}, *lit);
        }
    }
}

}  // namespace

render::Rect MarkFields::row_of(const render::Rect& place) const noexcept {
    const render::Point middle{place.x + place.w / 2, place.y + place.h / 2};
    const auto row = std::ranges::find_if(lit_rows, [middle](const render::Rect& r) { return r.contains(middle); });
    return row == lit_rows.end() ? place : *row;
}

void draw_field_mark(Surface& surface, const render::Rect& place, MarkLight light) {
    const bool tiny = std::min(place.w, place.h) <= kTiny && std::max(place.w, place.h) <= 2 * kTiny;
    light_place(surface, place, kLights.at(static_cast<std::size_t>(light)), tiny, tiny ? 2 : 1);
}

void draw_field_mark(Surface& surface, const MarkFields& fields, const render::Rect& place) {
    if (fields.own_light) {
        return;
    }
    const formats::Vga6& light = kLights.at(static_cast<std::size_t>(fields.light));
    const auto number = static_cast<std::size_t>(std::ranges::find(fields.places, place) - fields.places.begin());
    bool parted = false;
    for (const LitPart& part : fields.parts) {
        if (part.place != number) {
            continue;
        }
        parted = true;
        if (!part.keeps) {
            const formats::Vga6& own = part.light ? kLights.at(static_cast<std::size_t>(*part.light)) : light;
            light_place(surface, part.area, own, false, part.strong, nullptr, part.plate);
            continue;
        }
        constexpr double kGroundOnly = 2;
        render::Framebuffer8 kept({part.area.w, part.area.h}, 0);
        render::draw_sprite(kept, *part.keeps, {part.keeps_at.x - part.area.x, part.keeps_at.y - part.area.y}, nullptr);
        light_place(surface, part.area, light, false, part.only ? 1 : kGroundOnly * part.strong, &kept, part.only,
                    part.plate);
    }
    if (parted) {
        return;
    }
    const render::Rect row = fields.row_of(place);
    const bool line = fields.places.empty() || std::ranges::find(fields.lit_rows, row) != fields.lit_rows.end();
    if (!line) {
        draw_field_mark(surface, place, fields.light);
        return;
    }
    light_place(surface, row, light, true);
    constexpr double kPart = 0.5;   // letters stay well apart from their ground
    if (place.w * 5 < row.w * 3) {  // a button or one column of the line: Enter presses only that
        light_place(surface, render::intersect(place, row), light, true, kPart);
    }
}

}  // namespace openmoo2::ui
