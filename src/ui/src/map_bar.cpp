// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_bar.hpp"

#include <algorithm>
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
constexpr std::int32_t kInkRow = 1, kInkRows = 9;       // the letters among them
constexpr std::int32_t kSunk = 7;                       // a button that is down has its word so much lower
constexpr std::int32_t kWordEdge = 2;                   // columns beside a word that are looked at, too

// The metal and the letters are the even greys at the beginning of the palette: their numbers are their brightness.
constexpr std::int32_t kInk = 3;     // the letters
constexpr std::int32_t kFull = 256;  // full strength of the ink
constexpr std::int32_t kHaze = 33;   // up to here it is the shine of the metal

// ---- the long bar ----

// The bar is made of the painted joints, each with the metal beside it up to a cut in the ribs of the two buttons.
// Between two joints the metal goes on with the columns before the cut, so no part is stretched. The joints lean the
// more the farther they are from ZOOM; one that has moved leans a little more or less, by whole columns up to the top.
constexpr std::array<std::int32_t, kPaintedBar> kCut{62, 132, 210, 357, 432, 504};
constexpr std::int32_t kRibTile = 28;                               // six ribs
constexpr std::int32_t kLampTile = 19;                              // from lamp to lamp above a button that is down
constexpr std::int32_t kLampRow = 444, kLampRows = 4;               // where they shine
constexpr std::int32_t kFootRow = 475, kTopRow = 427, kSlope = 48;  // rows of a joint
constexpr std::int32_t kWordMiddle = 446;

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

// Where one letter ends and the next begins in a painted word, at its top and at its foot, in columns of `words_`.
struct Seam {
    std::int32_t top, foot;
};
constexpr std::array<Seam, 7> kColonies{{{11, 9}, {20, 18}, {26, 25}, {35, 33}, {44, 43}, {49, 47}, {56, 55}}};
constexpr std::array<Seam, 6> kPlanets{{{11, 9}, {20, 18}, {29, 28}, {39, 38}, {48, 47}, {57, 55}}};
constexpr std::array<Seam, 5> kFleets{{{11, 9}, {18, 18}, {27, 27}, {36, 36}, {45, 42}}};
constexpr std::array<Seam, 6> kLeaders{{{10, 11}, {20, 20}, {28, 29}, {38, 37}, {47, 47}, {56, 56}}};
constexpr std::array<Seam, 4> kRaces{{{14, 14}, {25, 25}, {36, 36}, {46, 46}}};
constexpr std::array<Seam, 3> kInfo{{{7, 8}, {18, 20}, {28, 29}}};
constexpr std::array<std::span<const Seam>, kPaintedBar> kSeams{kColonies, kPlanets, kFleets, kLeaders, kRaces, kInfo};

// The letters of the new words. Most are those of the painted words; two are not in them and are our own drawing,
// their ink in ninths. `lean`: how many tenths of a column the letter's top stands right of its foot.
struct LetterSource {
    char letter;
    std::size_t word;
    std::int32_t from, to;  // columns of `words_`
    std::int32_t lean;
};
constexpr std::array<LetterSource, 7> kLetters{{{'D', 3, 29, 38, 0},
                                                {'E', 3, 38, 46, 0},
                                                {'S', 3, 56, 64, 0},
                                                {'N', 1, 28, 38, 22},
                                                {'I', 5, 3, 8, -18},
                                                {'O', 5, 28, 38, -18},
                                                {'C', 4, 25, 35, -6}}};
constexpr std::array<std::string_view, kInkRows> kOwnX{"793000397", "199101991", "039606930", "006999600", "000999000",
                                                       "006999600", "039606930", "199101991", "793000397"};
constexpr std::array<std::string_view, kInkRows> kOwnG{"003799610", "069959960", "199300693", "396000000", "596007999",
                                                       "596003699", "299300399", "069959989", "003799529"};

// A new word leans as its neighbours do.
struct NewWord {
    std::string_view letters;
    std::int32_t lean;
};
constexpr NewWord new_word(BarButton button) noexcept {
    return button == BarButton::design ? NewWord{"DESIGN", 10} : NewWord{"CODEX", -20};
}

// Wide buttons have wide words: the space between the letters grows as the painter's own does, the letters do not.
constexpr std::int32_t kLooseFrom = 84, kLooseStep = 18, kLoosest = 3;
constexpr std::int32_t looseness(std::int32_t button) noexcept {
    return std::clamp((button - kLooseFrom + kLooseStep / 2) / kLooseStep, 0, kLoosest);
}

