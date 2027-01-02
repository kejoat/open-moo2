// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_bar.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

#include "bar_words.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {
namespace {

// ---- the painted bar ----

// Its buttons from joint to joint at the foot of the bar, and the columns of their plates that carry the words.
struct PaintedButton {
    std::int32_t left, right;
    std::int32_t word_from, word_to;
};
constexpr std::array<PaintedButton, kPaintedBar> kPainted{{{4, 82, 17, 80},
                                                           {82, 158, 91, 155},
                                                           {158, 233, 172, 225},
                                                           {308, 384, 315, 378},
                                                           {384, 460, 394, 449},
                                                           {460, 537, 478, 517}}};
constexpr std::int32_t kWordRow = 441, kWordRows = 11;  // the rows of a plate that a word may touch
constexpr std::int32_t kInkRow = 442;                   // the first row of the letters among them
constexpr std::int32_t kSunk = 7;                       // a button that is down has its word so much lower

// The metal and the letters are the even greys at the beginning of the palette: their numbers are their brightness.
constexpr std::int32_t kInk = 3;     // the letters
constexpr std::int32_t kFull = 256;  // full strength of the ink
constexpr std::int32_t kGreys = 31;

// ---- the long bar ----

// The bar is made of the painted joints, each with the metal beside it. All between two joints is laid anew, so that
// nothing is stretched and no piece is seen twice (#2422): the plates go evenly from one joint to the next, the ribs
// are the mean rib of the painted button at one distance, the lamps likewise. The joints lean the more the farther
// they are from ZOOM; one that has moved leans a little more or less, by whole columns up to the top.
constexpr std::array<std::int32_t, kPaintedBar> kCut{62, 132, 210, 357, 432, 504};
constexpr std::int32_t kFootRow = 475, kTopRow = 427, kSlope = 48;  // rows of a joint
constexpr std::int32_t kWordMiddle = 446;

// Columns of a painted button that are laid anew, and what repeats among them: the distance and the first dark one.
// Measured in the picture; `first` and `step` are those at which the mean of all is strongest.
struct Pattern {
    std::int32_t from, to;
    double step, first;
};
// The small slots at the top, the ribs at the foot, and the lamps of a button that is down (from the first to the last
// of three).
constexpr std::int32_t kSlotRow = 427, kSlotRows = 8;
constexpr std::array<Pattern, kPaintedBar> kSlots{{{30, 80, 4.27, 34.09},
                                                   {102, 152, 4.17, 102.52},
                                                   {176, 226, 4.02, 179.85},
                                                   {320, 371, 4.18, 323.66},
                                                   {393, 444, 4.34, 395.17},
                                                   {466, 516, 4.25, 468.13}}};
constexpr std::int32_t kRibRow = 454, kRibEnd = 473, kSunkRibEnd = 475;
constexpr std::array<Pattern, kPaintedBar> kRibs{{{16, 74, 4.64, 16.0},
                                                  {92, 149, 4.70, 95.92},
                                                  {168, 224, 4.67, 171.31},
                                                  {317, 375, 4.75, 321.55},
                                                  {393, 450, 4.78, 396.78},
                                                  {470, 526, 4.62, 473.08}}};
constexpr double kRibDepth = 1.15;  // the mean is a little flatter than one rib
constexpr std::int32_t kLampRow = 444, kLampRows = 4;
constexpr std::array<Pattern, kPaintedBar> kLamps{{{32, 71, 19.5, 32},
                                                   {106, 145, 19.5, 106},
                                                   {180, 217, 18.5, 180},
                                                   {325, 364, 19.5, 325},
                                                   {399, 438, 19.5, 399},
                                                   {472, 511, 19.5, 472}}};

struct Joint {
    std::int32_t from, to;                  // columns of the painted bar
    std::int32_t shift;                     // how far they moved to the right
    std::int32_t lean;                      // additional columns at the top
    std::optional<std::size_t> art_before;  // the painted buttons left and right of it
    std::optional<std::size_t> art_behind;
    std::optional<std::size_t> before;  // the buttons of the long bar there
    std::optional<std::size_t> behind;

