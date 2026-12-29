// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_bar.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>
#include <vector>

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
constexpr std::int32_t kInkRow = 442, kInkRows = 9;     // the letters among them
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

// The dark line of each painted joint at some rows, from the left end of the bar to its right end; ZOOM stands between
// the fourth and the fifth.
constexpr std::array<std::int32_t, 6> kLineRows{427, 436, 445, 454, 463, 473};
constexpr std::array<std::array<std::int32_t, kLineRows.size()>, kPaintedBar + 2> kLines{
    {{21, 16, 12, 9, 6, 6},
     {93, 91, 86, 84, 82, 82},
     {166, 164, 161, 159, 158, 158},
     {236, 236, 235, 234, 234, 233},
     {309, 309, 308, 308, 308, 308},
     {381, 381, 383, 383, 383, 384},
     {454, 454, 457, 459, 460, 460},
     {527, 528, 530, 532, 535, 535}}};

// The column of a line in a row, between the measured rows on the straight way.
std::int32_t line_at(std::size_t line, std::int32_t row) noexcept {
    const auto& at = kLines.at(line);
    std::size_t n = 0;
    while (n + 2 < kLineRows.size() && row > kLineRows.at(n + 1)) {
        ++n;
    }
    const std::int32_t from = kLineRows.at(n), to = kLineRows.at(n + 1);
    const std::int32_t here = std::clamp(row, from, to);
    return (at.at(n) * (to - here) + at.at(n + 1) * (here - from) + (to - from) / 2) / (to - from);
}

// ---- the letters ----

// All eight words are written in one set of capitals, our own drawing after the painted ones: the painted words stand
// so close that no cut leaves every letter whole, and each has a slant of its own (#2421). Measures are tenths of a
// column and of a row; a letter is 90 high.
struct Spot {
    double x, y;
};
// A straight stroke between two rows, its ends level.
struct Beam {
    double top, foot;
    double left_top, right_top, left_foot, right_foot;
};
// A bent stroke along its middle.
struct Bend {
    double thick;
    std::vector<Spot> along;
};
struct Glyph {
    char letter;
    std::int32_t width;
    std::vector<Beam> beams;
    std::vector<Bend> bends;
};
constexpr double kHigh = 10.0 * kInkRows;

// An oval of the full height, from one angle to another, clockwise from the right.
Bend oval(double wide, double from, double to) {
    constexpr double kThick = 20, kSquare = 0.85;
    constexpr int kParts = 24;
    const double rx = (wide - kThick) / 2;
    const double ry = (kHigh - kThick * 0.9) / 2;
    Bend out{kThick, {}};
    for (int i = 0; i <= kParts; ++i) {
        const double angle = (from + (to - from) * i / kParts) * std::numbers::pi / 180;
        const double c = std::cos(angle);
        const double s = std::sin(angle);
        out.along.push_back({wide / 2 + rx * std::copysign(std::pow(std::abs(c), kSquare), c),
                             kHigh / 2 + ry * std::copysign(std::pow(std::abs(s), kSquare), s)});
    }
    return out;
}

std::vector<Glyph> make_glyphs() {
    constexpr double t = 24, h = 14.5;  // upright strokes, and level ones at the top
    const auto level = [](double top, double foot, double from, double to) {
        return Beam{top, foot, from, to, from, to};
    };
    const Beam stem = level(0, kHigh, 0, t);
    return {
        {'I', 24, {stem}, {}},
        {'L', 66, {stem, level(73, 90, 0, 66)}, {}},
        {'E', 70, {stem, level(0, h, 0, 68), level(34, 48, 0, 63), level(73, 90, 0, 70)}, {}},
        {'F', 66, {stem, level(0, h, 0, 66), level(35, 49, 0, 58)}, {}},
        {'T', 72, {level(0, h, 0, 72), level(0, 90, 25, 47)}, {}},
        {'N', 77, {stem, level(0, 90, 55, 77), {0, 90, 0, 25, 52, 77}}, {}},
        {'A', 86, {{0, 90, 31, 55, 0, 23}, {0, 90, 31, 55, 63, 86}, level(54, 69, 20, 66)}, {}},
        {'X', 84, {{0, 90, 0, 27, 57, 84}, {0, 90, 57, 84, 0, 27}}, {}},
        {'O', 84, {}, {oval(84, 0, 360)}},
        {'C', 80, {}, {oval(84, 42, 318)}},
        {'G',
         82,
         {level(44, 60, 44, 82), level(44, 90, 66, 82)},
         {oval(84, 90, 318), {20, {{42, 81}, {56, 79}, {66, 72}, {72, 60}}}}},
        {'D',
         78,
         {stem},
         {{18, {{15, 9}, {40, 9}, {55, 14}, {65, 26}, {68, 45}, {65, 64}, {55, 76}, {40, 81}, {15, 81}}}}},
        {'P', 72, {stem}, {{17, {{15, 8.5}, {45, 8.5}, {56, 12}, {62, 20}, {62, 34}, {56, 43}, {45, 47}, {15, 47}}}}},
        {'R',
         78,
         {stem, {46, 90, 38, 60, 54, 78}},
         {{17, {{15, 8.5}, {47, 8.5}, {59, 12}, {65, 20}, {65, 31}, {59, 40}, {47, 44}, {15, 44}}}}},
        {'S',
         74,
         {},
         {{18,
           {{64, 24},
            {59, 13},
            {47, 8.5},
            {28, 8.5},
            {15, 13},
            {10, 23},
            {14, 34},
            {28, 41},
            {47, 47},
            {60, 55},
            {65, 66},
            {59, 77},
            {46, 81.5},
            {27, 81.5},
            {14, 77},
            {8, 65}}}}},
    };
}

