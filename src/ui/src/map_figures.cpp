// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "map_figures.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "openmoo2/ui/map_names.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kOutline = 1;  // round every figure
constexpr std::int32_t kApart = 3;    // between a figure and what it stands beside
constexpr std::int32_t kMiddle = 4;   // a star's bright middle reaches this far

// A figure with its outline.
render::Rect with_outline(render::Point at, render::Size size) noexcept {
    return {at.x - kOutline, at.y - kOutline, size.w + 2 * kOutline, size.h + 2 * kOutline};
}

}  // namespace

MapFigures::MapFigures(const render::ClipRect& area, std::vector<render::Rect> rather_not)
    : area_(area), rather_not_(std::move(rather_not)) {}

bool MapFigures::whole(const render::Rect& box) const noexcept {
    return box.x >= area_.x1 && box.y >= area_.y1 && box.x + box.w - 1 <= area_.x2 && box.y + box.h - 1 <= area_.y2;
}

// The usual place while it is whole and no moved figure stands there; else the first other one that is whole and covers
// nothing, then the first one that leaves the star's own things and the other figures free, then the usual one pushed
// into the window.
render::Point MapFigures::take(render::Size size, render::Point usual, std::span<const render::Point> others,
                               std::span<const render::Rect> own) {
    render::Point at{std::clamp(usual.x, area_.x1 + kOutline, std::max(area_.x1 + kOutline, area_.x2 - size.w)),
                     std::clamp(usual.y, area_.y1 + kOutline, std::max(area_.y1 + kOutline, area_.y2 - size.h))};
    const auto free_of = [](const render::Rect& box, std::span<const render::Rect> what) {
        return std::ranges::none_of(what, [&](const render::Rect& r) { return overlaps(box, r); });
    };
    const bool stays = whole(with_outline(usual, size)) && free_of(with_outline(usual, size), moved_);
    if (stays) {
        at = usual;
    } else {
        const auto good = [&](render::Point p, bool strict) {
            const render::Rect box = with_outline(p, size);
            return whole(box) && free_of(box, own) && free_of(box, taken_) && free_of(box, moved_) &&
                   (!strict || free_of(box, rather_not_));
        };
        for (const bool strict : {true, false}) {
            const auto found = std::ranges::find_if(others, [&](render::Point p) { return good(p, strict); });
            if (found != others.end()) {
                at = *found;
                break;
            }
        }
    }
    (stays ? taken_ : moved_).push_back(with_outline(at, size));
    return at;
}

render::Point MapFigures::at_star(const FigureStar& star, render::Size size, render::Point usual) {
    const render::Point c = star.centre;
    if (c.x < area_.x1 || c.x > area_.x2 || c.y < area_.y1 || c.y > area_.y2) {
        return usual;
    }
    const render::Rect& name = star.name;
    const std::int32_t line = name.y + (name.h - size.h) / 2;  // in the line of the name
    const std::int32_t middle = c.y - size.h / 2;
    const std::int32_t centred = c.x + 1 - size.w / 2;
    const std::int32_t right_edge = area_.x2 - size.w;
    const std::int32_t inside = std::clamp(centred, area_.x1 + kOutline, std::max(area_.x1 + kOutline, right_edge));
    const std::int32_t above = c.y - star.half - size.h;
    std::array<render::Point, 9> others{{
        {inside, name.y + name.h + 2},                // below the name
        {name.x + name.w + kApart, line},             // beside it
        {name.x - kApart - size.w, line},             // at its other side
        {inside, above},                              // above the star
        {inside, above - size.h - kApart},            // above what stands there
        {c.x + star.half + kApart, middle},           // beside the star
        {c.x - star.half - kApart - size.w, middle},  // at its other side
        {c.x + star.half + kApart, above},            // at its upper corners
        {c.x - star.half - kApart - size.w, above},
    }};
    if (usual.y < c.y + kMiddle) {
        std::ranges::rotate(others, others.begin() + 1);  // below the name last: another figure belongs there
    }
    const std::array<render::Rect, 2> own{{{c.x - kMiddle, c.y - kMiddle, 2 * kMiddle + 1, 2 * kMiddle + 1}, name}};
    return take(size, usual, others, own);
}

render::Point MapFigures::at_icon(const render::Rect& icon, render::Size size, render::Point usual) {
    const render::Point middle{icon.x + icon.w / 2, icon.y + icon.h / 2};
    if (middle.x < area_.x1 || middle.x > area_.x2 || middle.y < area_.y1 || middle.y > area_.y2) {
        return usual;
    }
    const std::array<render::Point, 4> others{{
        {icon.x + icon.w + kApart, icon.y},
        {icon.x - kApart - size.w, icon.y},
        {icon.x, icon.y - kApart - size.h},
        {icon.x, icon.y + icon.h + kApart},
    }};
    return take(size, usual, others, std::array{icon});
}

}  // namespace openmoo2::ui