    [[nodiscard]] std::int32_t shift_at(std::int32_t row) const noexcept {
        const std::int32_t up = kFootRow - std::clamp(row, kTopRow, kFootRow);
        const std::int32_t by = (std::abs(lean) * up * 2 + kSlope) / (2 * kSlope);
        return shift + (lean < 0 ? -by : by);
    }
};

std::array<Joint, 9> joints(const LongBar& bar) {
    const std::int32_t extra = bar.width - kScreenSize.w;
    constexpr auto none = std::nullopt;
    const auto at = [&](std::size_t k, std::int32_t painted) { return bar.left(k) - painted; };
    return {{{0, kCut[0], 0, 0, none, 0, none, 0},
             {kCut[0], kCut[1], at(1, kPainted[1].left), 1, 0, 1, 0, 1},
             {kCut[1], kCut[2], at(2, kPainted[2].left), 1, 1, 2, 1, 2},
             {kCut[1], kCut[2], at(3, kPainted[2].left), -1, 1, 2, 2, 3},
             {kCut[2], kCut[3], extra / 2, 0, 2, 3, 3, 4},
             {kCut[3], kCut[4], at(5, kPainted[4].left), -1, 3, 4, 4, 5},
             {kCut[4], kCut[5], at(6, kPainted[5].left), -1, 4, 5, 5, 6},
             {kCut[4], kCut[5], at(7, kPainted[5].left), 0, 4, 5, 6, 7},
             {kCut[5], kScreenSize.w, extra, 0, 5, none, 7, none}}};
}

// ---- the shape of the buttons ----

// The outline of the painted buttons, dot by dot (#2513). Each edge is a list of steps: from this row on the last (or
// the first) dot of the button lies in this column. The half-dark dots beside a joint belong to the joint. In the rows
// 428 to 433 the edge is the curve round the dark slot: the bright bevel outside of it does not look like the button
// (#2594), and the edge goes on from there to the side of the button. A row of 0 ends a list.
struct EdgeStep {
    std::int32_t row = 0, column = 0;
};
using Edge = std::array<EdgeStep, 18>;

// The first dots of the buttons, from COLONIES to INFO.
constexpr std::array<Edge, kPaintedBar> kFirst{
    {{{{428, 26},
       {429, 25},
       {430, 24},
       {431, 23},
       {434, 21},
       {435, 19},
       {436, 18},
       {437, 17},
       {438, 16},
       {439, 15},
       {443, 14},
       {447, 13},
       {450, 12},
       {453, 11},
       {455, 10},
       {458, 9},
       {461, 8},
       {465, 7}}},
     {{{428, 99},
       {429, 98},
       {430, 97},
       {431, 96},
       {433, 95},
       {434, 94},
       {435, 93},
       {436, 92},
       {437, 91},
       {438, 90},
       {441, 89},
       {444, 88},
       {447, 87},
       {452, 86},
       {456, 85},
       {459, 84},
       {465, 83}}},
     {{{428, 171},
       {429, 170},
       {430, 169},
       {432, 168},
       {434, 167},
       {435, 166},
       {436, 165},
       {437, 164},
       {441, 163},
       {445, 162},
       {451, 161},
       {456, 160},
       {461, 159}}},
     {{{428, 316}, {429, 315}, {430, 314}, {432, 313}, {434, 312}, {435, 311}, {452, 310}}},
     {{{428, 388}, {429, 387}, {430, 386}, {431, 385}, {434, 384}, {461, 385}}},
     {{{428, 461}, {429, 460}, {430, 459}, {447, 460}, {457, 461}}}}};
// Their last dots.
constexpr std::array<Edge, kPaintedBar> kLast{
    {{{{428, 84},
       {429, 85},
       {430, 86},
       {431, 87},
       {438, 86},
       {440, 85},
       {444, 84},
       {447, 83},
       {453, 82},
       {458, 81},
       {467, 80}}},
     {{{428, 157}, {429, 158}, {430, 159}, {432, 160}, {440, 159}, {446, 158}, {452, 157}, {464, 156}}},
     {{{428, 229}, {429, 230}, {430, 231}, {431, 232}}},
     {{{428, 374}, {429, 375}, {430, 376}, {431, 377}, {434, 378}, {435, 379}, {436, 380}, {443, 381}, {454, 382}}},
     {{{428, 447},
       {429, 448},
       {430, 449},
       {431, 450},
       {434, 451},
       {435, 452},
       {436, 453},
       {438, 454},
       {441, 455},
       {446, 456},
       {452, 457},
       {460, 458}}},
     {{{428, 519},
       {429, 520},
       {430, 521},
       {431, 522},
       {434, 524},
       {435, 526},
       {436, 527},
       {439, 528},
       {443, 529},
       {447, 530},
       {453, 531},
       {457, 532},
       {460, 533},
       {464, 534},
       {469, 533},
       {473, 532},
       {474, 531}}}}};

// The column of an edge in a row.
std::int32_t edge_at(const Edge& edge, std::int32_t row) noexcept {
    std::int32_t out = edge.front().column;
    for (const EdgeStep& step : edge) {
        if (step.row != 0 && step.row <= row) {
            out = step.column;
        }
    }
    return out;
}

// ---- the letters ----

// The words are our own letters, stored dot by dot (bar_words.hpp, #2626): the game draws what the owner chose by its
// looks, on the long bar and on the original's six buttons of the Remake.
constexpr std::int32_t kStrengths = 25;  // of the ink in the tables
constexpr std::int32_t kRowZoom = 445;   // the first row of ZOOM
constexpr std::int32_t kZoomLeft = 249;  // its columns on the original's screen
constexpr std::int32_t kZoomColumns = 44;
// The metal under ZOOM, row by row: its plate, and the first column of it, which lies in the shade.
constexpr std::array<std::int32_t, 8> kZoomMetal{12, 12, 12, 13, 13, 13, 12, 11};
constexpr std::array<std::int32_t, 8> kZoomShade{9, 10, 11, 11, 11, 11, 11, 9};

// The ink of one dot of a table, 0..kFull.
std::int32_t ink_of(char dot) noexcept {
    return dot == '.' ? 0 : (dot - 'a' + 1) * kFull / kStrengths;
}

// How strong the ink of a word is, dot by dot.
PixelImage written(std::span<const std::string_view> rows) {
    PixelImage out({static_cast<std::int32_t>(rows.front().size()), static_cast<std::int32_t>(rows.size())}, 0);
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            const char dot = rows[static_cast<std::size_t>(y)].at(static_cast<std::size_t>(x));
            out.set(x, y, static_cast<std::int16_t>(ink_of(dot)));
        }
    }
    return out;
}