bool covers(const Glyph& glyph, Spot p) {
    for (const Beam& b : glyph.beams) {
        const double part = (p.y - b.top) / (b.foot - b.top);
        if (part >= 0 && part < 1 && p.x >= b.left_top + (b.left_foot - b.left_top) * part &&
            p.x < b.right_top + (b.right_foot - b.right_top) * part) {
            return true;
        }
    }
    for (const Bend& b : glyph.bends) {
        for (std::size_t i = 0; i + 1 < b.along.size(); ++i) {
            const Spot from = b.along[i];
            const Spot by{b.along[i + 1].x - from.x, b.along[i + 1].y - from.y};
            const double part =
                std::clamp(((p.x - from.x) * by.x + (p.y - from.y) * by.y) / (by.x * by.x + by.y * by.y), 0.0, 1.0);
            const double dx = p.x - from.x - part * by.x;
            const double dy = p.y - from.y - part * by.y;
            if (dx * dx + dy * dy <= b.thick * b.thick / 4) {
                return true;
            }
        }
    }
    return false;
}

// The painter's letters begin in the middle of their first row, so that row is never at full ink; without it the words
// look harder and blacker than the game's own (#2421).
constexpr double kSoftTop = 4.5;
constexpr std::int32_t kPad = 3;  // columns beside a letter for its slant

// How much of each pixel the letter covers; its top stands `lean` tenths of a column right of its foot.
PixelImage drawn(const Glyph& glyph, std::int32_t lean) {
    constexpr int kFine = 5;  // points a pixel is asked at, each way
    PixelImage out({(glyph.width + 9) / 10 + 2 * kPad, kInkRows}, 0);
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            int hit = 0;
            for (int i = 0; i < kFine * kFine; ++i) {
                const double down = (y + (i / kFine + 0.5) / kFine) * 10;
                const double right = (x - kPad + (i % kFine + 0.5) / kFine) * 10;
                hit += covers(glyph, {right - lean * (kHigh / 2 - down) / kHigh,
                                      (down - kSoftTop) * kHigh / (kHigh - kSoftTop)})
                           ? 1
                           : 0;
            }
            out.set(x, y, static_cast<std::int16_t>(hit * kFull / (kFine * kFine)));
        }
    }
    return out;
}

// The words from left to right. Each leans as the joints beside it do, the right side as the left one in a mirror.
struct Word {
    std::string_view letters;
    std::int32_t lean;
};
constexpr std::array<Word, kLongBar> kWords{{{"COLONIES", 24},
                                             {"PLANETS", 18},
                                             {"FLEETS", 12},
                                             {"DESIGN", 6},
                                             {"LEADERS", 0},
                                             {"RACES", -7},
                                             {"INFO", -13},
                                             {"CODEX", -19}}};

// Columns more or less between two letters than usual: open ones stand closer (where the
// letters are not at their closest already), two stems farther apart.
std::int32_t kerning(char before, char after, std::int32_t gap) noexcept {
    constexpr std::array<std::string_view, 4> kOpen{"LA", "RA", "AC", "EX"};
    if (std::ranges::any_of(kOpen, [&](std::string_view p) { return p[0] == before && p[1] == after; })) {
        return gap > 1 ? -1 : 0;
    }
    return before == 'I' || after == 'I' ? 1 : 0;
}

// Wide buttons have wide words: the space between the letters grows, the letters do not.
constexpr std::int32_t letter_gap(std::int32_t button) noexcept {
    constexpr std::int32_t kLooseFrom = 75, kLooseStep = 14, kLoosest = 4;
    return 1 + std::clamp((button - kLooseFrom) / kLooseStep, 0, kLoosest);
}

