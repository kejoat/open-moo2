// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The frame that grows from the clicked star to the box that opens.
#include "openmoo2/ui/growing_box.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::ui {
namespace {

// Frame width, the map window and the random colour run.
constexpr std::int32_t kThickness = 3;
constexpr render::ClipRect kMapWindow{22, 22, 527, 421};
constexpr std::size_t kCrackleSize = 1024;
constexpr std::size_t kCrackleEnd = 1023;  // the last byte is never written and stays 0
using Crackle = std::array<std::uint8_t, kCrackleSize>;

// The colours along the frame: a random walk over the eight shades 14, 16 .. 28. The first byte keeps the bare start
// value, as in the original, so one pixel of every line of the frame may come out dark.
Crackle make_crackle(std::uint8_t start, sim::Rng rng) {
    Crackle c{};
    c[0] = start;
    // 0 runs down, everything else up; a start of 2 or 3 never becomes 0, so most frames are nearly white (original).
    std::int32_t way = static_cast<std::int32_t>(rng.rnd(4)) - 1;
    for (std::size_t i = 1; i < kCrackleEnd; ++i) {
        std::int32_t v = c[i - 1];
        if (rng.rnd(4) == 1) {
            way = 1 - way;
        }
        for (int k = 0; k < 3 && rng.rnd(4) == 1; ++k) {
            v += way != 0 ? 1 : -1;
        }
        c[i] = static_cast<std::uint8_t>(std::clamp(v, 0, 7));
    }
    for (std::size_t i = 1; i < kCrackleEnd; ++i) {
        c[i] = static_cast<std::uint8_t>(14 + 2 * c[i]);
    }
    return c;
}

// A horizontal or vertical line, always from its upper end; `first` is the place in the crackle of its first pixel.
void crackle_line(Surface& surface, render::Point a, render::Point b, const Crackle& crackle, std::int32_t first) {
    if (std::max(a.x, b.x) < kMapWindow.x1 || std::min(a.x, b.x) > kMapWindow.x2 ||
        std::max(a.y, b.y) < kMapWindow.y1 || std::min(a.y, b.y) > kMapWindow.y2) {
        return;
    }
    a.x = std::clamp(a.x, kMapWindow.x1, kMapWindow.x2);
    b.x = std::clamp(b.x, kMapWindow.x1, kMapWindow.x2);
    a.y = std::clamp(a.y, kMapWindow.y1, kMapWindow.y2);
    b.y = std::clamp(b.y, kMapWindow.y1, kMapWindow.y2);
    if (a.y > b.y) {
        std::swap(a, b);
    }
    const std::int32_t dx = (b.x > a.x ? 1 : 0) - (b.x < a.x ? 1 : 0);
    const std::int32_t dy = dx == 0 ? 1 : 0;
    const std::int32_t n = dx == 0 ? b.y - a.y : (b.x - a.x) * dx;
    for (std::int32_t k = 0; k <= n; ++k) {
        surface.pixels().put({a.x + dx * k, a.y + dy * k},
                             crackle[static_cast<std::size_t>(first + k) & (kCrackleSize - 1)]);
    }
}

}  // namespace

// Where the frame stands at a step.
GrowingFrame growing_frame(render::Point from, render::Rect box, int step) noexcept {
    const std::int32_t w = box.w - kThickness;
    const std::int32_t h = box.h - kThickness;
    if (step >= kGrowingSteps) {
        return {{box.x, box.y}, w, h};
    }
    const bool right = box.x > from.x;
    const bool down = box.y >= from.y;
    // The corner of the box the frame's fixed corner travels to: the one nearest to the star, with the original's own
    // border checks and its missing step in one case.
    render::Point corner{box.x, box.y};
    if (right && down) {
        corner = {box.x + kThickness, box.y + kThickness};
    } else if (right) {
        corner.y = (box.y + h <= 421 ? box.y + h : box.y) - kThickness;
    } else {
        corner.x = (box.x + w <= 527 ? box.x + w : box.x) - kThickness;
        if (!down) {
            corner.y = (box.y + h <= 459 ? box.y + h : box.y) - kThickness;
        }
    }
    const std::int32_t fw = w * step / kGrowingSteps * (right ? 1 : -1);
    const std::int32_t fh = h * step / kGrowingSteps * (down ? 1 : -1);
    // The far corner stays inside the map window.
    const auto inside = [](std::int32_t v, std::int32_t low, std::int32_t high) {
        return v < low - 1 ? low : v > high ? high - 1 : v;
    };
    const std::int32_t far_x = from.x + (corner.x - from.x) / kGrowingSteps * step + fw;
    const std::int32_t far_y = from.y + (corner.y - from.y) / kGrowingSteps * step + fh;
    return {
        {inside(far_x, kMapWindow.x1, kMapWindow.x2) - fw, inside(far_y, kMapWindow.y1, kMapWindow.y2) - fh}, fw, fh};
}