std::int32_t floor_div(std::int32_t a, std::int32_t b) noexcept {
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

// Without the empty columns at both ends.
PixelImage trimmed(const PixelImage& ink) {
    constexpr std::int32_t kSeen = 77;
    const auto seen = [&](std::int32_t x) {
        for (std::int32_t y = 0; y < ink.size.h; ++y) {
            if (ink.at(x, y) > kSeen) {
                return true;
            }
        }
        return false;
    };
    std::int32_t from = 0;
    std::int32_t to = ink.size.w;
    while (from < to && !seen(from)) {
        ++from;
    }
    while (to > from && !seen(to - 1)) {
        --to;
    }
    return cropped(ink, {from, 0, to - from, ink.size.h});
}

// The letter with its top moved by `lean` tenths of a column against its foot, in parts of a column.
PixelImage leaned(const PixelImage& ink, std::int32_t lean) {
    constexpr std::int32_t kPad = 3;
    PixelImage out({ink.size.w + 2 * kPad, ink.size.h}, 0);
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        const std::int32_t by = floor_div(lean * (kInkRows / 2 - y) * kFull, 10 * (kInkRows - 1));
        const std::int32_t whole = floor_div(by, kFull);
        const std::int32_t part = by - whole * kFull;
        const auto from = [&](std::int32_t x) { return std::max<std::int32_t>(ink.at(x - kPad, y), 0); };
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            out.set(x, y,
                    static_cast<std::int16_t>((from(x - whole) * (kFull - part) + from(x - whole - 1) * part) / kFull));
        }
    }
    return out;
}

// Letters side by side with `gap` empty columns between them.
PixelImage joined(const std::vector<PixelImage>& letters, std::int32_t gap) {
    std::int32_t width = -gap;
    for (const PixelImage& l : letters) {
        width += l.size.w + gap;
    }
    PixelImage out({std::max(width, 0), kInkRows}, 0);
    std::int32_t left = 0;
    for (const PixelImage& l : letters) {
        for (std::int32_t y = 0; y < l.size.h; ++y) {
            for (std::int32_t x = 0; x < l.size.w; ++x) {
                out.set(left + x, y, l.at(x, y));
            }
        }
        left += l.size.w + gap;
    }
    return out;
}

// A painted word with `gap` more columns between its letters, which are cut along the seams.
PixelImage painted_word(const PixelImage& ink, std::span<const Seam> seams, std::int32_t gap) {
    PixelImage out({ink.size.w + gap * static_cast<std::int32_t>(seams.size()), ink.size.h}, 0);
    for (std::int32_t y = 0; y < ink.size.h; ++y) {
        for (std::int32_t x = 0; x < ink.size.w; ++x) {
            const auto before = std::ranges::count_if(seams, [&](const Seam& s) {
                return x * (kInkRows - 1) >= s.top * (kInkRows - 1) + (s.foot - s.top) * y;
            });
            out.set(x + gap * static_cast<std::int32_t>(before), y, ink.at(x, y));
        }
    }
    return trimmed(out);
}

// A word of the letters of the painted ones.
PixelImage made_word(std::span<const PixelImage, kPaintedBar> words, const NewWord& word, std::int32_t gap) {
    std::vector<PixelImage> letters;
    for (const char c : word.letters) {
        if (const auto s = std::ranges::find(kLetters, c, &LetterSource::letter); s != kLetters.end()) {
            const PixelImage own = cropped(words[s->word], {s->from, 0, s->to - s->from, kInkRows});
            letters.push_back(trimmed(leaned(own, word.lean - s->lean)));
            continue;
        }
        const auto& rows = c == 'X' ? kOwnX : kOwnG;
        PixelImage own({static_cast<std::int32_t>(rows[0].size()), kInkRows}, 0);
        for (std::size_t y = 0; y < rows.size(); ++y) {
            for (std::size_t x = 0; x < rows.at(y).size(); ++x) {
                own.set(static_cast<std::int32_t>(x), static_cast<std::int32_t>(y),
                        static_cast<std::int16_t>((rows.at(y)[x] - '0') * kFull / 9));
            }
        }
        letters.push_back(trimmed(leaned(own, word.lean)));
    }
    return joined(letters, gap);
}

// ---- taking the painted bar apart ----

// The word of button `k` wiped off: every row goes evenly from the column before it to the column behind it.
void wipe(PixelImage& bar, std::size_t k, std::int32_t down) {
    const PaintedButton& b = kPainted.at(k);
    for (std::int32_t y = kWordRow - kBarRow + down; y < kWordRow - kBarRow + down + kWordRows; ++y) {
        const std::int32_t from = bar.at(b.word_from - 1, y);
        const std::int32_t to = bar.at(b.word_to, y);
        const std::int32_t w = b.word_to - b.word_from;
        for (std::int32_t x = 0; x < w; ++x) {
            bar.set(b.word_from + x, y,
                    static_cast<std::int16_t>(((2 * w * from) + (to - from) * 2 * x + w) / (2 * w)));
        }
    }
}

