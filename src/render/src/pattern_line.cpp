// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The original's lines with a moving colour pattern: its clipping and its run-length drawing.
#include "openmoo2/render/pattern_line.hpp"

#include <algorithm>
#include <utility>

namespace openmoo2::render {
namespace {

// The original's clip step, transcribed: first the columns, then the rows. Returns true when nothing is left. The
// divisions truncate toward zero like the original's 32-bit signed division.
bool clip_line(std::int32_t& x0, std::int32_t& y0, std::int32_t& x1, std::int32_t& y1, const ClipRect& c) noexcept {
    // Columns: a vertical line is trimmed at once, any other is cut at the left and right limit.
    if (x0 == x1) {
        if (x0 < c.x1 || x1 > c.x2) {
            return true;
        }
        if (y1 < y0) {
            std::swap(y0, y1);
        }
        if (y1 < c.y1 || y0 > c.y2) {
            return true;
        }
        y0 = std::max(y0, c.y1);
        y1 = std::min(y1, c.y2);
    } else {
        if (x1 < x0) {
            std::swap(x0, x1);
            std::swap(y0, y1);
        }
        const std::int32_t dy = y1 - y0;
        const std::int32_t dx = x1 - x0;
        if (x0 < c.x1) {
            y0 = (c.x1 - x0) * dy / dx + y0;
            x0 = c.x1;
        }
        if (x0 > x1) {
            return true;
        }
        if (x1 > c.x2) {
            y1 = (c.x2 - x0) * dy / dx + y0;
            x1 = c.x2;
        }
        if (x1 < x0) {
            return true;
        }
    }
    // Rows: the same at the top and bottom limit.
    if (y0 == y1) {
        if (y0 < c.y1 || y1 > c.y2) {
            return true;
        }
        if (x1 < x0) {
            std::swap(x0, x1);
        }
        if (x1 < c.x1 || x0 > c.x2) {
            return true;
        }
        x0 = std::max(x0, c.x1);
        x1 = std::min(x1, c.x2);
    } else {
        if (y1 < y0) {
            std::swap(y0, y1);
            std::swap(x0, x1);
        }
        const std::int32_t dx = x1 - x0;
        const std::int32_t dy = y1 - y0;
        if (y0 < c.y1) {
            x0 = (c.y1 - y0) * dx / dy + x0;
            y0 = c.y1;
        }
        if (y0 > y1) {
            return true;
        }
        if (y1 > c.y2) {
            x1 = (c.y2 - y0) * dx / dy + x0;
            y1 = c.y2;
        }
        if (y1 < y0) {
            return true;
        }
    }
    return false;
}

// Writes the pixels in drawing order: colour (phase++) & mask each.
class Pen {
public:
    Pen(Framebuffer8& fb, std::span<const std::uint8_t> colours, std::int32_t mask, std::int32_t phase, std::int32_t x,
        std::int32_t y) noexcept
        : fb_(fb), colours_(colours), mask_(mask), phase_(phase), x_(x), y_(y) {}

