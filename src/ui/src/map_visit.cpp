// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_visit.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace openmoo2::ui {

MapVisit::MapVisit(std::size_t star, FinePoint at, const FineView& from, const FineView& to) noexcept
    : star_(star), at_(at), from_(from), to_(to) {}

void MapVisit::tick() noexcept {
    const auto next = [this](Part part) {
        part_ = part;
        ticks_ = 0;
    };
    ++ticks_;
    if (part_ == Part::closer && ticks_ >= kMoveTicks) {
        next(Part::blink);
    } else if (part_ == Part::blink && ticks_ >= kBlinks * kBlinkTicks) {
        next(Part::back);
    } else if (part_ == Part::back && ticks_ >= kMoveTicks) {
        next(Part::over);
    }
}

// Between a view and the star in the middle: the logarithm of the scale and the star's distance to the middle of the
// window, in pixels, go the same part of their way. So the star moves on a straight line over the window.
FineView MapVisit::view() const noexcept {
    if (part_ == Part::over) {
        return to_;
    }
    const FineView& far = part_ == Part::back ? to_ : from_;
    const double time = part_ == Part::blink ? 1.0 : static_cast<double>(ticks_) / kMoveTicks;
    const double soft = time * time * time * (time * (time * 6.0 - 15.0) + 10.0);  // starts and ends without a jerk
    const double near = part_ == Part::back ? 1.0 - soft : soft;
    if (near <= 0.0) {
        return far;
    }
    const double closest = std::min(kClosestFineScale, far.scale);
    const double scale = far.scale * std::pow(closest / far.scale, near);
    const double pixels = (1.0 - near) * scale / far.scale;  // the galaxy units of that distance at the new scale
    return {.scale = scale, .x = at_.x - (at_.x - far.x) * pixels, .y = at_.y - (at_.y - far.y) * pixels};
}

double MapVisit::star_share() const noexcept {
    if (part_ != Part::blink) {
        return 1.0;
    }
    constexpr double kGone = 0.2;  // so much of its size is missing in the middle of a pulse (#2614: it was 0.9)
    const double wave = std::sin(std::numbers::pi * (ticks_ % kBlinkTicks) / kBlinkTicks);
    return 1.0 - kGone * wave * wave;
}

}  // namespace openmoo2::ui