// How much darker than the wiped plate the painted one is, where the letters are.
PixelImage ink_of(const PixelImage& painted, const PixelImage& wiped, std::size_t k) {
    const PaintedButton& b = kPainted.at(k);
    PixelImage out({b.word_to - b.word_from + 2 * kWordEdge, kInkRows}, 0);
    for (std::int32_t y = 0; y < kInkRows; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            const render::Point at{b.word_from - kWordEdge + x, kWordRow - kBarRow + kInkRow + y};
            const std::int32_t metal = wiped.at(at.x, at.y);
            const std::int32_t strong =
                std::clamp((metal - painted.at(at.x, at.y)) * kFull / std::max(metal - kInk, 1), 0, kFull);
            out.set(x, y, static_cast<std::int16_t>(strong > kHaze ? strong : 0));
        }
    }
    return out;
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

std::shared_ptr<const BarParts> BarParts::from(
    const render::Sprite* frame, std::span<const std::shared_ptr<const render::Sprite>, kPaintedBar> pressed,
    std::span<const render::Point, kPaintedBar> at) {
    if (frame == nullptr || !(frame->size == kScreenSize)) {
        return nullptr;
    }
    auto out = std::make_shared<BarParts>();
    const PixelImage painted = cropped(to_pixels(*frame), {0, kBarRow, kScreenSize.w, kBarRows});
    out->plain_ = painted;
    for (std::size_t k = 0; k < kPaintedBar; ++k) {
        wipe(out->plain_, k, 0);
    }
    for (std::size_t k = 0; k < kPaintedBar; ++k) {
        if (!pressed[k]) {
            return nullptr;
        }
        out->words_.at(k) = ink_of(painted, out->plain_, k);
        PixelImage down = painted;
        const PixelImage part = to_pixels(*pressed[k]);
        for (std::int32_t y = 0; y < part.size.h; ++y) {
            for (std::int32_t x = 0; x < part.size.w; ++x) {
                if (const std::int16_t v = part.at(x, y); v >= 0) {
                    down.set(at[k].x + x, at[k].y - kBarRow + y, v);
                }
            }
        }
        for (std::size_t other = 0; other < kPaintedBar; ++other) {
            wipe(down, other, other == k ? kSunk : 0);
        }
        out->down_.at(k) = std::move(down);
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
        for (std::size_t n = 0; n < parts.size(); ++n) {
            const Joint& j = parts.at(n);
            const PixelImage& from = picture(j);
            const std::int32_t shift = j.shift_at(row);
            for (std::int32_t x = j.from; x < j.to; ++x) {
                out.set(x + shift, y, from.at(x, y));
            }
            if (n + 1 == parts.size()) {
                break;
            }
            // The metal up to the next joint; the rows with words are plain, so one column of them is enough.
            const bool down = held && j.behind == held;
            const std::int32_t word = row - kWordRow - (down ? kSunk : 0);
            const bool lamps = down && row >= kLampRow && row < kLampRow + kLampRows;
            const std::int32_t tile = lamps ? kLampTile : word >= 0 && word < kWordRows ? 1 : kRibTile;
            const std::int32_t end = parts.at(n + 1).from + parts.at(n + 1).shift_at(row);
            for (std::int32_t x = j.to + shift; x < end; ++x) {
                out.set(x, y, from.at(j.to - tile + (x - j.to - shift) % tile, y));
            }
        }
    }
    // The words, each in the middle of its plate.
    for (std::size_t k = 0; k < kLongBar; ++k) {
        const std::int32_t gap = looseness(places.right(k) - places.left(k));
        const bool is_new = k == long_bar_place(BarButton::design) || k == long_bar_place(BarButton::codex);
        const std::size_t painted = k < kBarSide ? k : k - 1;
        const BarButton button = k < kBarSide ? BarButton::design : BarButton::codex;
        const PixelImage ink = is_new ? made_word(words_, new_word(button), gap + 1)
                                      : painted_word(words_.at(painted), kSeams.at(painted), gap);
        // The plate's ends where the words are: its joints there, and the leaning ends of the bar and ZOOM's pillars.
        const auto end = [&](std::size_t n, std::int32_t painted_at) {
            return painted_at + parts.at(n).shift_at(kWordMiddle);
        };
        const std::array<std::int32_t, 10> ends{end(0, 13),  end(1, 85),  end(2, 161), end(3, 161), end(4, 234),
                                                end(4, 309), end(5, 383), end(6, 458), end(7, 458), end(8, 530)};
        const std::size_t e = k < kBarSide ? k : k + 1;
        const std::int32_t left = (ends.at(e) + ends.at(e + 1) - ink.size.w + 1) / 2;
        const std::int32_t top = kWordRow - kBarRow + kInkRow + (held == k ? kSunk : 0);
        for (std::int32_t y = 0; y < ink.size.h; ++y) {
            for (std::int32_t x = 0; x < ink.size.w; ++x) {
                const std::int32_t metal = out.at(left + x, top + y);
                const std::int32_t darker = (metal - kInk) * std::max<std::int32_t>(ink.at(x, y), 0);
                if (darker > 0) {
                    out.set(left + x, top + y, static_cast<std::int16_t>(metal - (darker + kFull / 2) / kFull));
                }
            }
        }
    }
    return out;
}

}  // namespace openmoo2::ui
