// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Stone numbers 9 to 13 and the window for 13 banners, put together from the pictures of the player's data.
#include "openmoo2/ui/more_empires_art.hpp"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/blend.hpp"

namespace openmoo2::ui {
namespace {

// A picture as rows of palette entries; none = nothing drawn there.
class Pixels {
public:
    explicit Pixels(render::Size size) : size_(size), cells_(static_cast<std::size_t>(size.w * size.h)) {}
    // Drawn on two grounds: what differs is a hole.
    explicit Pixels(const render::Sprite& sprite) : Pixels(sprite.size) {
        render::Framebuffer8 dark(size_, 0);
        render::Framebuffer8 light(size_, 255);
        render::draw_sprite(dark, sprite, {0, 0}, nullptr);
        render::draw_sprite(light, sprite, {0, 0}, nullptr);
        for (std::int32_t y = 0; y < size_.h; ++y) {
            for (std::int32_t x = 0; x < size_.w; ++x) {
                if (dark.at({x, y}) == light.at({x, y})) {
                    put({x, y}, dark.at({x, y}));
                }
            }
        }
    }
    [[nodiscard]] render::Size size() const noexcept { return size_; }
    [[nodiscard]] std::optional<std::uint8_t> at(render::Point p) const {
        return inside(p) ? cells_[index(p)] : std::nullopt;
    }
    void put(render::Point p, std::optional<std::uint8_t> value) {
        if (inside(p)) {
            cells_[index(p)] = value;
        }
    }
    // As a sprite, one run for every unbroken piece of a row.
    [[nodiscard]] render::Sprite sprite() const {
        render::Sprite out{.size = size_, .coding = render::Sprite::Coding::rle};
        for (std::int32_t y = 0; y < size_.h; ++y) {
            std::int32_t end = 0;
            for (std::int32_t x = 0; x < size_.w; ++x) {
                const auto value = at({x, y});
                if (!value) {
                    continue;
                }
                if (x == 0 || !at({x - 1, y})) {
                    out.runs.push_back({.row = y,
                                        .skip_from = end,
                                        .column = x,
                                        .offset = static_cast<std::uint32_t>(out.bytes.size())});
                }
                ++out.runs.back().count;
                out.bytes.push_back(*value);
                end = x + 1;
            }
        }
        return out;
    }

private:
    [[nodiscard]] bool inside(render::Point p) const noexcept {
        return p.x >= 0 && p.y >= 0 && p.x < size_.w && p.y < size_.h;
    }
    [[nodiscard]] std::size_t index(render::Point p) const noexcept {
        return static_cast<std::size_t>(p.y * size_.w + p.x);
    }
    render::Size size_;
    std::vector<std::optional<std::uint8_t>> cells_;
};

// ---- the number of players ----------------------------------------------------------------------------------------

constexpr std::int32_t kSide = 65;  // the pictures are square
constexpr render::Size kSquare{kSide, kSide};
constexpr std::int32_t kDigitTop = 3, kDigitBottom = 55;

// The stone of a digit without its landscape: the largest connected piece of bright grey, its edge made even.
Pixels stone_of(const Pixels& picture, const formats::Vga6Palette& palette) {
    const auto grey = [&](render::Point p) {
        const auto v = picture.at(p);
        if (!v) {
            return false;
        }
        const formats::Vga6& c = palette[*v];
        const auto [low, high] = std::minmax({c.r, c.g, c.b});
        return high - low <= 4 && high > 15;
    };
    constexpr std::array<render::Point, 4> kBeside{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    std::vector<render::Point> largest;
    Pixels seen(kSquare);
    for (std::int32_t y = 0; y < kSide; ++y) {
        for (std::int32_t x = 0; x < kSide; ++x) {
            if (seen.at({x, y}) || !grey({x, y})) {
                continue;
            }
            std::vector<render::Point> piece{{x, y}};
            seen.put({x, y}, std::uint8_t{1});
            for (std::size_t k = 0; k < piece.size(); ++k) {
                for (const render::Point d : kBeside) {
                    const render::Point p{piece[k].x + d.x, piece[k].y + d.y};
                    if (!seen.at(p) && grey(p)) {
                        seen.put(p, std::uint8_t{1});
                        piece.push_back(p);
                    }
                }
            }
            if (piece.size() > largest.size()) {
                largest = std::move(piece);
            }
        }
    }
    Pixels stone(kSquare);
    for (const render::Point p : largest) {
        stone.put(p, picture.at(p));
    }
    for (int round = 0; round < 3; ++round) {  // small holes close, single pixels at the edge go
        Pixels even = stone;
        for (std::int32_t y = 0; y < kSide; ++y) {
            for (std::int32_t x = 0; x < kSide; ++x) {
                const auto count = std::ranges::count_if(
                    kBeside, [&](render::Point d) { return stone.at({x + d.x, y + d.y}).has_value(); });
                if (count >= 3) {
                    even.put({x, y}, picture.at({x, y}));
                } else if (count <= 1) {
                    even.put({x, y}, std::nullopt);
                }
            }
        }
        stone = std::move(even);
    }
    return stone;
}

// The one: the upright bar of the four with a flag of its stone.
Pixels stone_one(const Pixels& four) {
    constexpr std::int32_t kBarLeft = 32, kBarRight = 41, kFlag = 7, kFlagStraight = 8, kFlagRows = 13;
    Pixels out(kSquare);
    for (std::int32_t y = kDigitTop; y < kDigitBottom; ++y) {
        for (std::int32_t x = kBarLeft; x <= kBarRight; ++x) {
            out.put({x, y}, four.at({x, y}));
        }
        for (std::int32_t x = kBarLeft - kFlag + std::max(0, y - kFlagStraight); y <= kFlagRows && x < kBarLeft; ++x) {
            out.put({x, y}, four.at({x + kFlag + 1, y + kFlagRows}));
        }
    }
    return out;
}

// The nought: the arch and the foot of the eight, between them the two sides of its lower half.
Pixels stone_nought(const Pixels& eight) {
    constexpr std::int32_t kArchFirst = 2, kArchLast = 22, kSidesFirst = 37, kFootFirst = 44;
    constexpr std::int32_t kSides = 7;    // not an empire: rows
    constexpr std::int32_t kFootAt = 44;  // the foot stays where it is
    Pixels out(kSquare);
    for (std::int32_t y = kArchFirst; y < kSide; ++y) {
        std::int32_t from = y;
        if (y > kArchLast && y < kFootAt) {  // down and up again, so that no step shows
            const std::int32_t k = (y - kArchLast - 1) % (2 * kSides);
            from = kSidesFirst + (k < kSides ? k : 2 * kSides - 1 - k);
        } else if (y >= kFootAt) {
            from = y - kFootAt + kFootFirst;
        }
        for (std::int32_t x = 0; x < kSide; ++x) {
            out.put({x, y}, eight.at({x, from}));
        }
    }
    return out;
}

// The nine: the six upside down.
Pixels stone_nine(const Pixels& six) {
    Pixels out(kSquare);
    for (std::int32_t y = 0; y < kSide; ++y) {
        for (std::int32_t x = 0; x < kSide; ++x) {
            out.put({x, y}, six.at({kSide - 1 - x, kDigitTop + kDigitBottom - y}));
        }
    }
    return out;
}

// The landscape of the eight without its number: what stood behind it is the ground from both sides, mirrored, with an
// uneven border between them.
Pixels empty_landscape(const Pixels& eight) {
    constexpr std::int32_t kLeft = 17, kRight = 47;
    Pixels out = eight;
    for (std::int32_t y = 0; y < kSide; ++y) {
        const std::int32_t border = 26 + (y * 7 + y / 3 * 5) % 13;
        for (std::int32_t x = kLeft; x < kRight; ++x) {
            const std::int32_t from =
                x < border ? std::max(0, 2 * kLeft - 1 - x) : std::min(kSide - 1, 2 * kRight - 1 - x);
            out.put({x, y}, eight.at({from, y}));
        }
    }
    return out;
}

// The question mark: the two without its foot, cut where the stroke leans back, and below the cut a dot of its stone.
Pixels stone_question(const Pixels& two) {
    constexpr std::int32_t kCut = 38, kDotTop = 44, kDotSize = 9, kDotFrom = 20;
    Pixels out(kSquare);
    std::int32_t first = kSide;
    std::int32_t last = -1;
    for (std::int32_t y = 0; y <= kCut; ++y) {
        for (std::int32_t x = 0; x < kSide; ++x) {
            out.put({x, y}, two.at({x, y}));
            if (y == kCut && two.at({x, y})) {
                first = std::min(first, x);
                last = std::max(last, x);
            }
        }
    }
    const std::int32_t left = (first + last + 1 - kDotSize) / 2;
    for (std::int32_t y = 0; y < kDotSize; ++y) {
        std::int32_t edge = kSide - 1;  // the stroke leans: each row from its own right edge
        while (edge > kDotSize && !two.at({edge, kDotFrom + y})) {
            --edge;
        }
        for (std::int32_t x = 0; x < kDotSize; ++x) {
            const bool corner = (x == 0 || x == kDotSize - 1) && (y == 0 || y == kDotSize - 1);
            if (!corner) {
                out.put({left + x, kDotTop + y}, two.at({edge - kDotSize + 1 + x, kDotFrom + y}));
            }
        }
    }
    return out;
}

// First and last column of a digit.
std::pair<std::int32_t, std::int32_t> columns_of(const Pixels& digit) {
    std::int32_t first = kSide;
    std::int32_t last = -1;
    for (std::int32_t y = 0; y < kSide; ++y) {
        for (std::int32_t x = 0; x < kSide; ++x) {
            if (digit.at({x, y})) {
                first = std::min(first, x);
                last = std::max(last, x);
            }
        }
    }
    return {first, last};
}

// Digits side by side in the middle of the landscape of the eight, each with its shaded side at the left.
Pixels in_landscape(std::span<const Pixels> digits, const render::Sprite& eight, const formats::Vga6Palette& palette) {
    constexpr std::int32_t kShade = 2, kGap = 2;
    std::int32_t width = kGap * static_cast<std::int32_t>(digits.size() - 1);
    for (const Pixels& digit : digits) {
        const auto [first, last] = columns_of(digit);
        width += last - first + 1 + kShade;
    }
    const std::array<std::uint8_t, 2> shade{render::closest_colour(palette, 8, 8, 9),
                                            render::closest_colour(palette, 5, 5, 6)};
    Pixels out = empty_landscape(Pixels(eight));
    std::int32_t left = (kSide - width) / 2 + kShade;
    for (const Pixels& digit : digits) {
        const auto [first, last] = columns_of(digit);
        for (std::int32_t y = 0; y < kSide; ++y) {
            for (std::int32_t x = first; x <= last; ++x) {
                if (const auto value = digit.at({x, y})) {
                    out.put({left + x - first, y}, value);
                    continue;
                }
            }
            for (std::int32_t x = first - kShade; x <= last; ++x) {  // beside the stone, also in its holes
                for (std::int32_t d = 1; d <= kShade && !digit.at({x, y}); ++d) {
                    if (digit.at({x + d, y})) {
                        out.put({left + x - first, y}, shade.at(static_cast<std::size_t>(d - 1)));
                        break;
                    }
                }
            }
        }
        left += last - first + 1 + kShade + kGap;
    }
    return out;
}

}  // namespace

render::Sprite make_random_number(std::span<const std::shared_ptr<const render::Sprite>, kNumberPictures> pictures,
                                  const formats::Vga6Palette& palette) {
    const std::array<Pixels, 1> mark{stone_question(stone_of(Pixels(*pictures[0]), palette))};
    return in_landscape(mark, *pictures[kNumberPictures - 1], palette).sprite();
}

render::Sprite make_player_number(std::span<const std::shared_ptr<const render::Sprite>, kNumberPictures> pictures,
                                  int players, const formats::Vga6Palette& palette) {
    const auto stone = [&](int digit) {
        const auto of = [&](int number) {
            return stone_of(Pixels(*pictures[static_cast<std::size_t>(number - sim::kMinPlayers)]), palette);
        };
        switch (digit) {
            case 0:
                return stone_nought(of(8));
            case 1:
                return stone_one(of(4));
            case 9:
                return stone_nine(of(6));
            default:
                return of(digit);
        }
    };
    std::vector<Pixels> digits;
    if (players >= 10) {
        digits.push_back(stone(players / 10));
    }
    digits.push_back(stone(players % 10));
    OPENMOO2_LOG_TRACE("ui", "picture for {} players put together", players);
    return in_landscape(digits, *pictures[kNumberPictures - 1], palette).sprite();
}

// ---- the window of the banners ------------------------------------------------------------------------------------

namespace {

constexpr render::Size kOpening{85, 96};
constexpr std::int32_t kWallAcross = 17, kWallDown = 13;  // the pipes between two openings
constexpr std::int32_t kFirstRow = 69, kTopPipe = 16;
constexpr std::int32_t kFieldTop = 53, kBorder = 13;  // the title ends at the first, the outer frame is this wide
// The first opening of the player's window with the pipes round it.
constexpr render::Rect kModel{41, 76, 85, 98};
constexpr std::int32_t kPipeLeft = 15, kPipeRight = 19;

}  // namespace

render::Point many_banners_opening(std::size_t banner) noexcept {
    std::size_t row = 0;
    while (row + 1 < kManyBannersRows.size() && banner >= kManyBannersRows[row]) {
        banner -= kManyBannersRows[row];
        ++row;
    }
    const auto in_row = static_cast<std::int32_t>(kManyBannersRows[row]);
    const std::int32_t left = (kManyBannersPanel.w - in_row * kOpening.w - (in_row - 1) * kWallAcross) / 2;
    return {left + static_cast<std::int32_t>(banner) * (kOpening.w + kWallAcross),
            kFirstRow + static_cast<std::int32_t>(row) * (kOpening.h + kWallDown)};
}

render::Sprite make_many_banners_panel(const render::Sprite& panel) {
    const Pixels from(panel);
    Pixels out(kManyBannersPanel);
    // Title and outer frame: 11 more columns at each side of the title, more rows in the plain part of the sides.
    constexpr std::int32_t kMoreColumns = 11, kLeftCut = 128, kRightCut = 406;
    constexpr std::int32_t kSidesTop = 70, kSidesRows = 230, kLowerRows = 40;
    const auto column = [&](std::int32_t x) {
        if (x < kLeftCut) {
            return x;
        }
        x = std::max(x - kMoreColumns, kLeftCut);
        return x < kRightCut ? x : std::max(x - kMoreColumns, kRightCut);
    };
    const auto row = [&](std::int32_t y) {
        if (y < kSidesTop) {
            return y;
        }
        return y >= kManyBannersPanel.h - kLowerRows ? y - kManyBannersPanel.h + panel.size.h
                                                     : kSidesTop + (y - kSidesTop) % kSidesRows;
    };
    for (std::int32_t y = 0; y < kManyBannersPanel.h; ++y) {
        for (std::int32_t x = 0; x < kManyBannersPanel.w; ++x) {
            out.put({x, y}, from.at({column(x), row(y)}));
        }
    }
    const render::Rect field{kBorder, kFieldTop, kManyBannersPanel.w - 2 * kBorder,
                             kManyBannersPanel.h - kFieldTop - kBorder};
    // Beside the shorter rows: a grille of the narrow strip between two openings.
    constexpr render::Rect kStrip{146, 78, 5, 24};
    for (std::int32_t y = 0; y < field.h; ++y) {
        const std::int32_t k = y % (2 * kStrip.h);
        for (std::int32_t x = 0; x < field.w; ++x) {
            out.put({field.x + x, field.y + y}, from.at({kStrip.x + (field.x + x) % kStrip.w,
                                                         kStrip.y + (k < kStrip.h ? k : 2 * kStrip.h - 1 - k)}));
        }
    }
    // A part of the pipes round an opening; the middle of the long sides is left out as the opening is lower.
    const auto pipes = [&](render::Point opening, std::int32_t x1, std::int32_t x2, std::int32_t y1, std::int32_t y2) {
        for (std::int32_t y = y1; y < y2; ++y) {
            for (std::int32_t x = x1; x < x2; ++x) {
                const render::Point to{opening.x + x, opening.y + y};
                if (field.contains(to)) {
                    out.put(to, from.at({kModel.x + (x < kOpening.w / 2 ? x : x - kOpening.w + kModel.w),
                                         kModel.y + (y < kOpening.h / 2 ? y : y - kOpening.h + kModel.h)}));
                }
            }
        }
    };
    std::size_t banner = 0;
    for (std::size_t r = 0; r < kManyBannersRows.size(); ++r) {
        const std::int32_t top = r == 0 ? kTopPipe : kWallDown;
        const std::size_t first = banner;
        // Every opening whole, then its left and upper pipe again over the neighbours' lower and right ones.
        for (; banner < first + kManyBannersRows[r]; ++banner) {
            pipes(many_banners_opening(banner), -kPipeLeft, kOpening.w + kPipeRight, -top, kOpening.h + kWallDown);
        }
        for (std::size_t b = first; b < banner; ++b) {
            const render::Point at = many_banners_opening(b);
            const bool last_of_row = b + 1 == banner;
            const bool last_row = r + 1 == kManyBannersRows.size();
            pipes(at, -kPipeLeft, kOpening.w + (last_of_row ? kPipeRight : 0), -top, 0);
            pipes(at, -kPipeLeft, 0, 0, kOpening.h + (last_row ? kWallDown : 0));
        }
    }
    OPENMOO2_LOG_TRACE("ui", "window for {} banners put together", banner);
    return out.sprite();
}

}  // namespace openmoo2::ui