// The metal under ink of this strength (0..kFull).
std::int32_t inked(std::int32_t metal, std::int32_t ink) noexcept {
    return metal > kInk ? metal - ((metal - kInk) * ink + kFull / 2) / kFull : metal;
}

// A word of the tables with its corner at `at`.
void write_word(const BarDots& dots, std::span<const std::string_view> rows, render::Point at) {
    for (std::size_t y = 0; y < rows.size(); ++y) {
        for (std::size_t x = 0; x < rows[y].size(); ++x) {
            std::uint8_t* const to = dots(at.x + static_cast<std::int32_t>(x), at.y + static_cast<std::int32_t>(y));
            if (to != nullptr) {
                *to = static_cast<std::uint8_t>(inked(*to, ink_of(rows[y][x])));
            }
        }
    }
}

// ---- the metal between two joints ----

std::int16_t grey(double v) noexcept {
    return static_cast<std::int16_t>(std::clamp(static_cast<std::int32_t>(std::floor(v + 0.5)), 0, kGreys));
}

// The painted columns of one side of a gap: the picture they are in, their pattern, and how far they moved.
struct Side {
    const PixelImage* picture;
    const Pattern* pattern;
    std::int32_t shift;
};

// A row of a painted pattern: the mean of all its ribs, against their own mean, and the brightness at both ends.
struct Mean {
    static constexpr std::size_t kSteps = 12;
    std::array<double, kSteps> rib{};
    double left = 0, right = 0;