// The letters of a word side by side; kPad columns at both ends are for the slant.
PixelImage joined(std::string_view word, const std::vector<PixelImage>& letters, std::int32_t gap) {
    std::vector<std::int32_t> at;
    std::int32_t next = 0;
    for (std::size_t i = 0; i < letters.size(); ++i) {
        at.push_back(next + (i > 0 ? kerning(word[i - 1], word[i], gap) : 0));
        next = at.back() + letters[i].size.w - 2 * kPad + gap;
    }
    PixelImage out({next - gap + 2 * kPad, kInkRows}, 0);
    for (std::size_t i = 0; i < letters.size(); ++i) {
        for (std::int32_t y = 0; y < kInkRows; ++y) {
            for (std::int32_t x = 0; x < letters[i].size.w; ++x) {
                out.set(at[i] + x, y, std::max(out.at(at[i] + x, y), letters[i].at(x, y)));
            }
        }
    }
    return out;
}

// The metal under ink of this strength (0..kFull).
std::int32_t inked(std::int32_t metal, std::int32_t ink) noexcept {
    return metal > kInk ? metal - ((metal - kInk) * ink + kFull / 2) / kFull : metal;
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

// The Z of the painted ZOOM: its foot is only a grey line in the original's picture, though the other letters have a
// full one. Ours is whole, in ninths of the ink, with an empty column where the grey line began; the column behind it
// shows the metal of each row.
constexpr std::array<std::string_view, 8> kWholeZ{"066666666", "099999999", "000004994", "000049940",
                                                  "000499400", "004994000", "099999999", "066666666"};
constexpr render::Point kZAt{249, 445};
constexpr std::int32_t kZMetal = 258;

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
    const std::size_t line = painted < 3 ? painted : painted + 1;
    return {line_at(line, row) + 1, line_at(line + 1, row)};
}

BarSpan LongBar::span(std::size_t k, std::int32_t row) const noexcept {
    // The painted line each joint of the long bar shows; ZOOM's joint has one at each side.
    constexpr std::array<std::size_t, kLongBar + 1> kShows{0, 1, 2, 2, 3, 5, 6, 6, 7};
    constexpr std::size_t kZoom = kBarSide;
    const std::array<Joint, kLongBar + 1> parts = joints(*this);
    const std::size_t left = k == kZoom ? kShows[kZoom] + 1 : kShows.at(k);
    return {line_at(left, row) + parts.at(k).shift_at(row) + 1,
            line_at(kShows.at(k + 1), row) + parts.at(k + 1).shift_at(row)};
}

render::Rect LongBar::field(BarButton button) const noexcept {
    // As far from their joints as the original's own fields at the same end of their side.
    const std::size_t k = long_bar_place(button);
    if (button == BarButton::design) {
        return {left(k) + 9, 434, right(k) - left(k) - 11, 38};
    }
    return {left(k) + 2, 435, right(k) - left(k) - 12, 37};
}

render::Sprite with_whole_z(render::Sprite frame) {
    // Where the picture keeps a pixel; none for a transparent one.
    const auto byte = [&frame](std::int32_t x, std::int32_t y) -> std::uint8_t* {
        std::size_t at = frame.bytes.size();
        if (frame.coding == render::Sprite::Coding::raw) {
            at = static_cast<std::size_t>(y) * static_cast<std::size_t>(frame.size.w) + static_cast<std::size_t>(x);
        } else {
            for (const render::SpriteRun& run : frame.runs) {
                if (run.row == y && x >= run.column && x - run.column < static_cast<std::int32_t>(run.count)) {
                    at = run.offset + static_cast<std::size_t>(x - run.column);
                }
            }
        }
        return at < frame.bytes.size() ? &frame.bytes[at] : nullptr;
    };
    if (!(frame.size == kScreenSize)) {
        return frame;
    }
    for (std::size_t row = 0; row < kWholeZ.size(); ++row) {
        const std::int32_t y = kZAt.y + static_cast<std::int32_t>(row);
        const std::uint8_t* const metal = byte(kZMetal, y);
        for (std::size_t x = 0; metal != nullptr && x < kWholeZ.at(row).size(); ++x) {
            if (std::uint8_t* const to = byte(kZAt.x + static_cast<std::int32_t>(x), y); to != nullptr) {
                *to = static_cast<std::uint8_t>(inked(*metal, (kWholeZ.at(row)[x] - '0') * kFull / 9));
            }
        }
    }
    return frame;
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
    const std::vector<Glyph> glyphs = make_glyphs();
    for (std::size_t k = 0; k < kLongBar; ++k) {
        for (const char c : kWords.at(k).letters) {
            const auto glyph = std::ranges::find(glyphs, c, &Glyph::letter);
            out->letters_.at(k).push_back(drawn(*glyph, kWords.at(k).lean));
        }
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
        const PixelImage ink =
            joined(kWords.at(k).letters, letters_.at(k), letter_gap(places.right(k) - places.left(k)));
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
