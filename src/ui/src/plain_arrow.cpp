// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/plain_arrow.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace openmoo2::ui {
namespace {

struct Spot {
    double x = 0;
    double y = 0;
};

// The outline in a square of 32 x 32, clockwise from the tip; the last part is the shaft.
constexpr double kSquare = 32;
constexpr double kEdge = 1.1;  // how wide the black edge is there
constexpr std::array<Spot, 7> kOutline{
    {{0, 0}, {13, 13}, {7.6, 13}, {10.7, 19.6}, {7.9, 20.9}, {4.8, 14.2}, {0, 18.4}}};

// Whether a spot lies in the outline, and how far from it.
struct Under {
    bool inside = false;
    double edge = kSquare;
};
Under under(Spot p) {
    Under out;
    for (std::size_t i = 0; i < kOutline.size(); ++i) {
        const Spot a = kOutline[i];
        const Spot b = kOutline[(i + 1) % kOutline.size()];
        if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + ((p.y - a.y) * (b.x - a.x) / (b.y - a.y))) {
            out.inside = !out.inside;
        }
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double along = std::clamp((((p.x - a.x) * dx) + ((p.y - a.y) * dy)) / ((dx * dx) + (dy * dy)), 0.0, 1.0);
        out.edge = std::min(out.edge, std::hypot(p.x - a.x - (along * dx), p.y - a.y - (along * dy)));
    }
    return out;
}

}  // namespace

render::Rgba32Image plain_arrow(std::int32_t side) {
    constexpr int kFine = 4;  // looks per pixel in each direction, for smooth edges
    const double unit = kSquare / std::max(side, 1);
    render::Rgba32Image out;
    out.size = {static_cast<std::int32_t>(std::ceil(13 / unit)), static_cast<std::int32_t>(std::ceil(20.9 / unit))};
    out.bytes.assign(static_cast<std::size_t>(out.size.h) * out.pitch(), 0);
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            int covered = 0;
            int white = 0;
            for (int n = 0; n < kFine * kFine; ++n) {
                const Under at =
                    under({(x + ((n % kFine) + 0.5) / kFine) * unit, (y + ((n / kFine) + 0.5) / kFine) * unit});
                covered += at.inside ? 1 : 0;
                white += at.inside && at.edge > kEdge ? 1 : 0;
            }
            if (covered > 0) {
                std::uint8_t* to =
                    out.bytes.data() + (static_cast<std::size_t>(y) * out.pitch()) + (static_cast<std::size_t>(x) * 4);
                std::fill_n(to, 3, static_cast<std::uint8_t>(255 * white / covered));
                to[3] = static_cast<std::uint8_t>(255 * covered / (kFine * kFine));
            }
        }
    }
    return out;
}

}  // namespace openmoo2::ui