    void plot() noexcept {
        if (const auto k = static_cast<std::size_t>(phase_ & mask_); k < colours_.size()) {
            fb_.put({x_, y_}, colours_[k]);
        }
        ++phase_;
    }
    // A run of `len` pixels along x (direction dir), then one row down, as the original's shallow case does.
    void row_run(std::int32_t len, std::int32_t dir) noexcept {
        for (std::int32_t i = 0; i < len; ++i) {
            plot();
            x_ += dir;
        }
        ++y_;
    }
    // A run along y, then one column over (steep case).
    void column_run(std::int32_t len, std::int32_t dir) noexcept {
        for (std::int32_t i = 0; i < len; ++i) {
            plot();
            ++y_;
        }
        x_ += dir;
    }
    void step(std::int32_t dx, std::int32_t dy) noexcept {
        plot();
        x_ += dx;
        y_ += dy;
    }

private:
    Framebuffer8& fb_;
    std::span<const std::uint8_t> colours_;
    std::int32_t mask_;
    std::int32_t phase_;
    std::int32_t x_;
    std::int32_t y_;
};

// The run-length Bresenham of the original: `major` is the longer axis' length, `minor` the shorter one's (both > 0,
// major > minor). Every one of the minor + 1 runs has the quotient's length, the first and last about half of it.
template <typename Run>
void run_length_line(std::int32_t major, std::int32_t minor, Run run) noexcept {
    const std::int32_t q = major / minor;
    const std::int32_t rem = major % minor;
    const std::int32_t r2 = 2 * rem;
    const std::int32_t two_minor = 2 * minor;
    std::int32_t err = rem - two_minor;
    const std::int32_t last = (q >> 1) + 1;
    std::int32_t first = last;
    if (r2 == 0 && (q & 1) == 0) {
        --first;
    }
    if ((q & 1) != 0) {
        err += minor;
    }
    run(first);
    for (std::int32_t i = 0; i < minor - 1; ++i) {
        std::int32_t len = q;
        err += r2;
        if (err > 0) {
            ++len;
            err -= two_minor;
        }
        run(len);
    }
    run(last);
}

void draw_line(Framebuffer8& fb, Point a, Point b, std::span<const std::uint8_t> colours, std::int32_t mask,
               std::int32_t phase, const ClipRect* clip) noexcept {
    // Clip, draw downwards, then by the line's slope: straight, diagonal, shallow or steep.
    std::int32_t x0 = a.x;
    std::int32_t y0 = a.y;
    std::int32_t x1 = b.x;
    std::int32_t y1 = b.y;
    if (clip != nullptr && clip_line(x0, y0, x1, y1, *clip)) {
        return;
    }
    if (y0 > y1) {
        std::swap(x0, x1);
        std::swap(y0, y1);
    }
    std::int32_t dx = x1 - x0;
    const std::int32_t dir = dx < 0 ? -1 : 1;
    dx = dx < 0 ? -dx : dx;
    const std::int32_t dy = y1 - y0;
    Pen pen(fb, colours, mask, phase, x0, y0);
    if (dx == 0) {
        for (std::int32_t i = 0; i <= dy; ++i) {
            pen.step(0, 1);
        }
    } else if (dy == 0) {
        for (std::int32_t i = 0; i <= dx; ++i) {
            pen.step(dir, 0);
        }
    } else if (dx == dy) {
        for (std::int32_t i = 0; i <= dx; ++i) {
            pen.step(dir, 1);
        }
    } else if (dx > dy) {
        run_length_line(dx, dy, [&](std::int32_t len) { pen.row_run(len, dir); });
    } else {
        run_length_line(dy, dx, [&](std::int32_t len) { pen.column_run(len, dir); });
    }
}

}  // namespace

void draw_pattern_line(Framebuffer8& fb, Point a, Point b, const LinePattern& pattern, std::int32_t phase,
                       const ClipRect* clip) noexcept {
    draw_line(fb, a, b, pattern, 7, phase, clip);
}

void draw_colour_line(Framebuffer8& fb, Point a, Point b, std::span<const std::uint8_t> colours,
                      const ClipRect* clip) noexcept {
    constexpr std::int32_t kMask = 0x3FF;
    draw_line(fb, a, b, colours, kMask, 0, clip);
}

void movement_line(Framebuffer8& fb, Point from, Point to, const LinePattern& pattern, std::int32_t counter,
                   const ClipRect* clip) noexcept {
    // The pattern is used as it is (shifted backwards with the counter) for a line that runs down, and mirrored for one
    // that runs up, so that it moves the same way along the line either way.
    const bool downwards = to.x > from.x ? to.y >= from.y : to.y > from.y;
    if (downwards) {
        draw_pattern_line(fb, from, to, pattern, std::max(7 - counter, 0), clip);
    } else {
        LinePattern mirrored{};
        std::reverse_copy(pattern.begin(), pattern.end(), mirrored.begin());
        draw_pattern_line(fb, from, to, mirrored, counter, clip);
    }
}

}  // namespace openmoo2::render