    Mean(const Side& side, std::int32_t y) {
        const Pattern& p = *side.pattern;
        const auto at = [&](std::int32_t x) { return static_cast<double>(side.picture->at(x, y)); };
        const auto ribs = static_cast<std::int32_t>((p.to - p.first) / p.step);
        double all = 0;
        for (std::size_t k = 0; k < kSteps; ++k) {
            for (std::int32_t i = 0; i < ribs; ++i) {
                const double x = p.first + (i + static_cast<double>(k) / kSteps) * p.step;
                const auto whole = static_cast<std::int32_t>(x);
                rib.at(k) += (at(whole) * (whole + 1 - x) + at(whole + 1) * (x - whole)) / ribs;
            }
            all += rib.at(k) / kSteps;
        }
        for (double& v : rib) {
            v -= all;
        }
        constexpr std::int32_t kEnd = 9;  // two ribs
        for (std::int32_t i = 0; i < kEnd; ++i) {
            left += at(p.from + i) / kEnd;
            right += at(p.to - 1 - i) / kEnd;
        }
    }
    // The height at a place of the rib, 0..1.
    [[nodiscard]] double at(double place) const {
        const double k = place * kSteps;
        const auto whole = static_cast<std::size_t>(k);
        const double part = k - static_cast<double>(whole);
        return rib.at(whole % kSteps) * (1 - part) + rib.at((whole + 1) % kSteps) * part;
    }
};

// One row of ribs from the left joint to the right one: a whole number of steps fits between the painted ribs that
// stay on both sides, so there is no seam.
void lay_ribs(PixelImage& out, std::int32_t y, const Side& l, const Side& r, double depth) {
    const Pattern& a = *l.pattern;
    const Pattern& b = *r.pattern;
    const std::int32_t from = a.from + l.shift;
    const std::int32_t to = b.to + r.shift;
    const double begin = (a.from - a.first) / a.step;
    const double end = (b.to - b.first) / b.step;
    const double turns = end - begin + std::round((to - from) * 2 / (a.step + b.step) - (end - begin));
    const Mean left(l, y);
    const Mean right(r, y);
    for (std::int32_t x = from; x < to; ++x) {
        const double way = static_cast<double>(x - from) / (to - from);
        const double turn = begin + turns * way;
        const double place = turn - std::floor(turn);
        out.set(x, y,
                grey((left.left + left.at(place) * depth) * (1 - way) + (right.right + right.at(place) * depth) * way));
    }
}

// One row of lamps from the first of the left side to the last of the right one, at even distances, never closer than
// painted. They are no greys, so the painted columns are taken as they are: each lamp keeps its shape, only the dark
// metal between two grows.
void lay_lamps(PixelImage& out, std::int32_t y, const Side& l, const Side& r) {
    const std::int32_t from = l.pattern->from + l.shift;
    const std::int32_t wide = r.pattern->to + r.shift - from;
    const auto gaps = std::max(static_cast<std::int32_t>(wide / l.pattern->step), 1);
    const auto reach = static_cast<std::int32_t>(l.pattern->step / 2);  // from a lamp to the darkest place
    for (std::int32_t i = 0; i < gaps; ++i) {
        const std::int32_t lamp = i * wide / gaps;
        const std::int32_t next = (i + 1) * wide / gaps;
        for (std::int32_t x = lamp; x < next; ++x) {
            const bool behind = x - lamp <= next - x;  // nearer to the lamp on the left
            out.set(from + x, y,
                    behind ? l.picture->at(l.pattern->from + std::min(x - lamp, reach), y)
                           : r.picture->at(r.pattern->to - std::min(next - x, reach), y));
        }
    }
}

// One row of plain metal, evenly from the last column that stays on the left to the first on the right.
void lay_plain(PixelImage& out, std::int32_t y, const PixelImage& left, std::int32_t left_to, std::int32_t left_shift,
               const PixelImage& right, std::int32_t right_from, std::int32_t right_shift) {
    const std::int32_t from = left_to + left_shift;
    const std::int32_t to = right_from + right_shift;
    const double a = left.at(left_to - 1, y);
    const double b = right.at(right_from, y);
    for (std::int32_t x = from; x < to; ++x) {
        out.set(x, y, grey(a + (b - a) * (x - from + 1) / (to - from + 1)));
    }
}

}  // namespace

bool long_bar_fits(render::Size canvas) noexcept {
    constexpr std::int32_t kLeast = 840;                        // below it the longest word would touch the joints
    return canvas.w >= kLeast && canvas.w * 4 >= canvas.h * 7;  // a little below 16:9: its canvas has whole columns
}

