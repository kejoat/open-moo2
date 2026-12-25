// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Boxes with larger dots than the picture below them.
#include "openmoo2/ui/box_scale.hpp"

#include <algorithm>

#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
namespace {

// Rounded down, also left of and above the picture.
constexpr std::int32_t floor_div(std::int32_t n, std::int32_t d) noexcept {
    return n / d - (n % d < 0 ? 1 : 0);
}

}  // namespace

BoxScale BoxScale::over(render::Size whole, std::int32_t factor) noexcept {
    if (factor < 2) {
        return {.factor = 1, .corner = {}, .picture = whole};
    }
    const render::Size picture{whole.w / factor / 2 * 2, whole.h / factor};  // even, as every canvas
    return {.factor = factor,
            .corner = {(whole.w - picture.w * factor) / 2, (whole.h - picture.h * factor) / 2},
            .picture = picture};
}

render::Point BoxScale::to_box(render::Point whole) const noexcept {
    return {floor_div(whole.x - corner.x, factor), floor_div(whole.y - corner.y, factor)};
}

render::Rect BoxScale::to_box(render::Rect whole) const noexcept {
    const render::Point first = to_box(render::Point{whole.x, whole.y});
    const render::Point last = to_box(render::Point{whole.x + whole.w - 1, whole.y + whole.h - 1});
    return {first.x, first.y, whole.w <= 0 ? 0 : last.x - first.x + 1, whole.h <= 0 ? 0 : last.y - first.y + 1};
}

render::Point BoxScale::to_whole(render::Point box) const noexcept {
    return {corner.x + box.x * factor + factor / 2, corner.y + box.y * factor + factor / 2};
}

render::Rect BoxScale::to_whole(render::Rect box) const noexcept {
    return {corner.x + box.x * factor, corner.y + box.y * factor, box.w * factor, box.h * factor};
}

void draw_over(Surface& whole, const BoxScale& scale, const std::function<void(Surface&)>& draw) {
    if (scale.factor < 2) {
        draw(whole);
        return;
    }
    // What lies below, seen with the larger dots: a see-through part of a box shows it.
    Surface one;
    one.set_size(scale.picture);
    one.take_colours(whole);
    const render::Rect all{0, 0, whole.width(), whole.height()};
    for (std::int32_t y = 0; y < scale.picture.h; ++y) {
        for (std::int32_t x = 0; x < scale.picture.w; ++x) {
            const render::Point from = scale.to_whole(render::Point{x, y});
            one.pixels().put({x, y}, all.contains(from) ? whole.pixels().at(from) : std::uint8_t{0});
        }
    }
    const render::Framebuffer8 below = one.pixels();
    Surface two = one;
    for (std::int32_t y = 0; y < scale.picture.h; ++y) {
        for (std::uint8_t& colour : two.pixels().row(y)) {
            colour = static_cast<std::uint8_t>(colour ^ 1U);
        }
    }
    draw(one);
    draw(two);
    for (std::int32_t y = 0; y < scale.picture.h; ++y) {
        const auto was = below.row(y);
        const auto a = one.pixels().row(y);
        const auto b = two.pixels().row(y);
        for (std::size_t x = 0; x < was.size(); ++x) {
            if (a[x] == was[x] && b[x] == (was[x] ^ 1U)) {
                continue;  // the box has nothing here
            }
            const render::Rect to = scale.to_whole(render::Rect{static_cast<std::int32_t>(x), y, 1, 1});
            for (std::int32_t v = std::max(to.y, 0); v < std::min(to.y + to.h, all.h); ++v) {
                for (std::int32_t u = std::max(to.x, 0); u < std::min(to.x + to.w, all.w); ++u) {
                    whole.pixels().put({u, v}, a[x]);
                }
            }
        }
    }
    whole.take_colours(one);  // a box may bring colours of its own
}

}  // namespace openmoo2::ui
