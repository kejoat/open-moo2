// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "book_room.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace openmoo2::ui {
namespace {

// A place in the room, in squares: along the two walls from the corner, and up.
struct Place {
    double x = 0, y = 0, z = 0;
};
// A place as the camera sees it: to the right, up, and how far away.
struct Seen {
    double right = 0, up = 0, far = 0;
};

// The camera stands on the diagonal of the room and looks a little down. Fitted to the original's picture (2026-12-31).
constexpr double kDistance = 23.4;  // from the corner
constexpr double kHeight = 7;
constexpr double kDown = 0.2;      // how far it looks down, as an angle
constexpr double kFocal = 250;     // in dots of a room 180 wide
constexpr double kBelowFoot = 51;  // from the foot of the corner to the lower edge, in the same dots
constexpr double kNearest = 2;     // what is nearer is not drawn
constexpr int kSquares = 32;       // more than any window shows

Seen seen_from_camera(const Place& p) {
    const double half = std::sqrt(0.5);
    const double depth = kDistance - (p.x + p.y) * half;
    const double up = p.z - kHeight;
    return {(p.x - p.y) * half, depth * std::sin(kDown) + up * std::cos(kDown),
            depth * std::cos(kDown) - up * std::sin(kDown)};
}

// The dots of one room; a line lights the two dots it runs between, each by its share.
class Room {
public:
    explicit Room(render::Size size)
        : size_(size),
          scale_(size.w / static_cast<double>(kRoomSize.w)),
          light_(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h), 0) {
        const Seen foot = seen_from_camera({});
        middle_ = size.w / 2.0;
        horizon_ = size.h - kBelowFoot * scale_ + kFocal * scale_ * foot.up / foot.far;
    }

    void line(const Place& from, const Place& to) {
        Seen a = seen_from_camera(from);
        Seen b = seen_from_camera(to);
        if (a.far < b.far) {
            std::swap(a, b);
        }
        if (a.far <= kNearest) {
            return;
        }
        if (b.far < kNearest) {  // cut where it comes too near
            const double part = (a.far - kNearest) / (a.far - b.far);
            b = {a.right + (b.right - a.right) * part, a.up + (b.up - a.up) * part, kNearest};
        }
        const double x1 = middle_ + kFocal * scale_ * a.right / a.far;
        const double y1 = horizon_ - kFocal * scale_ * a.up / a.far;
        const double x2 = middle_ + kFocal * scale_ * b.right / b.far;
        const double y2 = horizon_ - kFocal * scale_ * b.up / b.far;
        if (std::abs(x2 - x1) >= std::abs(y2 - y1)) {
            along(x1, y1, x2, y2, size_.w,
                  [this](std::int32_t at, std::int32_t across, double share) { put(at, across, share); });
        } else {
            along(y1, x1, y2, x2, size_.h,
                  [this](std::int32_t at, std::int32_t across, double share) { put(across, at, share); });
        }
    }

    [[nodiscard]] std::vector<std::uint8_t> steps() const {
        std::vector<std::uint8_t> out(light_.size());
        std::ranges::transform(light_, out.begin(), [](double light) {
            return light > 0.7    ? std::uint8_t{3}
                   : light > 0.4  ? std::uint8_t{2}
                   : light > 0.15 ? std::uint8_t{1}
                                  : std::uint8_t{0};
        });
        return out;
    }

private:
    // One step for every dot in the direction in which the line is longer.
    template <typename Put>
    static void along(double a1, double b1, double a2, double b2, std::int32_t end, const Put& put) {
        if (a1 > a2) {
            std::swap(a1, a2);
            std::swap(b1, b2);
        }
        const double slope = a2 > a1 ? (b2 - b1) / (a2 - a1) : 0;
        const auto last = static_cast<std::int32_t>(std::floor(std::min(a2, end - 1.0)));
        for (auto at = static_cast<std::int32_t>(std::ceil(std::max(a1, 0.0))); at <= last; ++at) {
            const double across = b1 + (at - a1) * slope;
            if (across < -1 || across > 100000) {
                continue;
            }
            const double whole = std::floor(across);
            put(at, static_cast<std::int32_t>(whole), 1 - (across - whole));
            put(at, static_cast<std::int32_t>(whole) + 1, across - whole);
        }
    }

    void put(std::int32_t x, std::int32_t y, double share) {
        if (x >= 0 && y >= 0 && x < size_.w && y < size_.h) {
            double& light =
                light_[static_cast<std::size_t>(y) * static_cast<std::size_t>(size_.w) + static_cast<std::size_t>(x)];
            light = std::max(light, share);
        }
    }

    render::Size size_;
    double scale_;
    double middle_ = 0;
    double horizon_ = 0;  // the row the camera looks at
    std::vector<double> light_;
};

}  // namespace

std::vector<std::uint8_t> room_lines(render::Size size) {
    if (size.w <= 0 || size.h <= 0) {
        return {};
    }
    Room room(size);
    constexpr double kEnd = kSquares;
    for (int n = 0; n <= kSquares; ++n) {
        const double at = n;
        // On each wall one upright line and one level line, on the floor one along each wall.
        room.line({at, 0, 0}, {at, 0, kEnd});
        room.line({0, at, 0}, {0, at, kEnd});
        room.line({0, 0, at}, {kEnd, 0, at});
        room.line({0, 0, at}, {0, kEnd, at});
        room.line({at, 0, 0}, {at, kEnd, 0});
        room.line({0, at, 0}, {kEnd, at, 0});
    }
    return room.steps();
}

}  // namespace openmoo2::ui