// Both sides share their room in equal parts, so ZOOM stays in the middle.
std::int32_t LongBar::left(std::size_t k) const noexcept {
    const std::int32_t half = (width - kScreenSize.w) / 2;
    const bool right_side = k >= kBarSide;
    const std::int32_t from = right_side ? kPainted[3].left + half : kPainted[0].left;
    const std::int32_t to = right_side ? kPainted[5].right + 2 * half : kPainted[2].right + half;
    return from +
           (to - from) * static_cast<std::int32_t>(right_side ? k - kBarSide : k) / static_cast<std::int32_t>(kBarSide);
}

std::int32_t LongBar::right(std::size_t k) const noexcept {
    const std::int32_t half = (width - kScreenSize.w) / 2;
    return k + 1 == kBarSide   ? kPainted[2].right + half
           : k + 1 == kLongBar ? kPainted[5].right + 2 * half
                               : left(k + 1);
}

std::int32_t LongBar::shift(std::int32_t x) const noexcept {
    // Every painted button goes with its nearer joint; between them is ZOOM, behind the last one TURN.
    constexpr std::int32_t kZoomFrom = 236, kZoomTo = 308;
    const std::int32_t extra = width - kScreenSize.w;
    if (x < kPainted[0].left || x >= kPainted[5].right) {
        return x < kPainted[0].left ? 0 : extra;
    }
    if (x >= kZoomFrom && x < kZoomTo) {
        return extra / 2;
    }
    std::size_t k = 0;
    while (k + 1 < kPainted.size() && x >= kPainted.at(k + 1).left) {
        ++k;
    }
    const PaintedButton& b = kPainted.at(k);
    const std::size_t now = long_bar_place(k);
    return x < (b.left + b.right) / 2 ? left(now) - b.left : right(now) - b.right;
}

BarSpan painted_span(std::size_t painted, std::int32_t row) noexcept {
    return {edge_at(kFirst.at(painted), row), edge_at(kLast.at(painted), row) + 1};
}

BarSpan LongBar::span(std::size_t k, std::int32_t row) const noexcept {
    // Each end is that of the painted button its joint comes from.
    const std::array<Joint, kLongBar + 1> parts = joints(*this);
    const Joint& left = parts.at(k);
    const Joint& right = parts.at(k + 1);
    return {painted_span(*left.art_behind, row).from + left.shift_at(row),
            painted_span(*right.art_before, row).to + right.shift_at(row)};
}

render::Rect LongBar::field(BarButton button) const noexcept {
    // As far from their joints as the original's own fields at the same end of their side.
    const std::size_t k = long_bar_place(button);
    if (button == BarButton::design) {
        return {left(k) + 9, 434, right(k) - left(k) - 11, 38};
    }
    return {left(k) + 2, 435, right(k) - left(k) - 12, 37};
}

BarDots dots_of(render::Sprite& picture, render::Point corner) {
    return [&picture, corner](std::int32_t screen_x, std::int32_t screen_y) -> std::uint8_t* {
        const std::int32_t x = screen_x - corner.x;
        const std::int32_t y = screen_y - corner.y;
        std::size_t at = picture.bytes.size();
        if (picture.coding == render::Sprite::Coding::raw) {
            if (x >= 0 && x < picture.size.w && y >= 0 && y < picture.size.h) {
                at = static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.size.w) +
                     static_cast<std::size_t>(x);
            }
        } else {
            // The runs lie in the order of their rows. A picture of a mod may have very many of them.
            for (auto run = std::ranges::lower_bound(picture.runs, y, {}, &render::SpriteRun::row);
                 run != picture.runs.end() && run->row == y; ++run) {
                if (x >= run->column && x - run->column < static_cast<std::int32_t>(run->count)) {
                    at = run->offset + static_cast<std::size_t>(x - run->column);
                }
            }
        }
        return at < picture.bytes.size() ? &picture.bytes[at] : nullptr;
    };
}