// Draws the frame's three lines deep at a step.
void draw_growing_frame(Surface& surface, render::Point from, render::Rect box, int step, std::uint32_t seed) {
    sim::Rng rng{seed};
    const auto start = static_cast<std::uint8_t>(rng.rnd(8) - 1);
    for (int k = 0; k < std::min(step, kGrowingSteps); ++k) {
        (void)rng.rnd(10);  // the original draws one number per step that it does not use
    }
    Crackle crackle = make_crackle(start, rng);
    const GrowingFrame f = growing_frame(from, box, step);
    for (std::int32_t k = 0; k < kThickness; ++k) {
        const render::Point a{f.at.x + k, f.at.y + k};
        const render::Point b{f.at.x + f.w - 1 - k, f.at.y + f.h - 1 - k};
        crackle_line(surface, a, {b.x, a.y}, crackle, 0);
        crackle_line(surface, {b.x, a.y}, b, crackle, f.w);
        std::reverse(crackle.begin(), crackle.begin() + kCrackleEnd);
        crackle_line(surface, a, {a.x, b.y}, crackle, f.w + f.h);
        crackle_line(surface, {a.x, b.y}, b, crackle, f.h + 2 * f.w);
    }
}

void MapBoxScreen::picture_changed() {
    (void)stand_on(side_of_map_box(corner()));
}

bool MapBoxScreen::stand_on(MapBoxSide side) {
    const auto opened = locate_ ? locate_(std::nullopt) : std::nullopt;
    if (!opened) {
        return true;
    }
    const auto stand = [this](const MapBoxPlace& place, std::optional<MapBoxSide> on) {
        const render::Rect box = reanchor(place.anchor, on);
        set_frame_shift(place.shift.x, place.shift.y);
        growth_ = Growth{place.shift, place.from, box};
        return side_of_map_box({box.x, box.y});
    };
    const MapBoxSide usual = stand(*opened, std::nullopt);
    if (usual == side) {
        return true;
    }
    // Both ways as before, else at least left or right of it, else above or below.
    for (const MapBoxSide wish : {side, MapBoxSide{side.right, usual.below}, MapBoxSide{usual.right, side.below}}) {
        const auto place = wish == usual ? std::nullopt : locate_(wish);
        if (!place) {
            continue;
        }
        constexpr std::int32_t kStarRoom = 8;  // of its picture around the middle
        const MapBoxSide own = stand(*place, std::nullopt);
        const render::Rect box = own == wish || stand(*place, wish) == wish ? growth_->box : render::Rect{};
        if (box.w == 0 ||
            render::Rect{box.x - kStarRoom, box.y - kStarRoom, box.w + 2 * kStarRoom, box.h + 2 * kStarRoom}.contains(
                place->from)) {
            continue;
        }
        // Where the original's rule would take another corner for this anchor, the box has to lie wholly on the side it
        // is to keep.
        const render::Point star = place->anchor;
        const bool beside = wish.right ? box.x >= star.x + kStarRoom : box.x + box.w <= star.x - kStarRoom;
        const bool over = wish.below ? box.y >= star.y + kStarRoom : box.y + box.h <= star.y - kStarRoom;
        if ((own.right == wish.right || beside) && (own.below == wish.below || over)) {
            return wish == side;
        }
    }
    (void)stand(*opened, std::nullopt);
    return false;
}

void GrowingBoxScreen::picture_changed() {
    if (auto* popup = dynamic_cast<MapBoxScreen*>(opened_.get()); popup && popup->locate_) {
        share_canvas(*popup);
        if (const auto& growth = popup->growth_) {
            set_frame_shift(growth->shift.x, growth->shift.y);
            from_ = growth->from;
            box_ = growth->box;
        }
    }
}

// One step per tick, then the box itself.
Transition GrowingBoxScreen::tick() {
    if (step_ < kGrowingSteps) {
        ++step_;
        return Transition::stay();
    }
    OPENMOO2_LOG_TRACE("ui", "growing box: done, the box opens");
    return Transition::replace(std::move(opened_));
}

}  // namespace openmoo2::ui
