// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What our own letters are drawn with (lettering.cpp, broad_letters.cpp): a grid of quarter pixels and a few strokes.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace openmoo2::ui::letters {

inline constexpr std::int32_t kQ = 4;  // grid cells per pixel

// A letter on the grid of quarter pixels, with the few strokes all letters are made of.
class Pen {
public:
    Pen(std::int32_t w, std::int32_t h, std::int32_t radius)
        : w_(w), h_(h), radius_(radius), cells_(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), false) {}
    [[nodiscard]] std::int32_t w() const noexcept { return w_; }
    [[nodiscard]] std::int32_t h() const noexcept { return h_; }
    [[nodiscard]] bool at(std::int32_t x, std::int32_t y) const { return cells_[index(x, y)]; }

    // Fills (or with `on` = false clears) from x0, y0 up to but not including x1, y1.
    void rect(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1, bool on = true) {
        for (std::int32_t y = std::max(y0, 0); y < std::min(y1, h_); ++y) {
            for (std::int32_t x = std::max(x0, 0); x < std::min(x1, w_); ++x) {
                cells_[index(x, y)] = on;
            }
        }
    }
    void clear(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) { rect(x0, y0, x1, y1, false); }
    // A stroke `wide` cells wide whose left edge runs from `top` at row y0 to `bottom` at row y1.
    void slant(std::int32_t top, std::int32_t bottom, std::int32_t wide, std::int32_t y0, std::int32_t y1) {
        const std::int32_t n = std::max(y1 - y0 - 1, 1);
        for (std::int32_t y = y0; y < y1; ++y) {
            // Rounded to the nearest cell, also for strokes that lean to the left.
            const std::int32_t twice = (bottom - top) * (y - y0) * 2 + n;
            const std::int32_t step = twice >= 0 ? twice / (2 * n) : -((-twice + 2 * n - 1) / (2 * n));
            rect(top + step, y, top + step + wide, y + 1);
        }
    }
    // Rounds the corner whose own cell is (x, y); dx, dy point into the letter.
    void corner(std::int32_t x, std::int32_t y, std::int32_t dx, std::int32_t dy) {
        for (std::int32_t j = 0; j < radius_; ++j) {
            for (std::int32_t i = 0; i < radius_; ++i) {
                const std::int32_t a = 2 * (radius_ - i) - 1;
                const std::int32_t b = 2 * (radius_ - j) - 1;
                if (a * a + b * b > 4 * radius_ * radius_) {
                    clear(x + dx * i, y + dy * j, x + dx * i + 1, y + dy * j + 1);
                }
            }
        }
    }

private:
    [[nodiscard]] std::size_t index(std::int32_t x, std::int32_t y) const noexcept {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(x);
    }
    std::int32_t w_;
    std::int32_t h_;
    std::int32_t radius_;
    std::vector<bool> cells_;
};

// Which corners `round` takes: upper left, upper right, lower left, lower right.
struct Corners {
    bool ul = true;
    bool ur = true;
    bool ll = true;
    bool lr = true;
};
inline void round_box(Pen& p, Corners which, std::int32_t x1, std::int32_t y0, std::int32_t y1) {
    if (which.ul) {
        p.corner(0, y0, 1, 1);
    }
    if (which.ur) {
        p.corner(x1 - 1, y0, -1, 1);
    }
    if (which.ll) {
        p.corner(0, y1 - 1, 1, -1);
    }
    if (which.lr) {
        p.corner(x1 - 1, y1 - 1, -1, -1);
    }
}

// The measures the strokes of a letter are placed by, in quarter pixels.
struct Measures {
    std::int32_t w = 0;    // width
    std::int32_t h = 0;    // height of the capitals
    std::int32_t s = 0;    // stem
    std::int32_t b = 0;    // bar
    std::int32_t t = 0;    // thin stroke
    std::int32_t r = 0;    // corner radius
    std::int32_t mid = 0;  // top of the middle bar, on a whole row
    bool tall = false;     // more than seven rows: the bowls close a row lower
};

// A box with its inside empty and its corners round.
inline void ring(Pen& p, const Measures& m, std::int32_t y0, std::int32_t y1, Corners round = {}) {
    p.rect(0, y0, m.w, y1);
    p.clear(m.s, y0 + m.b, m.w - m.s, y1 - m.b);
    round_box(p, round, m.w, y0, y1);
}

// The broad letters of the race buttons and of their titles (broad_letters.cpp). Pixels a letter is wider than an
// ordinary one; the capitals with slanting strokes; a small letter whose body begins at the row `u`; the little feet of
// the titles' capitals.
[[nodiscard]] std::int32_t broad_extra_width(char c);
bool draw_broad_capital(Pen& p, char c, const Measures& m);  // false = drawn as every capital
void draw_broad_small(Pen& p, char c, const Measures& m, std::int32_t u);
void add_serifs(Pen& p, char c, const Measures& m);

}  // namespace openmoo2::ui::letters