bool is_grey_bar(const render::Sprite& frame) {
    // From the first rib to the last, from the slots down to the end of the ribs: all that other metal is made from.
    const std::int32_t from = kRibs.front().from, to = kRibs.back().to;
    const auto grey_there = [&](std::int32_t y, std::int32_t x, std::uint8_t v) {
        return y < kSlotRow || y >= kRibEnd || x < from || x > to || v <= kGreys;
    };
    if (frame.coding == render::Sprite::Coding::raw) {
        for (std::size_t i = 0; i < frame.bytes.size() && frame.size.w > 0; ++i) {
            const auto at = static_cast<std::int32_t>(i);
            if (!grey_there(at / frame.size.w, at % frame.size.w, frame.bytes[i])) {
                return false;
            }
        }
        return true;
    }
    return std::ranges::all_of(frame.runs, [&](const render::SpriteRun& run) {
        for (std::uint32_t k = 0; k < run.count; ++k) {
            if (!grey_there(run.row, run.column + static_cast<std::int32_t>(k), frame.bytes.at(run.offset + k))) {
                return false;
            }
        }
        return true;
    });
}

render::Sprite without_bar_words(render::Sprite picture, render::Point corner, std::optional<std::size_t> held) {
    const BarDots dots = dots_of(picture, corner);
    // Each plate goes evenly from the column left of its word to the one right of it, as on the long bar.
    for (std::size_t k = 0; k < kPaintedBar; ++k) {
        const PaintedButton& b = kPainted.at(k);
        for (std::int32_t row = kWordRow; row < kWordRow + kWordRows; ++row) {
            const std::int32_t y = row + (held == k ? kSunk : 0);
            const std::uint8_t* const left = dots(b.word_from - 1, y);
            const std::uint8_t* const right = dots(b.word_to, y);
            if (left == nullptr || right == nullptr) {
                continue;
            }
            const double a = *left;
            const double z = *right;
            for (std::int32_t x = b.word_from; x < b.word_to; ++x) {
                if (std::uint8_t* const to = dots(x, y); to != nullptr) {
                    const double way = static_cast<double>(x - b.word_from + 1) / (b.word_to - b.word_from + 1);
                    *to = static_cast<std::uint8_t>(grey(a + (z - a) * way));
                }
            }
        }
    }
    // ZOOM, on its plate of its own; the pictures of its pressed halves do not reach these rows.
    for (std::size_t row = 0; row < kZoomMetal.size(); ++row) {
        for (std::int32_t x = 0; x < kZoomColumns; ++x) {
            std::uint8_t* const to = dots(kZoomLeft + x, kRowZoom + static_cast<std::int32_t>(row));
            if (to == nullptr) {
                continue;
            }
            std::int32_t metal = kZoomMetal.at(row);
            if (x == 0) {
                metal = kZoomShade.at(row);
            } else if (x == kZoomColumns - 1) {
                metal -= 2;
            } else if (x == 1 || x == kZoomColumns - 2) {
                metal -= 1;
            }
            *to = static_cast<std::uint8_t>(metal);
        }
    }
    const auto width = static_cast<std::int32_t>(bar_words::kZoom.front().size());
    write_word(dots, bar_words::kZoom, {kZoomLeft + (kZoomColumns - width + 1) / 2, kRowZoom});
    return picture;
}

void write_bar_words(const BarDots& dots, std::optional<std::size_t> held,
                     const std::array<std::int32_t, kPaintedBar>& moved) {
    for (std::size_t k = 0; k < kPaintedBar; ++k) {
        const bar_words::WordRows& word = bar_words::kPainted.at(k);
        const BarSpan plate = painted_span(k, kWordMiddle);
        const auto width = static_cast<std::int32_t>(word.front().size());
        const std::int32_t x = plate.from + (plate.to - plate.from - width + 1) / 2;
        write_word(dots, word, {x + moved.at(k), kInkRow + (held == k ? kSunk : 0)});
    }
}

std::shared_ptr<const BarParts> BarParts::from(
    const render::Sprite* frame, std::span<const std::shared_ptr<const render::Sprite>, kPaintedBar> pressed,
    std::span<const render::Point, kPaintedBar> at) {
    if (frame == nullptr || !(frame->size == kScreenSize)) {
        return nullptr;
    }
    auto out = std::make_shared<BarParts>();
    out->plain_ = cropped(to_pixels(*frame), {0, kBarRow, kScreenSize.w, kBarRows});
    for (std::size_t k = 0; k < kPaintedBar; ++k) {
        if (!pressed[k]) {
            return nullptr;
        }
        PixelImage down = out->plain_;
        const PixelImage part = to_pixels(*pressed[k]);
        for (std::int32_t y = 0; y < part.size.h; ++y) {
            for (std::int32_t x = 0; x < part.size.w; ++x) {
                if (const std::int16_t v = part.at(x, y); v >= 0) {
                    down.set(at[k].x + x, at[k].y - kBarRow + y, v);
                }
            }
        }
        out->down_.at(k) = std::move(down);
    }
    for (std::size_t k = 0; k < kLongBar; ++k) {
        out->words_.at(k) = written(bar_words::kLong.at(k));
    }
    return out;
}

PixelImage BarParts::bar(std::int32_t width, std::optional<std::size_t> held) const {
    const LongBar places{width};
    const std::array<Joint, 9> parts = joints(places);
    PixelImage out({width, kBarRows}, 0);
    // The joints beside the button that is down are those of the painted picture of such a button.
    const auto picture = [&](const Joint& j) -> const PixelImage& {
        if (held && j.before == held) {
            return down_.at(*j.art_before);
        }
        return held && j.behind == held ? down_.at(*j.art_behind) : plain_;
    };
    for (std::int32_t y = 0; y < kBarRows; ++y) {
        const std::int32_t row = kBarRow + y;
        for (const Joint& j : parts) {
            for (std::int32_t x = j.from; x < j.to; ++x) {
                out.set(x + j.shift_at(row), y, picture(j).at(x, y));
            }
        }
        // The metal of button `n` between two joints.
        for (std::size_t n = 0; n < kLongBar; ++n) {
            const Joint& l = parts.at(n);
            const Joint& r = parts.at(n + 1);
            const std::size_t left = *l.art_behind;
            const std::size_t right = *r.art_before;
            const auto lay = [&](const auto& how, const std::array<Pattern, kPaintedBar>& patterns, auto... more) {
                how(out, y, Side{&picture(l), &patterns.at(left), l.shift_at(row)},
                    Side{&picture(r), &patterns.at(right), r.shift_at(row)}, more...);
            };
            const bool down = held == n;
            const std::int32_t own = row - (down ? kSunk : 0);  // the same row of a button that is up
            if (own >= kSlotRow && own < kSlotRow + kSlotRows) {
                lay(lay_ribs, kSlots, 1.0);
            } else if (own >= kRibRow && row < (down ? kSunkRibEnd : kRibEnd)) {
                lay(lay_ribs, kRibs, kRibDepth);
            } else if (down && row >= kLampRow && row < kLampRow + kLampRows) {
                lay(lay_lamps, kLamps);
            } else {
                // The rows with the word begin and end where the painted one does.
                const bool word = own >= kWordRow && own < kWordRow + kWordRows;
                const auto& around = own < kWordRow ? kSlots : kRibs;
                lay_plain(out, y, picture(l), word ? kPainted.at(left).word_from : around.at(left).from,
                          l.shift_at(row), picture(r), word ? kPainted.at(right).word_to : around.at(right).to,
                          r.shift_at(row));
            }
        }
    }
    // The words, each in the middle of its plate.
    for (std::size_t k = 0; k < kLongBar; ++k) {
        const PixelImage& ink = words_.at(k);
        // The plate's ends where the words are: its joints there, and the leaning ends of the bar and ZOOM's pillars.
        const auto end = [&](std::size_t n, std::int32_t painted_at) {
            return painted_at + parts.at(n).shift_at(kWordMiddle);
        };
        const std::array<std::int32_t, 10> ends{end(0, 13),  end(1, 85),  end(2, 161), end(3, 161), end(4, 234),
                                                end(4, 309), end(5, 383), end(6, 458), end(7, 458), end(8, 530)};
        const std::size_t e = k < kBarSide ? k : k + 1;
        const std::int32_t left = (ends.at(e) + ends.at(e + 1) - ink.size.w + 1) / 2;
        const std::int32_t top = kInkRow - kBarRow + (held == k ? kSunk : 0);
        for (std::int32_t y = 0; y < ink.size.h; ++y) {
            for (std::int32_t x = 0; x < ink.size.w; ++x) {
                out.set(left + x, top + y, static_cast<std::int16_t>(inked(out.at(left + x, top + y), ink.at(x, y))));
            }
        }
    }
    return out;
}

}  // namespace openmoo2::ui
